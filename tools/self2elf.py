#!/usr/bin/env python3
"""Turn a PS4 fake-signed SELF (eboot.bin, *.prx, *.sprx from an fPKG install) into a plain ELF.

Each program segment is stored as its own SELF entry; entries with the "blocked" flag (0x800)
hold the data for program header (flags >> 20). Deflated entries (flag 0x8) are inflated.
The ELF header and program headers follow the SELF entry table.

usage: self2elf.py input.prx output.elf
"""
import struct
import sys
import zlib


def convert(data: bytes) -> bytes:
    if data[:4] == b"\x7fELF":
        return data
    if struct.unpack_from("<I", data, 0)[0] != 0x1D3D154F:
        raise ValueError("not a PS4 SELF")
    count = struct.unpack_from("<H", data, 0x18)[0]
    entries = [struct.unpack_from("<QQQQ", data, 0x20 + i * 32) for i in range(count)]
    elf_at = 0x20 + count * 32
    phoff = struct.unpack_from("<Q", data, elf_at + 0x20)[0]
    phnum = struct.unpack_from("<H", data, elf_at + 0x38)[0]
    phdrs = [struct.unpack_from("<IIQQQQQQ", data, elf_at + phoff + 56 * i) for i in range(phnum)]
    out = bytearray(max(p[2] + p[6] for p in phdrs) + 0x10)
    head = data[elf_at:elf_at + phoff + 56 * phnum]
    out[:len(head)] = head
    for flags, offset, size, _ in entries:
        if not flags & 0x800:
            continue
        index = (flags >> 20) & 0xFFF
        if index >= phnum:
            continue
        chunk = data[offset:offset + size]
        if flags & 0x8:
            chunk = zlib.decompress(chunk)
        file_offset = phdrs[index][2]
        out[file_offset:file_offset + len(chunk)] = chunk
    return bytes(out)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    with open(sys.argv[1], "rb") as f:
        result = convert(f.read())
    with open(sys.argv[2], "wb") as f:
        f.write(result)
