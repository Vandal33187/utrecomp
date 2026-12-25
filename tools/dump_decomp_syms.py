#!/usr/bin/env python3
# Dumps function and data symbols from a matching decomp build (gc-eu-mq-dbg).
# Only needed when refreshing tools/data, normal builds just read the text files.
import argparse
import struct
from pathlib import Path

SHT_SYMTAB = 2
STT_OBJECT = 1
STT_FUNC = 2


def read_elf(path):
    data = Path(path).read_bytes()
    assert data[:4] == b"\x7fELF" and data[4] == 1 and data[5] == 2, "expected a 32 bit big endian elf"
    shoff, = struct.unpack_from(">I", data, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from(">HHH", data, 0x2E)

    sections = []
    for i in range(shnum):
        sections.append(struct.unpack_from(">IIIIIIIIII", data, shoff + i * shentsize))

    def strtab(index, offset):
        base = sections[index][4]
        end = data.index(b"\0", base + offset)
        return data[base + offset:end].decode()

    names = [strtab(shstrndx, s[0]) for s in sections]

    syms = []
    for sec in sections:
        if sec[1] != SHT_SYMTAB:
            continue
        link, entsize = sec[6], sec[9]
        for off in range(sec[4], sec[4] + sec[5], entsize):
            name_off, value, size, info, _, shndx = struct.unpack_from(">IIIBBH", data, off)
            kind = info & 0xF
            if kind not in (STT_FUNC, STT_OBJECT) or shndx == 0 or shndx >= len(names):
                continue
            syms.append((names[shndx], value, size, kind, strtab(link, name_off)))
    return syms


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("elf")
    parser.add_argument("outdir")
    args = parser.parse_args()

    syms = read_elf(args.elf)
    out = Path(args.outdir)
    out.mkdir(parents=True, exist_ok=True)

    funcs = sorted({(s[0], s[1], s[2], s[4]) for s in syms if s[3] == STT_FUNC}, key=lambda s: (s[0], s[1]))
    data = sorted({(s[0], s[1], s[2], s[4]) for s in syms if s[3] == STT_OBJECT and s[0] in ("..boot", "..code", "..boot.bss", "..code.bss")}, key=lambda s: (s[0], s[1]))

    with open(out / "mqdbg_funcs.txt", "w") as f:
        for sec, vram, size, name in funcs:
            f.write(f"{sec[2:]} {vram:08X} {size:X} {name}\n")
    with open(out / "mqdbg_data.txt", "w") as f:
        for sec, vram, size, name in data:
            f.write(f"{sec[2:]} {vram:08X} {size:X} {name}\n")

    print(f"{len(funcs)} functions, {len(data)} data symbols")


if __name__ == "__main__":
    main()
