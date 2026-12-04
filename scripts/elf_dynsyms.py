#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Print the defined dynamic symbols of a 32-bit little-endian ELF shared object, one per line, sorted.

Reads them through the program headers (PT_DYNAMIC -> DT_HASH, DT_SYMTAB, DT_STRTAB), so it also works on the head
unit's boot-image libraries such as /boot/lib/libc.so.3, whose section headers mkifs stripped (nm -D needs them).

    elf_dynsyms.py runtime/libc.so.3 > runtime/libc.so.3.dynsyms
"""
import struct
import sys

PT_LOAD, PT_DYNAMIC = 1, 2
DT_NULL, DT_HASH, DT_STRTAB, DT_SYMTAB = 0, 4, 5, 6


def main(path):
    data = open(path, "rb").read()
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        sys.exit(f"{path}: not a 32-bit little-endian ELF")
    (phoff,) = struct.unpack_from("<I", data, 28)
    phentsize, phnum = struct.unpack_from("<HH", data, 42)
    loads, dynamic = [], None
    for i in range(phnum):
        p_type, p_offset, p_vaddr, _, p_filesz, _, _, _ = struct.unpack_from("<8I", data, phoff + i * phentsize)
        if p_type == PT_LOAD:
            loads.append((p_vaddr, p_offset, p_filesz))
        elif p_type == PT_DYNAMIC:
            dynamic = (p_offset, p_filesz)
    if dynamic is None:
        sys.exit(f"{path}: no PT_DYNAMIC")

    def off(vaddr):
        for v, o, n in loads:
            if v <= vaddr < v + n:
                return vaddr - v + o
        sys.exit(f"{path}: address {vaddr:#x} is outside every PT_LOAD")

    tags = {}
    for pos in range(dynamic[0], dynamic[0] + dynamic[1], 8):
        tag, val = struct.unpack_from("<iI", data, pos)
        if tag == DT_NULL:
            break
        tags.setdefault(tag, val)
    for t in (DT_HASH, DT_STRTAB, DT_SYMTAB):
        if t not in tags:
            sys.exit(f"{path}: dynamic tag {t} missing")
    (nchain,) = struct.unpack_from("<I", data, off(tags[DT_HASH]) + 4)
    symtab, strtab = off(tags[DT_SYMTAB]), off(tags[DT_STRTAB])

    names = set()
    for i in range(1, nchain):
        st_name, _, _, _, _, st_shndx = struct.unpack_from("<IIIBBH", data, symtab + i * 16)
        if st_shndx == 0:  # undefined: imported, not provided
            continue
        end = data.index(b"\0", strtab + st_name)
        name = data[strtab + st_name : end].decode("ascii", "replace")
        if name:
            names.add(name)
    print("\n".join(sorted(names)))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
