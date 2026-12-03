#!/usr/bin/env python3
"""List the functions in a PS4 module (ELF made by self2elf.py) from its unwind table.

PS4 modules keep an .eh_frame_hdr lookup table with one entry per function that has unwind
information, which is nearly every compiled function. That gives the start address of each
function without disassembling anything, which is the starting point for recompiling a module.

    python3 tools/function_inventory.py eboot.elf            # summary
    python3 tools/function_inventory.py eboot.elf --list     # one "start size" line per function
"""
import struct
import sys

PT_LOAD = 1
PT_GNU_EH_FRAME = 0x6474E550


def read_encoded(data, off, enc, pc):
    """Read one DWARF pointer-encoded value; returns (value, new offset)."""
    fmt = enc & 0x0F
    if fmt == 0x03:
        val, size = struct.unpack_from('<I', data, off)[0], 4
    elif fmt == 0x0B:
        val, size = struct.unpack_from('<i', data, off)[0], 4
    elif fmt == 0x04:
        val, size = struct.unpack_from('<Q', data, off)[0], 8
    elif fmt == 0x0C:
        val, size = struct.unpack_from('<q', data, off)[0], 8
    else:
        raise ValueError(f'unsupported pointer encoding {enc:#x}')
    app = enc & 0x70
    if app == 0x10:
        val += pc
    elif app == 0x30:
        val += pc  # caller passes the table base as pc for datarel
    return val & 0xFFFFFFFFFFFFFFFF, off + size


def load(path):
    data = open(path, 'rb').read()
    if data[:4] != b'\x7fELF':
        sys.exit(f'{path}: not an ELF (convert it with self2elf.py first)')
    phoff = struct.unpack_from('<Q', data, 0x20)[0]
    phnum = struct.unpack_from('<H', data, 0x38)[0]
    phs = [struct.unpack_from('<IIQQQQQQ', data, phoff + 56 * i) for i in range(phnum)]
    return data, phs


def functions(data, phs):
    hdr = [p for p in phs if p[0] == PT_GNU_EH_FRAME]
    if not hdr:
        return []
    _, _, off, vaddr = hdr[0][:4]
    ptr_enc, count_enc, table_enc = data[off + 1], data[off + 2], data[off + 3]
    pos = off + 4
    _, pos = read_encoded(data, pos, ptr_enc, vaddr + (pos - off))
    count, pos = read_encoded(data, pos, count_enc, vaddr + (pos - off))
    starts = []
    for _ in range(count):
        start, pos = read_encoded(data, pos, table_enc, vaddr)
        _, pos = read_encoded(data, pos, table_enc, vaddr)
        starts.append(start)
    return sorted(set(starts))


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    data, phs = load(sys.argv[1])
    code = [(p[3], p[3] + p[5]) for p in phs if p[0] == PT_LOAD and p[1] & 1]
    starts = functions(data, phs)
    code_end = max((e for _, e in code), default=0)
    sizes = [(b - a) for a, b in zip(starts, starts[1:] + [code_end])]
    if '--list' in sys.argv:
        for start, size in zip(starts, sizes):
            print(f'{start:#x} {size}')
        return
    total = sum(e - s for s, e in code)
    print(f'{sys.argv[1]}: {total / 1e6:.1f} MB of code, {len(starts)} functions')
    if sizes:
        sizes_sorted = sorted(sizes)
        print(f'  median {sizes_sorted[len(sizes) // 2]} bytes, largest {sizes_sorted[-1]} bytes')


if __name__ == '__main__':
    main()
