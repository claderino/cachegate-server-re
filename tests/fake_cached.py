#!/usr/bin/env python3
"""Minimal fake 'cached' server for CacheGate differential tests.

Usage: python fake_cached.py <listen-port> <out-log> [reply-hex-file]
Accepts connections, logs every recv as hex (with timestamp), and optionally
sends back raw hex lines from reply-hex-file (one hex blob per line; '#' comments).
Keeps sockets open until the peer closes or the process is killed.
"""
import socket, sys, time, threading, os

port = int(sys.argv[1])
outlog = sys.argv[2]
reply_file = sys.argv[3] if len(sys.argv) > 3 else None
replies = []
send_all = False
if reply_file and os.path.isfile(reply_file):
    for line in open(reply_file, encoding='utf-8'):
        line = line.strip()
        if line == '#ALL':
            send_all = True
        elif line and not line.startswith('#'):
            replies.append(bytes.fromhex(line.replace(' ', '')))

logf = open(outlog, 'a', encoding='utf-8')
def log(s):
    logf.write('%s %s\n' % (time.strftime('%H:%M:%S'), s)); logf.flush()

def handle(conn, addr):
    log('accept from %s:%d' % (addr[0], addr[1]))
    idx = 0
    conn.settimeout(1.0)
    while True:
        try:
            data = conn.recv(8192)
        except socket.timeout:
            continue
        except Exception as e:
            log('recv error %r' % e); break
        if not data:
            log('peer closed'); break
        log('recv %d bytes: %s' % (len(data), data.hex(' ')))
        if send_all:
            if idx == 0:
                for r in replies:
                    log('send %d bytes: %s' % (len(r), r.hex(' ')))
                    conn.sendall(r)
                idx = len(replies)
        elif idx < len(replies):
            r = replies[idx]; idx += 1
            log('send %d bytes: %s' % (len(r), r.hex(' ')))
            conn.sendall(r)
    conn.close()

s = socket.socket()
s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(('127.0.0.1', port))
s.listen(16)
log('listening on %d' % port)
try:
    while True:
        c, a = s.accept()
        threading.Thread(target=handle, args=(c, a), daemon=True).start()
except KeyboardInterrupt:
    pass
