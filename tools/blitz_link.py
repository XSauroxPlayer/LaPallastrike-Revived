"""Links a Blitz3D program (the exe's RCDATA resource 1111) into a flat image Ghidra can read.

The resource: int code_size, code bytes, then three tables (int count, then per entry a NUL-terminated name and an
int): the symbols the program defines (name -> offset), its relative relocations and its absolute relocations
(name -> offset of a 32-bit field in the code). Names the program does not define belong to the runtime (bbXxx
commands as _fxxx, helpers as __bbXxx): each gets a 16-byte stub (a `ret`) after the code.

Usage: python tools/blitz_link.py "<Stra cars.exe>" <outdir>
  -> outdir/code.bin (loaded at BASE), outdir/symbols.tsv (address, name, kind: func/data/ext)
"""
import struct
import sys
from pathlib import Path

import pefile

BASE = 0x10000000


def read_module(exe):
    pe = pefile.PE(exe)
    for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
        if t.id == 10:
            for n in t.directory.entries:
                if n.id == 1111:
                    e = n.directory.entries[0].data.struct
                    return pe.get_data(e.OffsetToData, e.Size)
    raise SystemExit("no RCDATA 1111: not a Blitz3D program")


def parse(d):
    size = struct.unpack_from("<i", d, 0)[0]
    code = bytearray(d[4:4 + size])
    o = 4 + size
    tables = []
    for _ in range(3):
        n = struct.unpack_from("<i", d, o)[0]
        o += 4
        t = []
        for _ in range(n):
            e = d.index(b"\0", o)
            name = d[o:e].decode("latin1")
            o = e + 1
            t.append((name, struct.unpack_from("<i", d, o)[0]))
            o += 4
        tables.append(t)
    return code, dict(tables[0]), tables[1], tables[2]


def main():
    exe, out = sys.argv[1], Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    code, syms, rel, absr = parse(read_module(exe))
    ext_base = (len(code) + 0xfff) & ~0xfff
    ext = {}
    for name, _ in rel + absr:
        if name not in syms and name not in ext:
            ext[name] = ext_base + 16 * len(ext)
    image = code + bytes(ext_base - len(code)) + b"".join(b"\xc3" + bytes(15) for _ in ext)
    addr = lambda name: BASE + (syms[name] if name in syms else ext[name])
    for name, off in rel:   # rel32: the field holds the addend (-4 for a call)
        v = struct.unpack_from("<i", image, off)[0]
        struct.pack_into("<I", image, off, (addr(name) + v - (BASE + off)) & 0xffffffff)
    for name, off in absr:
        v = struct.unpack_from("<I", image, off)[0]
        struct.pack_into("<I", image, off, (addr(name) + v) & 0xffffffff)
    (out / "code.bin").write_bytes(image)
    called = {n for n, _ in rel}
    with open(out / "symbols.tsv", "w") as f:
        for name, off in sorted(syms.items(), key=lambda kv: kv[1]):
            kind = "func" if name.startswith("_f") or name in called or name.endswith(("_begin", "_leave")) \
                or name == "__MAIN" else "data"
            f.write(f"{BASE + off:08x}\t{name}\t{kind}\n")
        for name, off in ext.items():
            f.write(f"{BASE + off:08x}\t{name}\text\n")
    print(f"code {len(code)} bytes, {len(syms)} symbols, {len(ext)} runtime names, "
          f"{len(rel)} rel + {len(absr)} abs relocations -> {out}")


if __name__ == "__main__":
    main()
