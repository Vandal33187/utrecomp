#!/usr/bin/env python3
import argparse
import re
import struct
import sys
from pathlib import Path

import rabbitizer
from spimdisasm import common, mips

ROOT = Path(__file__).resolve().parent.parent
ACTOR_TABLE_H = ROOT / "lib/oot/include/tables/actor_table.h"
EFFECT_TABLE_H = ROOT / "lib/oot/include/tables/effect_ss_table.h"

ENTRY = dict(name="entry", rom=0x1000, vram=0x80000400, size=0x60)

# TML is built on the MQ debug rom, so the decomp's symbols for it still fit
FUNCS = ROOT / "tools/data/mqdbg_funcs.txt"
DATA = ROOT / "tools/data/mqdbg_data.txt"

# Layout of the decompressed rom, everything here is a vrom or a vram. The tables are (vrom, count, stride).
BOOT = dict(name="boot", rom=0x1060, vram=0x80000460, text_end=0x80009320)
CODE = dict(name="code", rom=0xA94000, vram=0x8001CE60, text_end=0x801120C0)
ACTOR_TABLE = (0xB8D440, 471, 32)
EFFECT_TABLE = (0xB8CB50, 37, 28)
GAMESTATE_TABLE = (0xB969D0, 6, 48)
KALEIDO_TABLE = (0xBA4340, 2, 28)

GAMESTATE_NAMES = ["setup", "select", "title", "play", "opening", "file_choose"]
KALEIDO_NAMES = ["kaleido_scope", "player_actor"]

# TML's own code, loaded next to code
CODE1_RECORD = 0x12F64
CODE1_NAMES = {
    0x806008E0: "Code1_CageScrub",
    0x806023E0: "Code1_LinkAnimationChange",
    0x80602D00: "Code1_SfxFilter",
    0x80602DE0: "Code1_Main",
    0x806037F0: "Code1_TitleCardDraw",
    0x80604E30: "Code1_DrawHudShadows",
    0x806053E0: "Code1_DrawCounterShadows",
}

R_MIPS_32 = 2
R_MIPS_26 = 4
R_MIPS_HI16 = 5
R_MIPS_LO16 = 6
RELOC_NAMES = {R_MIPS_32: "R_MIPS_32", R_MIPS_26: "R_MIPS_26", R_MIPS_HI16: "R_MIPS_HI16", R_MIPS_LO16: "R_MIPS_LO16"}


def log(msg):
    print(msg, file=sys.stderr)


class Rom:
    def __init__(self, data):
        self.data = data

    def u32(self, addr):
        return struct.unpack_from(">I", self.data, addr)[0]

    def table(self, spec, fmt):
        vrom, count, stride = spec
        return [struct.unpack_from(fmt, self.data, vrom + i * stride) for i in range(count)]


class Section:
    def __init__(self, name, rom, vram, size, relocatable=False):
        self.name = name
        self.rom = rom
        self.vram = vram
        self.size = size
        self.relocatable = relocatable
        self.funcs = {}
        self.relocs = []

    def word(self, rom, vram):
        return rom.u32(self.rom + vram - self.vram)

    def contains(self, vram):
        return self.vram <= vram < self.vram + self.size


def read_decomp_funcs(path):
    funcs = {}
    for line in path.read_text().splitlines():
        section, vram, size, name = line.split()
        funcs.setdefault(section, {})[int(vram, 16)] = (name, int(size, 16))
    return funcs


def read_table_names(path, macro):
    names = {}
    pattern = re.compile(r"/\* 0x([0-9A-Fa-f]+) \*/ " + macro + r"(?:_INTERNAL)?\((\w+),")
    for line in path.read_text().splitlines():
        m = pattern.search(line)
        if m:
            names[int(m.group(1), 16)] = "ovl_" + m.group(2)
    return names


