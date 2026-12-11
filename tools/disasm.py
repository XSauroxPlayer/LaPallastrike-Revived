"""Disassemble a PE (x86) around RVAs: disasm.py FILE RVA[:BEFORE:AFTER] ...  (hex RVAs, byte counts)"""
import sys

import capstone
import pefile


def main() -> None:
    pe = pefile.PE(sys.argv[1])
    base = pe.OPTIONAL_HEADER.ImageBase
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    for arg in sys.argv[2:]:
        parts = arg.split(":")
        rva = int(parts[0], 16)
        before = int(parts[1], 0) if len(parts) > 1 else 0x30
        after = int(parts[2], 0) if len(parts) > 2 else 0x40
        start = rva - before
        code = pe.get_data(start, before + after)
        print(f"== rva 0x{rva:X} (va 0x{base + rva:X})")
        for ins in md.disasm(code, base + start):
            mark = " <==" if ins.address == base + rva else ""
            print(f"  {ins.address - base:08X}  {ins.bytes.hex():<20} {ins.mnemonic} {ins.op_str}{mark}")


if __name__ == "__main__":
    main()
