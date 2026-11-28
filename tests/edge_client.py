#!/usr/bin/env python3
"""CacheGate edge-case client for differential testing.

Usage: python edge_client.py <port> <out-json>
"""
import socket, sys, time, json, struct

port = int(sys.argv[1])
out = sys.argv[2]
only = sys.argv[3] if len(sys.argv) > 3 else None

def pkt(cmd, body=b''):
    return struct.pack('<HH', 4 + len(body), cmd) + body

def hello(wid=10060, ver=4, econ=10):
    return pkt(1, struct.pack('<HHH', ver, econ, wid))

def relay(dst, src, tid=7, payload=b'zz'):
    return pkt(4, struct.pack('<HHQHQ', dst, src, tid, 0, 0) + payload)

def session(packets, wait=0.8):
    s = socket.create_connection(('127.0.0.1', port), timeout=3)
    s.settimeout(0.25)
    out = []
    for p in packets:
        try:
            s.sendall(p)
        except OSError:
            out.append(['SEND_FAILED'])
            break
        end = time.time() + wait
        got = []
        while time.time() < end:
            try:
                r = s.recv(8192)
            except socket.timeout:
                continue
            except OSError:
                break
            if not r: break
            got.append(r.hex())
        out.append(got)
    s.close()
    return out

report = {}
def run(name, fn):
    if only in (None, 'safe', name):
        report[name] = fn()

run('bad_ver', lambda: session([hello(ver=5)]))
run('bad_econ', lambda: session([hello(econ=11)]))
run('relay_unknown_cached', lambda: session([hello(), relay(10060, 9999)]))
if only is None:  # the original crashes on an unknown command; keep it out of scenario runs
    run('unknown_cmd', lambda: session([hello(), pkt(99, b'\x00\x00')]))
run('short_packet', lambda: session([b'\x04\x00']))

def duplicate():
    s1 = socket.create_connection(('127.0.0.1', port), timeout=3)
    s1.settimeout(0.25)
    s1.sendall(hello(10060))
    time.sleep(0.4)
    try: s1.recv(8192)
    except OSError: pass
    s2 = socket.create_connection(('127.0.0.1', port), timeout=3)
    s2.settimeout(0.25)
    s2.sendall(hello(10060))
    time.sleep(0.5)
    dup = []
    try:
        while True:
            r = s2.recv(8192)
            if not r: break
            dup.append(r.hex())
    except OSError:
        pass
    s2.close(); s1.close()
    return dup
run('duplicate_wid', duplicate)
with open(out, 'w', encoding='utf-8') as f:
    json.dump(report, f, indent=2)
print(json.dumps(report, indent=2))
