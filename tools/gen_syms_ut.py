#!/usr/bin/env python3
"""Find the functions of Ultimate Trial (a GCC build of the OoT decomp) in the decompressed ROM and write the symbol
file N64Recomp reads. Nothing is known by name except what tools/data/ut_names.txt lists ("address name")."""
import argparse
import bisect
import struct
import sys
from pathlib import Path

import rabbitizer

ROOT = Path(__file__).resolve().parent.parent
NAMES = ROOT / "tools/data/ut_names.txt"

DMADATA = 0x111F0
BOOT = ("boot", 0x1060, 0x80000460, 0x80007FFC)
CODE = ("code", 0xBBD000, 0x8001AAC0, None)
CODE_SIZE = 0x11A650
R32, R26, HI16, LO16 = 2, 4, 5, 6
RELOC = {R32: "R_MIPS_32", R26: "R_MIPS_26", HI16: "R_MIPS_HI16", LO16: "R_MIPS_LO16"}


def s16(x):
    return x - 0x10000 if x & 0x8000 else x


class Section:
    def __init__(self, rom, name, start, vram, text, total, reloc=False):
        self.rom, self.name, self.start, self.vram, self.text, self.total = rom, name, start, vram, text, total
        self.reloc = reloc
        self.end = vram + text
        self.words = struct.unpack_from(f">{total // 4}I", rom, start)
        self.funcs, self.relocs, self.calls, self.ptrs, self.tables = {}, [], set(), set(), {}

    def w(self, vram):
        return self.words[(vram - self.vram) >> 2]

    def has(self, vram):
        return self.vram <= vram < self.vram + self.total


def branch_target(w, pc):
    op, rt = w >> 26, (w >> 16) & 31
    if op in (4, 5, 6, 7, 20, 21, 22, 23) or (op == 1 and (rt & 0xC) == 0) or (op == 17 and (w >> 21) & 31 == 8):
        return pc + 4 + s16(w & 0xFFFF) * 4
    return None


def always(w):
    # b is beq $zero, $zero (or any register with itself), or bgez $zero
    op, rs, rt = w >> 26, (w >> 21) & 31, (w >> 16) & 31
    return (op == 4 and rs == rt) or (op == 1 and rs == 0 and rt == 1)


def sweep(sec, start, hard_end, starts):
    """End of the function at start. starts: sorted addresses that are known to begin a function."""
    i = bisect.bisect_right(starts, start)
    limit = min(hard_end, starts[i] if i < len(starts) else hard_end)
    pc = far = start
    reg = {}
    while pc < limit:
        w = sec.w(pc)
        op, rs, rt, rd, imm = w >> 26, (w >> 21) & 31, (w >> 16) & 31, (w >> 11) & 31, s16(w & 0xFFFF)
        leave = False
        t = branch_target(w, pc)
        if t is not None:
            if start <= t < limit:
                far = max(far, t)
            leave = always(w)
        elif op == 2:
            # a tail call, this compiler only uses b inside a function
            leave = True
        elif op == 0 and w & 0x3F == 8:
            leave = True
            # $t9 is only used for calls, so jr $t9 is a tail call through a table of functions
            if rs not in (25, 31) and rs in reg:
                table = reg[rs]
                n = 0
                while sec.has(table + n * 4) and table & 3 == 0 and start <= sec.w(table + n * 4) < limit:
                    far = max(far, sec.w(table + n * 4))
                    n += 1
                if n:
                    sec.tables[table] = n
        # constants, enough to follow a jump table's address into the jr
        if op == 15:
            reg[rt] = (w & 0xFFFF) << 16
        elif op in (9, 35) and rs in reg:
            # a load keeps the address it came from, that's the table
            reg[rt] = (reg[rs] + imm) & 0xFFFFFFFF
        elif op == 0 and w & 0x3F == 0x21 and (rs in reg) != (rt in reg):
            reg[rd] = reg[rs] if rs in reg else reg[rt]
        elif op == 0:
            if w & 0x3F != 8:
                reg.pop(rd, None)
        elif 8 <= op < 15 or 32 <= op < 40 or op == 26 or op == 27:
            reg.pop(rt, None)
        elif op in (16, 17) and rs < 3:
            reg.pop(rt, None)
        elif op == 3:
            for r in (1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 24, 25):
                reg.pop(r, None)
        if leave and pc >= far:
            return min(pc + 8, limit)
        pc += 4
    return limit


