#!/usr/bin/env python3
"""CacheGate end-to-end client: hello, relay, collect replies.

Usage: python e2e_client.py <port> <out-json>
Writes a JSON report of packet exchanges to <out-json>.
"""
import socket, sys, time, json, struct

port = int(sys.argv[1])
out = sys.argv[2]

def pkt(cmd, body=b''):
    return struct.pack('<HH', 4 + len(body), cmd) + body

hello = pkt(1, struct.pack('<HHH', 4, 10, 10060))
relay = pkt(4, struct.pack('<HHQHQ', 10060, 7801, 1, 0, 0) + b'\x01\x02\x03\x04')

s = socket.create_connection(('127.0.0.1', port), timeout=3)
s.settimeout(0.4)
report = {'port': port, 'exchanges': []}

def drain(label, seconds):
    end = time.time() + seconds
    got = []
    while time.time() < end:
        try:
            r = s.recv(8192)
        except socket.timeout:
            continue
        except OSError:
            break
        if not r:
            break
        got.append(r.hex())
    report['exchanges'].append({'label': label, 'replies': got})

s.sendall(hello)
drain('hello', 1.0)
s.sendall(relay)
drain('relay', 3.0)
s.close()
with open(out, 'w', encoding='utf-8') as f:
    json.dump(report, f, indent=2)
print(json.dumps(report, indent=2))
