#!/usr/bin/env python3
"""Double-click (no-argument, window console) comparison of original vs reconstruction.

Launches both executables exactly as a double-click would (no CLI args, a new console
window), with private configs and fake cached peers on offset ports. Waits two minutes,
captures each window, then stops both and compares normalized log records.

Usage: python tests/doubleclick_compare.py
"""
import os, subprocess, sys, time, shutil, re

ROOT = r'C:\serverside_re\cachegate'
AN = os.path.join(ROOT, 'analysis')
OUT = os.path.join(AN, 'doubleclick')
ORIG = os.path.join(AN, 'orig_run', 'CacheGate.exe')
OURS = os.path.join(AN, 'our_run', 'CacheGate.exe')
PY = sys.executable
WAIT = int(sys.argv[1]) if len(sys.argv) > 1 else 120

os.makedirs(OUT, exist_ok=True)
for f in os.listdir(OUT):
    p = os.path.join(OUT, f)
    if os.path.isfile(p):
        os.remove(p)

def start_fake(port, log):
    return subprocess.Popen([PY, os.path.join(ROOT, 'tests', 'fake_cached.py'), str(port),
                             os.path.join(OUT, log), os.path.join(AN, 'test_reply.hex')],
                            creationflags=subprocess.CREATE_NO_WINDOW,
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

def start_daemon(exe):
    # CREATE_NEW_CONSOLE gives the process a console window, exactly like Explorer double-click.
    return subprocess.Popen([exe], cwd=os.path.dirname(exe),
                            creationflags=subprocess.CREATE_NEW_CONSOLE,
                            stdout=None, stderr=None)

def capture(pid, name):
    script = os.path.join(ROOT, 'tests', 'capture_window_pw.py')
    r = subprocess.run([PY, script, str(pid), os.path.join(OUT, name)],
                       capture_output=True, text=True)
    return (r.stdout or r.stderr or '').strip()

def latest_log(rundir):
    files = [os.path.join(rundir, f) for f in os.listdir(rundir)
             if f.startswith('cacheGate(') and f.endswith('.log')]
    return max(files, key=os.path.getmtime) if files else None

fakes = [start_fake(20212, 'fake_orig.log'), start_fake(20222, 'fake_ours.log')]
time.sleep(1)
procs = [start_daemon(ORIG), start_daemon(OURS)]
print('started orig pid=%d ours pid=%d' % (procs[0].pid, procs[1].pid), flush=True)
time.sleep(5)
print('WINDOWS@5s orig:', capture(procs[0].pid, 'orig_5s.png'), flush=True)
print('WINDOWS@5s ours:', capture(procs[1].pid, 'ours_5s.png'), flush=True)

time.sleep(WAIT - 5)
print('WINDOWS@120s orig:', capture(procs[0].pid, 'orig_120s.png'), flush=True)
print('WINDOWS@120s ours:', capture(procs[1].pid, 'ours_120s.png'), flush=True)

logs = [latest_log(os.path.join(AN, 'orig_run', 'log')),
        latest_log(os.path.join(AN, 'our_run', 'log'))]
print('LOGS:', logs, flush=True)
for p in procs:
    p.terminate()
for p in procs:
    try: p.wait(timeout=10)
    except subprocess.TimeoutExpired: p.kill()
for p in fakes:
    p.terminate()

norm = os.path.join(ROOT, 'tests', 'normalize_logs.py')
for i, (src, name) in enumerate(zip(logs, ['norm_orig.txt', 'norm_ours.txt'])):
    if not src: continue
    r = subprocess.run([PY, norm, src], capture_output=True, text=True, encoding='utf-8')
    with open(os.path.join(OUT, name), 'w', encoding='utf-8') as f:
        f.write(r.stdout)

a = open(os.path.join(OUT, 'norm_orig.txt'), encoding='utf-8').read().splitlines()
b = open(os.path.join(OUT, 'norm_ours.txt'), encoding='utf-8').read().splitlines()
import difflib
diff = list(difflib.unified_diff(a, b, 'original', 'reconstruction', lineterm=''))
with open(os.path.join(OUT, 'log_diff.txt'), 'w', encoding='utf-8') as f:
    f.write('\n'.join(diff))
print('LOG_LINES orig=%d ours=%d  DIFF_HUNKS=%d' % (len(a), len(b), len([d for d in diff if d.startswith('@@')])), flush=True)
print('\n'.join(diff[:60]), flush=True)