def scan(sec, a, b):
    """Call targets and addresses built by lui/addiu between a and b."""
    hi = {}
    for pc in range(a, b, 4):
        w = sec.w(pc)
        op, rs, rt = w >> 26, (w >> 21) & 31, (w >> 16) & 31
        if op in (2, 3):
            sec.calls.add((pc & 0xF0000000) | (w & 0x3FFFFFF) << 2)
        elif op == 15:
            hi[rt] = (w & 0xFFFF) << 16
        elif op == 9 and rs in hi:
            sec.ptrs.add((hi[rs] + s16(w & 0xFFFF)) & 0xFFFFFFFF)


def find_funcs(sec, starts, blobs=()):
    sec.funcs, sec.tables = {}, {}
    order = sorted(starts)
    pc = sec.vram
    while pc < sec.end:
        blob = next((e for s, e in blobs if s <= pc < e), None)
        if blob:
            pc = blob
            continue
        if sec.w(pc) == 0:
            pc += 4
            continue
        end = sweep(sec, pc, sec.end, order)
        sec.funcs[pc] = end - pc
        pc = end


def merge_split(sec):
    """A branch never leaves its function, so pieces that branch into each other are one function (switch cases whose
    jump table wasn't followed, mostly)."""
    while True:
        order = sorted(sec.funcs)
        for a in order:
            hit = None
            for pc in range(a, a + sec.funcs[a], 4):
                t = branch_target(sec.w(pc), pc)
                if t is not None and sec.vram <= t < sec.end and not a <= t < a + sec.funcs[a]:
                    hit = t
                    break
            if hit is None:
                continue
            first = order[max(bisect.bisect_right(order, min(hit, a)) - 1, 0)]
            last = order[bisect.bisect_right(order, max(hit, a)) - 1]
            end = last + sec.funcs[last]
            for x in order:
                if first < x < end:
                    if x in sec.calls:
                        print(f"{sec.name}: {x:08X} is called but sits inside {first:08X}", file=sys.stderr)
                    del sec.funcs[x]
            sec.funcs[first] = end - first
            break
        else:
            return


def overlay_relocs(sec, raw, end):
    hi, seen = {}, {}
    for e in raw:
        if e >> 30 != 1:
            continue
        kind, v = (e >> 24) & 0x3F, sec.vram + (e & 0xFFFFFF)
        w = sec.w(v)
        if kind == R26:
            seen.setdefault(v, (kind, 0x80000000 | (w & 0x3FFFFFF) << 2))
        elif kind == HI16:
            hi[(w >> 16) & 31] = (v, (w & 0xFFFF) << 16)
        elif kind == LO16:
            if (w >> 21) & 31 not in hi:
                print(f"{sec.name}: LO16 without HI16 at {v:08X}", file=sys.stderr)
                continue
            hv, val = hi[(w >> 21) & 31]
            t = (val + s16(w & 0xFFFF)) & 0xFFFFFFFF
            seen.setdefault(hv, (HI16, t))
            seen.setdefault(v, (LO16, t))
        elif kind == R32:
            seen.setdefault(v, (kind, w))
    for v, (kind, t) in sorted(seen.items()):
        if sec.vram <= t <= end:
            sec.relocs.append((v, kind, t))
        else:
            print(f"{sec.name}: reloc at {v:08X} points outside, {t:08X}", file=sys.stderr)


def files(rom):
    entries, pos = [], DMADATA
    while True:
        s, e, _, _ = struct.unpack_from(">IIII", rom, pos)
        if e == 0 and entries:
            break
        entries.append((s, e))
        pos += 16
    names, p = [], rom.find(b"makerom\0")
    for _ in entries:
        q = rom.index(b"\0", p)
        names.append(rom[p:q].decode())
        p = (q + 4) & ~3
    return dict(zip(names, entries))


def load(path):
    rom = Path(path).read_bytes()
    boot = Section(rom, *BOOT[:3], BOOT[3] - BOOT[2], DMADATA - BOOT[1])
    code = Section(rom, *CODE[:3], CODE_TEXT_END - CODE[2], CODE_SIZE)
    overlays = []
    code_words = {}
    for i, w in enumerate(code.words):
        code_words.setdefault(w, []).append(i)
    for name, (s, e) in files(rom).items():
        if not name.startswith("ovl_"):
            continue
        # every overlay table in code has the file's start and end followed by its vram start and end
        vram = next((code.words[i + 2] for i in code_words.get(s, []) if code.words[i + 1] == e), None)
        if vram is None or vram < 0x80800000:
            print(f"{name}: not in any overlay table", file=sys.stderr)
            continue
        hdr = e - struct.unpack_from(">I", rom, e - 4)[0]
        text, data, ro, bss, n = struct.unpack_from(">5I", rom, hdr)
        if text == 0:
            continue
        sec = Section(rom, name, s, vram, text, e - s, True)
        raw = struct.unpack_from(f">{n}I", rom, hdr + 20)
        overlay_relocs(sec, raw, vram + (e - s) + bss)
        sec.data_ptrs = {sec.w(sec.vram + (text if x >> 30 == 2 else text + data) + (x & 0xFFFFFF))
                         for x in raw if x >> 30 in (2, 3) and (x >> 24) & 0x3F == R32}
        overlays.append(sec)
    return rom, boot, code, overlays


