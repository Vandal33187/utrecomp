#!/usr/bin/env python3
import argparse
import hashlib
import struct
import sys
import zlib
from pathlib import Path

import crunch64

BASE_SHA1 = "ad69c91157f6705e8ab06c79fe08aad47bb57ba7"  # oot ntsc 1.0

TML_SHA1 = "5b7f9b885cd6a3453026399ef9eea74031d7e82d"  # with assets/tml.bps applied

# where each rom's file table is
DMADATA_ROM = 0x12F70
NTSC_DMADATA_ROM = 0x7430


def normalize(data):
    magic = data[:4]
    if magic == b"\x80\x37\x12\x40":
        return bytes(data)
    out = bytearray(data)
    if magic == b"\x37\x80\x40\x12":
        out[0::2], out[1::2] = data[1::2], data[0::2]
    elif magic == b"\x40\x12\x37\x80":
        out[0::4], out[1::4], out[2::4], out[3::4] = data[3::4], data[2::4], data[1::4], data[0::4]
    else:
        raise ValueError("not an n64 rom")
    return bytes(out)


def read_vint(buf, pos):
    data = 0
    shift = 1
    while True:
        x = buf[pos]
        pos += 1
        data += (x & 0x7F) * shift
        if x & 0x80:
            return data, pos
        shift <<= 7
        data += shift


def apply_bps(src, patch):
    if patch[:4] != b"BPS1":
        raise ValueError("not a bps patch")
    src_crc, dst_crc, patch_crc = struct.unpack("<III", patch[-12:])
    if zlib.crc32(patch[:-4]) != patch_crc:
        raise ValueError("bps patch is corrupt")
    if zlib.crc32(src) != src_crc:
        raise ValueError("bps source rom does not match")

    pos = 4
    src_size, pos = read_vint(patch, pos)
    dst_size, pos = read_vint(patch, pos)
    meta_size, pos = read_vint(patch, pos)
    pos += meta_size

    out = bytearray(dst_size)
    o = src_rel = dst_rel = 0
    end = len(patch) - 12
    while pos < end:
        cmd, pos = read_vint(patch, pos)
        length = (cmd >> 2) + 1
        cmd &= 3
        if cmd == 0:
            out[o:o + length] = src[o:o + length]
            o += length
        elif cmd == 1:
            out[o:o + length] = patch[pos:pos + length]
            pos += length
            o += length
        else:
            off, pos = read_vint(patch, pos)
            off = -(off >> 1) if off & 1 else off >> 1
            if cmd == 2:
                src_rel += off
                out[o:o + length] = src[src_rel:src_rel + length]
                src_rel += length
                o += length
            else:
                dst_rel += off
                # can overlap, copy byte by byte
                for _ in range(length):
                    out[o] = out[dst_rel]
                    o += 1
                    dst_rel += 1

    if zlib.crc32(out) != dst_crc:
        raise ValueError("bps output crc mismatch")
    return bytes(out)


def dma_entries(rom, pos):
    entries = []
    while True:
        vstart, vend, pstart, pend = struct.unpack_from(">IIII", rom, pos)
        if vend == 0 and entries:
            break
        entries.append((vstart, vend, pstart, pend))
        pos += 16
    return entries


def decompress(rom):
    entries = dma_entries(rom, DMADATA_ROM)
    # keep this in sync with tml::decompress_rom
    size = max(e[1] for e in entries)
    size = (size + 0xFFF) & ~0xFFF
    out = bytearray(size)

    for vstart, vend, pstart, pend in entries:
        if vend <= vstart:
            continue
        if pend == 0:
            out[vstart:vend] = rom[pstart:pstart + (vend - vstart)]
        else:
            data = crunch64.yaz0.decompress(rom[pstart:pend])
            if len(data) < vend - vstart:
                raise ValueError(f"short file at vrom {vstart:08X}")
            out[vstart:vend] = data[:vend - vstart]

    # rewrite dmadata so it describes the uncompressed layout
    for i, (vstart, vend, pstart, pend) in enumerate(entries):
        if vend > vstart:
            pstart, pend = vstart, 0
        struct.pack_into(">IIII", out, DMADATA_ROM + i * 16, vstart, vend, pstart, pend)

    return bytes(out)


def load(path):
    return normalize(Path(path).read_bytes())


def sha1(data):
    return hashlib.sha1(data).hexdigest()


def write_drop_models(base, output):
    files = {e[0]: e for e in dma_entries(base, NTSC_DMADATA_ROM)}
    objects = {
        "sVanillaMagicJars": 0x0154C000,
        "sVanillaArrows": 0x015B3000,
        "sVanillaSeeds": 0x016F2000,
    }
    arrays = ["/* written by tools/romtool.py */"]
    for name, vrom in objects.items():
        start, end, physical_start, physical_end = files[vrom]
        data = bytearray(crunch64.yaz0.decompress(base[physical_start:physical_end]))
        if len(data) != end - start:
            raise ValueError(f"unexpected size for object at vrom {vrom:08X}")

        # These models share a reflection texture in gameplay_keep. TML's copy is at a different offset.
        for offset in range(0, len(data), 8):
            command, texture = struct.unpack_from(">II", data, offset)
            if command >> 24 == 0xFD and texture == 0x04032930:
                struct.pack_into(">I", data, offset + 4, 0x04032490)

        words = [f"0x{word:08X}" for (word,) in struct.iter_unpack(">I", data)]
        rows = [", ".join(words[i:i + 8]) for i in range(0, len(words), 8)]
        arrays.append(f"static const u32 {name}[] __attribute__((aligned(16))) = {{\n    " +
                      ",\n    ".join(rows) + ",\n};")
    output.write_text("\n\n".join(arrays) + "\n")


def cmd_patch(args):
    base = load(args.base)
    if sha1(base) != BASE_SHA1:
        sys.exit(f"{args.base} is not an ntsc 1.0 rom (sha1 {sha1(base)})")
    rom = apply_bps(base, Path(args.bps).read_bytes())
    if sha1(rom) != TML_SHA1:
        print(f"warning: patched rom sha1 is {sha1(rom)}, expected {TML_SHA1}", file=sys.stderr)
    Path(args.output).write_bytes(rom)
    if args.drop_models is not None:
        write_drop_models(base, args.drop_models)


def cmd_decompress(args):
    rom = load(args.rom)
    Path(args.output).write_bytes(decompress(rom))


def main():
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("patch", help="apply the bps to an ntsc 1.0 rom")
    p.add_argument("base")
    p.add_argument("bps")
    p.add_argument("-o", "--output", required=True)
    p.add_argument("--drop-models", type=Path, help="write the vanilla item drop models as a C header")
    p.set_defaults(func=cmd_patch)

    p = sub.add_parser("decompress", help="decompress every file to its vrom")
    p.add_argument("rom")
    p.add_argument("-o", "--output", required=True)
    p.set_defaults(func=cmd_decompress)

    args = parser.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
