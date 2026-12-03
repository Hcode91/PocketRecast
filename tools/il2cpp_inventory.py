#!/usr/bin/env python3
"""List the assemblies in an IL2CPP global-metadata.dat (v29, Unity 2021.3) with their type and
method counts, to size a port. Prints nothing from the game beyond assembly names and counts.

usage: il2cpp_inventory.py global-metadata.dat
"""
import struct
import sys

SECTIONS = [
    "stringLiteral", "stringLiteralData", "string", "events", "properties", "methods",
    "parameterDefaultValues", "fieldDefaultValues", "fieldAndParameterDefaultValueData",
    "fieldMarshaledSizes", "parameters", "fields", "genericParameters",
    "genericParameterConstraints", "genericContainers", "nestedTypes", "interfaces",
    "vtableMethods", "interfaceOffsets", "typeDefinitions", "images", "assemblies",
]
TYPE_DEF_SIZE = 88   # v29: 16 int32, 8 uint16, bitfield, token
IMAGE_DEF_SIZE = 40  # v29: 10 int32


def main(path: str) -> None:
    data = open(path, "rb").read()
    magic, version = struct.unpack_from("<Ii", data, 0)
    if magic != 0xFAB11BAF:
        sys.exit("not an IL2CPP metadata file")
    if version != 29:
        print(f"warning: metadata version {version}, layout assumed for 29", file=sys.stderr)
    header = {name: struct.unpack_from("<ii", data, 8 + i * 8) for i, name in enumerate(SECTIONS)}

    def string(index: int) -> str:
        start = header["string"][0] + index
        return data[start:data.index(b"\0", start)].decode("utf-8", "replace")

    types_off, types_size = header["typeDefinitions"]
    method_counts = [struct.unpack_from("<16i8H", data, types_off + i * TYPE_DEF_SIZE)[16]
                     for i in range(types_size // TYPE_DEF_SIZE)]
    images_off, images_size = header["images"]
    rows = []
    for i in range(images_size // IMAGE_DEF_SIZE):
        name_index, _, type_start, type_count = struct.unpack_from("<4i", data, images_off + i * IMAGE_DEF_SIZE)
        methods = sum(method_counts[type_start:type_start + type_count])
        rows.append((methods, type_count, string(name_index)))
    for methods, types, name in sorted(rows, reverse=True):
        print(f"{name:48s} types={types:6d} methods={methods:7d}")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