CODE_TEXT_END = 0x800F9B58
BOOT_BLOBS = [(0x80007C60, 0x80007D30)]  # RSP code that answers the CIC-6105
CODE_BLOBS = [
    (0x800C2528, 0x800C2F80),  # tables of the jpeg decoder
    (0x800F13C0, 0x800F4720),  # RSP microcode, the hack's own code follows it
]


# Functions only reached through a pointer in data, and swallowed by the one before: their jump tables are next to each
# other, so the first function's seems to go on. tools/find_gaps_ut.py looks for these.
POINTED = {
    "code": {0x8001C5A0},  # EnItem00_Draw
    "ovl_En_Part": {0x80AB0508},  # EnPart_Draw
}


def analyze(boot, code, overlays):
    static = [boot, code]
    starts = {s.name: set() for s in static}
    # calls and pointers come out of the functions, which are found with the calls, so go around until it settles
    for _ in range(6):
        for s in static:
            find_funcs(s, starts[s.name], CODE_BLOBS if s is code else BOOT_BLOBS)
            s.calls, s.ptrs = set(), set()
            for a, n in s.funcs.items():
                scan(s, a, a + n)
        for o in overlays:
            if not o.calls:
                scan(o, o.vram, o.end)
        new = {}
        for s in static:
            new[s.name] = {t for x in static + overlays for t in x.calls if s.vram <= t < s.end and t & 3 == 0}
            new[s.name] |= POINTED.get(s.name, set())
        if new == starts:
            break
        starts = new
    merge_split(boot)
    merge_split(code)
    for o in overlays:
        st = {t for t in o.calls if o.vram <= t < o.end}
        # code only takes the address of functions, never of a label
        st |= {t for v, k, t in o.relocs if k == LO16 and o.vram <= t < o.end}
        find_funcs(o, st | POINTED.get(o.name, set()))
        merge_split(o)
    return static


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rom")
    ap.add_argument("-o", "--output", required=True)
    args = ap.parse_args()
    rom, boot, code, overlays = load(args.rom)
    analyze(boot, code, overlays)
    sections = [boot, code] + overlays

    names = {}
    if NAMES.exists():
        for line in NAMES.read_text().splitlines():
            line = line.split("#")[0].split()
            if line:
                names[int(line[0], 16)] = line[1]

    bad = 0
    for s in (boot, code):
        for x in sections:
            for t in x.calls:
                if s.vram <= t < s.end and t not in s.funcs:
                    bad += 1
                    print(f"{x.name} calls {t:08X}, which isn't a function", file=sys.stderr)
        for a in names:
            if s.vram <= a < s.end and a not in s.funcs:
                sys.exit(f"{names[a]} at {a:08X} isn't a function")
    out = ["[[section]]", 'name = "entry"', "rom = 0x00001000", "vram = 0x80000400", "size = 0x60", "", "functions = [",
           '    { name = "entrypoint", vram = 0x80000400, size = 0x38 },', "]", ""]
    for s in sections:
        out += ["[[section]]", f'name = "{s.name}"', f"rom = 0x{s.start:08X}", f"vram = 0x{s.vram:08X}",
                f"size = 0x{s.text:X}", "", "functions = ["]
        for a, n in sorted(s.funcs.items()):
            name = names.get(a, f"func_{a:08X}") if not s.reloc else f"{s.name}_{a:08X}"
            out.append(f'    {{ name = "{name}", vram = 0x{a:08X}, size = 0x{n:X} }},')
        out.append("]")
        if s.reloc:
            out += ["", "relocs = ["]
            out += [f'    {{ type = "{RELOC[k]}", vram = 0x{v:08X}, target_vram = 0x{t:08X} }},' for v, k, t in s.relocs]
            out.append("]")
        out.append("")
    Path(args.output).write_text("\n".join(out))
    print(f"{len(sections)} sections, {sum(len(s.funcs) for s in sections)} functions ({len(boot.funcs)} boot, "
          f"{len(code.funcs)} code), {len(names)} named, {bad} bad call targets")


if __name__ == "__main__":
    main()
