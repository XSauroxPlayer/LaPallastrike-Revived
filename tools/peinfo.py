"""Print PE header, sections, imports and resources of a file (no execution)."""
import datetime
import sys

import pefile


def main(path: str) -> None:
    pe = pefile.PE(path)
    ts = pe.FILE_HEADER.TimeDateStamp
    print(f"{path}\n  timestamp 0x{ts:08X} {datetime.datetime.fromtimestamp(ts, datetime.UTC):%Y-%m-%d %H:%M}"
          f"  imagebase 0x{pe.OPTIONAL_HEADER.ImageBase:X}  entry 0x{pe.OPTIONAL_HEADER.AddressOfEntryPoint:X}")
    for s in pe.sections:
        print(f"  {s.Name.rstrip(b'\0').decode(errors='replace'):8} va 0x{s.VirtualAddress:06X} vsz 0x{s.Misc_VirtualSize:06X}"
              f" raw 0x{s.SizeOfRawData:06X} entropy {s.get_entropy():.2f}")
    print(f"  file size {len(pe.__data__)}, overlay at 0x{pe.get_overlay_data_start_offset() or 0:X}")
    for imp in getattr(pe, "DIRECTORY_ENTRY_IMPORT", []):
        names = [(i.name or f"#{i.ordinal}".encode()).decode() for i in imp.imports]
        print(f"  import {imp.dll.decode()}: {', '.join(names)}")
    if hasattr(pe, "DIRECTORY_ENTRY_RESOURCE"):
        for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
            tname = str(t.name) if t.name else pefile.RESOURCE_TYPE.get(t.id, t.id)
            for e in t.directory.entries:
                ename = str(e.name) if e.name else e.id
                for lang in e.directory.entries:
                    print(f"  res {tname}/{ename}/{lang.id} size {lang.data.struct.Size}")


if __name__ == "__main__":
    for p in sys.argv[1:]:
        main(p)