def sweep(read, start, limit):
    """Linear sweep for the end of a function. Returns the address past the last delay slot."""
    pc = start
    far = start
    hi = {}
    table_addr = None

    while pc < limit:
        ins = rabbitizer.Instruction(read(pc), pc)
        name = ins.getOpcodeName()

        if name == "lui":
            hi[ins.rt.value] = (ins.getProcessedImmediate() << 16) & 0xFFFFFFFF
        elif name == "lw" and ins.rs.value in hi:
            table_addr = (hi[ins.rs.value] + ins.getProcessedImmediate()) & 0xFFFFFFFF

        exit_here = False
        if ins.isBranch():
            target = ins.getBranchVramGeneric()
            if start <= target < limit:
                far = max(far, target)
            if ins.isUnconditionalBranch():
                exit_here = True
        elif ins.isJrRa():
            exit_here = True
        elif ins.isJrNotRa():
            entries = jump_table(read, table_addr, start, limit) if table_addr else []
            if entries:
                far = max(far, max(entries))
            else:
                exit_here = True
        elif name == "j":
            target = ins.getInstrIndexAsVram()
            if start <= target < limit and target > pc:
                far = max(far, target)
            else:
                exit_here = True

        if exit_here and pc >= far:
            return pc + 8
        pc += 4

    return limit


def jump_table(read, addr, start, limit):
    entries = []
    try:
        while True:
            entry = read(addr + len(entries) * 4)
            if not (start <= entry < limit):
                break
            entries.append(entry)
    except (struct.error, IndexError, KeyError):
        pass
    return entries


def static_section(rom, desc, syms):
    size = desc["text_end"] - desc["vram"]
    sec = Section(desc["name"], desc["rom"], desc["vram"], size)
    read = lambda vram: sec.word(rom, vram)

    starts = []
    for addr in sorted(syms):
        name, size = syms[addr]
        if desc["vram"] <= addr < desc["text_end"]:
            starts.append((addr, addr + size, name))

    extra = 0
    blanked = []
    queue = list(starts)
    while queue:
        addr, end, name = queue.pop(0)
        words = [read(a) for a in range(addr, end, 4)]
        if not any(words):
            blanked.append((addr, name))
            continue

        sec.funcs[addr] = (name, end - addr)

        # the hack rewrote some functions in place and packed new ones into the leftover space
        stop = sweep(read, addr, end)
        nxt = stop
        # skip padding and the odd pointer the hack left lying around
        while nxt < end and (read(nxt) == 0 or (read(nxt) >> 24) == 0x80):
            nxt += 4
        if nxt < end and any(is_prologue(read(a)) for a in range(nxt, min(nxt + 16, end), 4)):
            sec.funcs[addr] = (name, stop - addr)
            queue.insert(0, (nxt, end, f"func_{nxt:08X}"))
            extra += 1

    # The hack zeroed some functions but left pointers to them around. On hardware that's a
    # slide of nops into whatever comes next, so make each one run through the next real function.
    real = sorted(sec.funcs)
    for addr, name in blanked:
        nxt = next((a for a in real if a > addr), None)
        if nxt is None:
            continue
        sec.funcs[addr] = (name, nxt + sec.funcs[nxt][1] - addr)

    log(f"{sec.name}: {len(sec.funcs)} functions ({extra} split out, {len(blanked)} blanked out)")
    return sec


def is_prologue(word):
    return (word >> 16) == 0x27BD and (word & 0x8000)


def parse_overlay(rom, name, vrom_start, vrom_end, vram):
    data = rom.data[vrom_start:vrom_end]
    seek = struct.unpack(">I", data[-4:])[0]
    hdr = len(data) - seek
    text_size, data_size, rodata_size, bss_size, reloc_count = struct.unpack_from(">IIIII", data, hdr)
    relocs = struct.unpack_from(f">{reloc_count}I", data, hdr + 20)

    sec = Section(name, vrom_start, vram, text_size, relocatable=True)
    sec.ovl_end = vram + (vrom_end - vrom_start) + bss_size
    sec.raw_relocs = relocs
    sec.hdr = hdr
    return sec


