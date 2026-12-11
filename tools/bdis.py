"""Disassembles the linked Blitz program (decomp/game/code.bin) with its names: python tools/bdis.py <name|hex addr> [end name|hex addr|count]"""
import sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_32

BASE = 0x10000000
code = open("decomp/game/code.bin", "rb").read()
names, addr_of = {}, {}
for line in open("decomp/game/symbols.tsv"):
    a, n, _ = line.rstrip("\n").split("\t")
    names.setdefault(int(a, 16), n)
    addr_of[n] = int(a, 16)


def resolve(s):
    return addr_of[s] if s in addr_of else int(s, 16)


def cstr(a):
    o = a - BASE
    if 0 <= o < len(code):
        e = code.find(b"\0", o, o + 120)
        s = code[o:e] if e > 0 else b""
        if s and all(32 <= c < 127 or c >= 0xa0 for c in s):
            return repr(s.decode("latin1"))
    return None


start = resolve(sys.argv[1])
arg = sys.argv[2] if len(sys.argv) > 2 else "200"
end = resolve(arg) if not arg.isdigit() else None
count = int(arg) if arg.isdigit() else 100000
md = Cs(CS_ARCH_X86, CS_MODE_32)
n = 0
for ins in md.disasm(code[start - BASE:], start):
    if (end and ins.address >= end) or n >= count:
        break
    if ins.address in names:
        print(f"{names[ins.address]}:")
    note = ""
    for tok in ins.op_str.replace("[", " ").replace("]", " ").replace(",", " ").split():
        if tok.startswith("0x"):
            v = int(tok, 16)
            if v in names:
                note += " " + names[v]
                s = cstr(v)
                if s:
                    note += "=" + s
    print(f"  {ins.address:08x} {ins.mnemonic:6} {ins.op_str}{'   ;' + note if note else ''}")
    n += 1
