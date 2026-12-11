"""Print printable ASCII strings (min length N) from files; optional regex filter.

usage: strings.py [-n N] [-g REGEX] [-o] files...   (-o: show file offset)
"""
import argparse
import re

ap = argparse.ArgumentParser()
ap.add_argument("-n", type=int, default=5)
ap.add_argument("-g", default=None)
ap.add_argument("-o", action="store_true")
ap.add_argument("files", nargs="+")
a = ap.parse_args()
pat = re.compile(rb"[\x20-\x7e\t]{%d,}" % a.n)
flt = re.compile(a.g, re.I) if a.g else None
for f in a.files:
    data = open(f, "rb").read()
    for m in pat.finditer(data):
        s = m.group().decode("ascii")
        if flt and not flt.search(s):
            continue
        prefix = f"{f}:" if len(a.files) > 1 else ""
        print(f"{prefix}{m.start():08X} {s}" if a.o else f"{prefix}{s}")