def overlay_funcs(rom, sec, category, vanilla):
    common.GlobalConfig.VERBOSE = False
    common.GlobalConfig.PRINT_NEW_FILE_BOUNDARIES = False
    common.GlobalConfig.QUIET = True

    ctx = common.Context()
    ctx.globalSegment.changeRanges(0x0, 0x01000000, 0x80000000, 0x80800000)
    vrom_end = sec.rom + sec.hdr + 20 + len(sec.raw_relocs) * 4
    ctx.addOverlaySegment(category, sec.rom, vrom_end, sec.vram, sec.ovl_end)

    reloc = mips.sections.SectionRelocZ64(ctx, sec.rom + sec.hdr, vrom_end, sec.vram + sec.hdr, "reloc", rom.data, sec.rom, category)
    reloc.differentSegment = False
    split = mips.FileSplits(ctx, sec.rom, vrom_end, sec.vram, sec.name, rom.data, sec.rom, category, relocSection=reloc)
    split.analyze()

    for text in split.sectionsDict[common.FileSectionType.Text].values():
        for sym in text.symbolList:
            if sym.vram < sec.vram + sec.size:
                size = min(sym.sizew * 4, sec.vram + sec.size - sym.vram)
                name = f"{sec.name}_{sym.vram:08X}"
                # keep the decomp name when the function is still where vanilla had it
                if sym.vram in vanilla and (vanilla[sym.vram][1] + 3) // 4 * 4 <= size:
                    name = vanilla[sym.vram][0]
                sec.funcs[sym.vram] = (name, size)


def overlay_relocs(rom, sec):
    hi = {}
    skipped = []
    for entry in sec.raw_relocs:
        section_id = entry >> 30
        kind = (entry >> 24) & 0x3F
        if section_id != 1:
            continue
        vram = sec.vram + (entry & 0xFFFFFF)
        word = sec.word(rom, vram)

        if kind == R_MIPS_26:
            target = (vram & 0xF0000000) | ((word & 0x3FFFFFF) << 2)
        elif kind == R_MIPS_HI16:
            hi[(word >> 16) & 0x1F] = (vram, (word & 0xFFFF) << 16)
            continue
        elif kind == R_MIPS_LO16:
            base = (word >> 21) & 0x1F
            if base not in hi:
                skipped.append((vram, kind))
                continue
            hi_vram, hi_val = hi[base]
            lo = word & 0xFFFF
            target = (hi_val + (lo - 0x10000 if lo & 0x8000 else lo)) & 0xFFFFFFFF
            if sec.vram <= target < sec.ovl_end:
                sec.relocs.append((hi_vram, R_MIPS_HI16, target))
            else:
                skipped.append((hi_vram, R_MIPS_HI16))
        elif kind == R_MIPS_32:
            target = word
        else:
            skipped.append((vram, kind))
            continue

        if sec.vram <= target < sec.ovl_end:
            sec.relocs.append((vram, kind, target))
        else:
            skipped.append((vram, kind))

    # a hi16 can be shared by several lo16s, keep one entry per address
    seen = {}
    for r in sec.relocs:
        seen.setdefault(r[0], r)
    sec.relocs = sorted(seen.values())

    for vram, kind in skipped:
        log(f"{sec.name}: dropped reloc {RELOC_NAMES.get(kind, kind)} at {vram:08X}")


