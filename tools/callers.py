"""Lists the functions of the linked Blitz program that call a name: python tools/callers.py <name> [...]"""
import bisect
import struct
import sys

BASE = 0x10000000
code = open("decomp/game/code.bin", "rb").read()
funcs, addr_of = [], {}
for line in open("decomp/game/symbols.tsv"):
    a, n, k = line.rstrip("\n").split("\t")
    addr_of[n] = int(a, 16)
    if k == "func":
        funcs.append((int(a, 16), n))
funcs.sort()
starts = [a for a, _ in funcs]
for name in sys.argv[1:]:
    t = addr_of[name]
    hits = []
    for o in range(len(code) - 5):
        if code[o] == 0xE8 and BASE + o + 5 + struct.unpack_from("<i", code, o + 1)[0] == t:
            i = bisect.bisect_right(starts, BASE + o) - 1
            hits.append("%08x in %s" % (BASE + o, funcs[i][1] if i >= 0 else "?"))
    print(name, ":", ", ".join(hits) or "no calls")
