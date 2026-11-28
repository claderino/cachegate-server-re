#!/usr/bin/env python3
"""Show a decompiled function from C:\serverside_re\cache\analysis\decomp\*.c.

    python showfn.py 4ABCD            # by RVA (hex), substring of name, or "sub_XXXXX"
    python showfn.py CacheSync        # name substring (case-insensitive)
    python showfn.py -l 400           # list the first 400 functions (rva, name, size, file)
    python showfn.py -f 'usp_'        # find functions whose decompiled body contains a pattern

Output: RVA  Ghidra name  size -> body (as exported from Ghidra 12.2).
"""
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DECOMP = os.path.join(HERE, "decomp")
HDR = re.compile(r"^// ===== (sub_[0-9A-F]+)\s+(.*?)\s+size=(\d+)(.*?)=====$")


def load():
    funcs = []
    for path in sorted(glob.glob(os.path.join(DECOMP, "*.c"))):
        cur = None
        lines = []
        with open(path, encoding="utf-8", errors="replace") as fh:
            for line in fh:
                m = HDR.match(line.rstrip("\n"))
                if m:
                    if cur:
                        funcs.append((cur, lines, path))
                    cur = (int(m.group(1)[4:], 16), m.group(2), int(m.group(3)))
                    lines = [line]
                elif cur:
                    lines.append(line)
        if cur:
            funcs.append((cur, lines, path))
    funcs.sort()
    return funcs


def main():
    args = sys.argv[1:]
    funcs = load()
    if not funcs:
        sys.exit("no decompiled functions in " + DECOMP)
    mode = "show"
    if args and args[0] in ("-l", "--list", "-f", "--find"):
        mode = "list" if args[0] in ("-l", "--list") else "find"
        args = args[1:]
    arg = args[0] if args else None
    if arg is None:
        sys.exit(__doc__)
    if mode == "list":
        n = int(arg, 0)
        for (rva, name, size), _, path in funcs[:n]:
            print("%05X  %-40s %6d  %s" % (rva, name, size, os.path.basename(path)))
        print("total %d functions" % len(funcs))
        return
    if mode == "find":
        pat = re.compile(re.escape(arg), re.I)
        hits = 0
        for (rva, name, size), body, path in funcs:
            if pat.search("".join(body)):
                print("\n// %s:%05X %s (size=%d)" % (os.path.basename(path), rva, name, size))
                print("".join(body[:8]).rstrip())
                hits += 1
        print("\n%d matches" % hits)
        return
    if re.fullmatch(r"[0-9A-Fa-f]+", arg):
        want = int(arg, 16)
        found = [f for f in funcs if f[0][0] == want]
    else:
        q = arg.lower()
        found = [f for f in funcs if q in f[0][1].lower()]
        if not found and re.fullmatch(r"sub_[0-9A-Fa-f]+", arg):
            want = int(arg[4:], 16)
            found = [f for f in funcs if f[0][0] == want]
    if not found:
        sys.exit("no function matching %r" % arg)
    for (rva, name, size), body, path in found[:10]:
        sys.stdout.write("// source: %s\n" % path)
        sys.stdout.write("".join(body))
        print("\n")


if __name__ == "__main__":
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass
    main()