def split_on_pointers(rom, sec):
    """Anything the overlay takes the address of has to be a function start."""
    text_end = sec.vram + sec.size
    targets = {t for v, kind, t in sec.relocs if kind == R_MIPS_LO16 and t < text_end}

    # jump tables live in rodata next to real function pointers (gcc puts InitVars there too).
    # Code only ever takes the address of a table, InitVars is reached through the actor table.
    tables = {t for v, kind, t in sec.relocs if kind == R_MIPS_LO16 and t >= text_end}
    data_size = rom.u32(sec.rom + sec.hdr + 4)
    words = []
    for entry in sec.raw_relocs:
        section_id, kind = entry >> 30, (entry >> 24) & 0x3F
        if kind != R_MIPS_32 or section_id not in (2, 3):
            continue
        offset = sec.size + (0 if section_id == 2 else data_size) + (entry & 0xFFFFFF)
        words.append((sec.vram + offset, rom.u32(sec.rom + offset)))

    in_table = False
    last = None
    for addr, value in sorted(words):
        if addr in tables:
            in_table = True
        elif last is None or addr != last + 4:
            in_table = False
        last = addr
        if not in_table:
            targets.add(value)

    for t in sorted(targets):
        if not (sec.vram <= t < text_end) or t in sec.funcs or t & 3:
            continue
        owner = max((a for a in sec.funcs if a < t), default=None)
        if owner is None:
            continue
        name, size = sec.funcs[owner]
        if t >= owner + size:
            continue
        sec.funcs[owner] = (name, t - owner)
        sec.funcs[t] = (f"{sec.name}_{t:08X}", owner + size - t)


def ends_cleanly(rom, sec, addr, size):
    if size < 8:
        return False
    ins = rabbitizer.Instruction(sec.word(rom, addr + size - 8), addr + size - 8)
    if ins.isJrRa() or ins.isJrNotRa() or ins.getOpcodeName() == "j":
        return True
    if ins.isUnconditionalBranch():
        return addr <= ins.getBranchVramGeneric() < addr + size
    return False


def extend_fallthroughs(rom, sec):
    """Functions that don't end in a return or jump run on into the next one, so include it."""
    addrs = sorted(sec.funcs)
    for i, addr in enumerate(addrs):
        name, size = sec.funcs[addr]
        j = i + 1
        while not ends_cleanly(rom, sec, addr, size) and j < len(addrs) and addrs[j] == addr + size:
            size += sec.funcs[addrs[j]][1]
            j += 1
        sec.funcs[addr] = (name, size)


def load_overlays(rom, decomp):
    sections = []
    seen = set()
    actor_names = read_table_names(ACTOR_TABLE_H, "DEFINE_ACTOR")
    effect_names = read_table_names(EFFECT_TABLE_H, "DEFINE_EFFECT_SS")

    def add(name, vanilla_name, vs, ve, vram, category):
        if vs == 0 or ve <= vs or vram < 0x80800000 or vs in seen:
            return
        seen.add(vs)
        sec = parse_overlay(rom, name, vs, ve, vram)
        if sec.size == 0:
            return
        overlay_funcs(rom, sec, category, decomp.get(vanilla_name, {}))
        overlay_relocs(rom, sec)
        split_on_pointers(rom, sec)
        extend_fallthroughs(rom, sec)
        sections.append(sec)

    for i, e in enumerate(rom.table(ACTOR_TABLE, ">IIII")):
        add(f"ovl_actor_{i:03X}", actor_names.get(i), e[0], e[1], e[2], "actor")
    for i, e in enumerate(rom.table(EFFECT_TABLE, ">IIII")):
        add(f"ovl_effect_{i:02X}", effect_names.get(i), e[0], e[1], e[2], "effect")
    for i, e in enumerate(rom.table(GAMESTATE_TABLE, ">IIIII")):
        name = f"ovl_{GAMESTATE_NAMES[i]}"
        add(name, name, e[1], e[2], e[3], "gamestate")
    for i, e in enumerate(rom.table(KALEIDO_TABLE, ">IIIII")):
        name = f"ovl_{KALEIDO_NAMES[i]}"
        add(name, name, e[1], e[2], e[3], "kaleido")

    # copied overlays end up with the same decomp names
    used = {}
    for sec in sections:
        for addr, (name, size) in list(sec.funcs.items()):
            if name in used:
                sec.funcs[addr] = (f"{sec.name}_{addr:08X}", size)
            used[sec.funcs[addr][0]] = sec.name

    log(f"overlays: {len(sections)} sections, {sum(len(s.funcs) for s in sections)} functions")
    return sections


