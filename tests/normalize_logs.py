#!/usr/bin/env python3
"""Normalize CacheGate log records for differential comparison.

Strips wall-clock timestamps, PIDs, pointers, session ids, run paths, ports and
loading time. Usage: python normalize_logs.py <logfile...>
"""
import re, sys

def normalize(line):
    s = line.rstrip('\n')
    s = re.sub(r'^\d{4}/\d\d/\d\d-\d\d:\d\d:\d\d\.\d{3},', '', s)
    s = re.sub(r'\((20\d{6}-\d+,)\d+\)', r'(\1PID)', s)      # log file name (not in records)
    s = re.sub(r'0x[0-9A-Fa-f]{16}', '0xSESSION', s)
    s = re.sub(r'[0-9A-Fa-f]{16}', 'PTR', s)
    s = re.sub(r'session-id:\d+', 'session-id:N', s)
    s = re.sub(r'session id:\d+', 'session id:N', s)
    s = re.sub(r'port id: \d+', 'port id: N', s)
    s = re.sub(r'portid : \d+', 'portid : N', s)
    s = re.sub(r'loading time: \d+', 'loading time: N', s)
    s = re.sub(r'socket:[^\s,]+', 'socket:PTR', s)
    s = re.sub(r'addr:\([^)]*\)', 'addr:(HOST:PORT)', s)
    s = re.sub(r'ip:[^,\s]+, port:\d+', 'ip:HOST, port:PORT', s)
    s = re.sub(r'port:20\d{3}', 'port:PORT', s)
    s = re.sub(r'port:208\d{2}', 'port:PORT', s)
    s = s.replace('orig_run', 'RUN').replace('our_run', 'RUN')
    s = s.replace('20810', 'PORT').replace('20820', 'PORT')
    s = s.replace('20212', 'CPORT').replace('20222', 'CPORT')
    return s

for path in sys.argv[1:]:
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            print(normalize(line))
