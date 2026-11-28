#!/usr/bin/env python3
"""Send raw hex packets to a TCP port and log replies.

Usage: python probe_client.py <host> <port> <hex1> [hex2 ...]
Each hex argument is one packet write. Replies are logged as hex with timing.
"""
import socket, sys, time

host, port = sys.argv[1], int(sys.argv[2])
s = socket.create_connection((host, port), timeout=3)
s.settimeout(1.0)
print('connected to %s:%d' % (host, port), flush=True)
for arg in sys.argv[3:]:
    data = bytes.fromhex(arg.replace(' ', ''))
    print('SEND %d: %s' % (len(data), data.hex(' ')), flush=True)
    s.sendall(data)
    end = time.time() + 1.5
    while time.time() < end:
        try:
            r = s.recv(8192)
        except socket.timeout:
            break
        if not r:
            print('RECV EOF', flush=True); break
        print('RECV %d: %s' % (len(r), r.hex(' ')), flush=True)
s.close()