def code1_section(rom, others):
    vrom, vram, size = struct.unpack_from(">III", rom.data, CODE1_RECORD)
    sec = Section("code1", vrom, vram, size)
    read = lambda a: sec.word(rom, a)

    # entry points are whatever the rest of the game jumps to
    entries = set()
    for other in others:
        for addr in range(other.vram, other.vram + other.size, 4):
            word = other.word(rom, addr)
            if (word >> 26) in (2, 3):
                target = (addr & 0xF0000000) | ((word & 0x3FFFFFF) << 2)
                if sec.contains(target):
                    entries.add(target)

    queue = sorted(entries)
    while queue:
        start = queue.pop(0)
        if start in sec.funcs:
            continue
        end = sweep(read, start, sec.vram + sec.size)
        sec.funcs[start] = (CODE1_NAMES.get(start, f"code1_{start:08X}"), end - start)
        for addr in range(start, end, 4):
            word = read(addr)
            if (word >> 26) == 3:
                target = (addr & 0xF0000000) | ((word & 0x3FFFFFF) << 2)
                if sec.contains(target) and target not in sec.funcs:
                    queue.append(target)

    log(f"code1: {len(sec.funcs)} functions from {len(entries)} entry points")
    return sec


def check_overlaps(sec):
    last_end = 0
    for addr in sorted(sec.funcs):
        name, size = sec.funcs[addr]
        if addr < last_end:
            log(f"{sec.name}: {name} overlaps the previous function")
        last_end = max(last_end, addr + size)


def write_syms(path, sections):
    out = []
    for sec in sections:
        out.append("[[section]]")
        out.append(f'name = "{sec.name}"')
        out.append(f"rom = 0x{sec.rom:08X}")
        out.append(f"vram = 0x{sec.vram:08X}")
        out.append(f"size = 0x{sec.size:X}")
        out.append("")
        out.append("functions = [")
        for addr in sorted(sec.funcs):
            name, size = sec.funcs[addr]
            out.append(f'    {{ name = "{name}", vram = 0x{addr:08X}, size = 0x{size:X} }},')
        out.append("]")
        if sec.relocatable:
            out.append("")
            out.append("relocs = [")
            for vram, kind, target in sec.relocs:
                out.append(f'    {{ type = "{RELOC_NAMES[kind]}", vram = 0x{vram:08X}, target_vram = 0x{target:08X} }},')
            out.append("]")
        out.append("")
    Path(path).write_text("\n".join(out))


def write_datasyms(path, data_path):
    # boot and code never move, so their data can all go in one absolute section
    syms = {}
    for line in data_path.read_text().splitlines():
        _, vram, _, name = line.split()
        syms.setdefault(name, int(vram, 16))

    out = ["[[section]]", 'name = "static_data"', "vram = 0x80000000", "size = 0x800000", "", "symbols = ["]
    for name, vram in sorted(syms.items(), key=lambda s: s[1]):
        out.append(f'    {{ name = "{name}", vram = 0x{vram:08X} }},')
    out.append("]")
    out.append("")
    Path(path).write_text("\n".join(out))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("rom", help="the decompressed rom")
    parser.add_argument("-o", "--output", required=True)
    parser.add_argument("--data-output")
    args = parser.parse_args()

    rom = Rom(Path(args.rom).read_bytes())
    decomp = read_decomp_funcs(FUNCS)

    entry = Section(ENTRY["name"], ENTRY["rom"], ENTRY["vram"], ENTRY["size"])
    entry.funcs[ENTRY["vram"]] = ("entrypoint", ENTRY["size"])

    boot = static_section(rom, BOOT, decomp["boot"])
    code = static_section(rom, CODE, decomp["code"])
    overlays = load_overlays(rom, decomp)
    code1 = code1_section(rom, [boot, code] + overlays)

    sections = [entry, boot, code, code1] + overlays
    # boot and code overlap on purpose where the hack blanked functions out
    for sec in [code1] + overlays:
        check_overlaps(sec)
    write_syms(args.output, sections)
    if args.data_output:
        write_datasyms(args.data_output, DATA)


if __name__ == "__main__":
    main()
