#!/usr/bin/env python3
"""Search Ghidra decompiled C for a pattern; print RVA / function / source file line.

    python findxref.py 'economy-listen-port'
    python findxref.py 'CacheSync' 200
    python findxref.py --file 'unknown.c' 'usp_'
"""
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DECOMP = os.path.join(HERE, "decomp")


def main():
    args = sys.argv[1:]
    limit = 80
    if len(args) > 1 and args[1].isdigit():
        limit = int(args[1])
        args = args[:1]
    pat = re.compile(args[0], re.I)
    files = sorted(glob.glob(os.path.join(DECOMP, "*.c")))
    hits, shown = 0, 0
    for path in files:
        hdr, rva, name = None, None, None
        with open(path, encoding="utf-8", errors="replace") as fh:
            for no, line in enumerate(fh, 1):
                s = line.rstrip("\n")
                if s.startswith("// ===== "):
                    m = re.match(r"// ===== (sub_([0-9A-F]+))\s+(.*?)\s+size=", s)
                    rva = m.group(2) if m else None
                    name = m.group(3) if m else None
                    hdr = s
                if pat.search(s):
                    hits += 1
                    if shown < limit:
                        print("%s %s %s | line %d: %s" % (
                            rva or "--------", (name or "?")[:36], os.path.basename(path), no, s.strip()[:240]))
                        shown += 1
    print("\n%d hits (showing %d)" % (hits, shown))


if __name__ == "__main__":
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass
    main()
