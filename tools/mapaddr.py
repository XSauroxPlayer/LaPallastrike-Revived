"""The function of the port's ddraw.dll at an offset: python tools/mapaddr.py 7006 [7d20 ...] (hex offsets from the DLL's base)"""
import re
import sys

rows = []
for line in open('wrapper/build/out/Release/ddraw.map'):
    m = re.match(r'\s*000\d:([0-9a-f]{8})\s+(\S+)\s+([0-9a-f]{8})', line)
    if m:
        rows.append((int(m.group(3), 16), m.group(2)))
rows.sort()
for a in sys.argv[1:]:
    t = 0x10000000 + int(a, 16)
    best = max((r for r in rows if r[0] <= t), default=None)
    print(a, best[1] if best else '?', hex(t - best[0]) if best else '')
