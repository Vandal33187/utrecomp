# Finds the textures in Ultimate Trial's ROM and the hashes RT64 knows them by, for upscale_textures.py.
#
# Every file is read as if it were one long display list, with the lists it calls. What isn't one doesn't get as far as a
# triangle with a loaded texture, and the odd texture nobody ever sees does no harm.
import struct
from functools import lru_cache

import numpy as np
import xxhash

import seam_hunter as sh

DMADATA = 0x111F0
rom = b""


class Texture:
    def __init__(self, name, image, form, modes, size):
        self.name, self.image, self.form, self.modes, self.size = name, image, form, modes, size
        self.where = None


def u32(at):
    return struct.unpack_from(">I", rom, at)[0]


def files():
    found, at = [], DMADATA
    while u32(at + 4) or len(found) < 3:
        found.append((u32(at), u32(at + 4)))
        at += 16
    return found


def objects(all_files):
    """The object table: pairs of file addresses, in the code file"""
    known, best = set(all_files), []
    words = np.frombuffer(rom, ">u4")
    code = max((f for f in all_files if 0xA00000 < f[0] < 0xC00000), key=lambda f: f[1] - f[0])
    at, end = code[0] // 4, code[1] // 4
    while at + 1 < end:
        run, here = [], at
        while here + 1 < end and ((pair := (int(words[here]), int(words[here + 1]))) in known or pair[0] == pair[1]) and pair[0] < len(rom):
            run.append(pair)
            here += 2
        real = [p for p in run if p[0] != p[1]]
        if len(real) > len([p for p in best if p[0] != p[1]]):
            best = run
        at += 1 if len(real) < 8 else 2 * len(run)
    while best and best[0][0] == best[0][1] == 0 and len(best) > 1 and best[1][0] == 0:
        best = best[1:]
    return best


def name_of(memory, tile, size, table):
    """What rt64_tmem_hasher.h makes of it"""
    w0, w1 = tile
    form, depth, (width, height) = w0 >> 21 & 7, w0 >> 19 & 3, size
    line, start, wide = (w0 >> 9 & 0x1FF) * 8, (w0 & 0x1FF) * 8, depth == 3 and form == 0
    space = 2048 if wide or table else 4096
    row = max((width << (2 if wide else depth)) >> 1, 1)
    out, start = [], start % space

    def part(at, other, count, odd):
        if at + count > space:
            first = space - at
            out.append(memory[at + other:at + other + first])
            count, at = min(count - first, at), 0
        if odd:
            whole = count // 8 * 8
            out.append(memory[at + other:at + other + whole])
            at, count = at + whole, count - whole
            if count > 4:
                out.append(memory[at + other:at + other + count - 4] + memory[at + other + 4:at + other + 8])
            elif count:
                out.append(memory[at + other + 4:at + other + 4 + count])
        else:
            out.append(memory[at + other:at + other + count])

    for other in (0, 2048) if wide else (0,):
        if line > row:
            for y in range(height):
                part((start + y * line) % space, other, row, y & 1)
        else:
            part(start, other, line * (height - 1) + row, False)
    hashed = b"".join(out)
    if table:
        used = np.unique(np.frombuffer(hashed, np.uint8))
        base = 0x800
        if depth == 0:
            used, base = sorted({int(i) >> 4 for i in used} | {int(i) & 15 for i in used}), 0x800 + ((w1 >> 20 & 15) << 7)
        hashed += b"".join(memory[base + int(i) * 8:base + int(i) * 8 + 8] for i in used)
    return xxhash.xxh3_64(hashed + struct.pack("<HHIHBB", width, height, table, line // 8, depth, form)).intdigest()


def five(v, *shifts):
    return [(v >> s & 31) * 255 / 31 for s in shifts]


def colors_of(memory, tile, size, table):
    w0, w1 = tile
    form, depth, (width, height) = w0 >> 21 & 7, w0 >> 19 & 3, size
    line, start = (w0 >> 9 & 0x1FF) * 8, (w0 & 0x1FF) * 8
    data = np.frombuffer(memory, np.uint8)
    x, y = np.arange(width)[None, :], np.arange(height)[:, None]
    swap = (y & 1) * 4
    if depth == 3 and form == 0:
        at = ((start + y * line + x * 2) ^ swap) & 0x7FE
        return np.stack([data[at], data[at + 1], data[at + 0x800], data[at + 0x801]], -1).astype(float)
    if depth == 3:
        return None
    space = 0x7FF if table else 0xFFF
    if depth == 2:
        at = ((start + y * line + x * 2) ^ swap) & space & ~1
        value = data[at].astype(np.int32) << 8 | data[at + 1]
        if table:
            return None
        if form == 0:
            return np.stack([*five(value, 11, 6, 1), (value & 1) * 255.0], -1)
        return np.stack([(value >> 8) * 1.0] * 3 + [(value & 255) * 1.0], -1) if form == 3 else None
    at = ((start + y * line + (x >> 1 if depth == 0 else x)) ^ swap) & space
    value = data[at].astype(np.int32)
    if depth == 0:
        value = np.where(x & 1, value & 15, value >> 4)
    if table:
        at = 0x800 + (((w1 >> 20 & 15) << 7) if depth == 0 else 0) + value * 8
        value = data[at].astype(np.int32) << 8 | data[at + 1]
        if table == 0x8000:
            return np.stack([*five(value, 11, 6, 1), (value & 1) * 255.0], -1)
        return np.stack([(value >> 8) * 1.0] * 3 + [(value & 255) * 1.0], -1)
    if form == 3:
        if depth == 1:
            return np.stack([(value >> 4) * 17.0] * 3 + [(value & 15) * 17.0], -1)
        return np.stack([(value >> 1) * 255 / 7] * 3 + [(value & 1) * 255.0], -1)
    if form in (2, 4):  # without a table colors are what the numbers are
        return np.stack([value * (17.0 if depth == 0 else 1.0)] * 4, -1)
    return None


@lru_cache(None)
def loaded(kind, image, tile, w0, w1):
    """What a load puts into texture memory. 32 bit colors are split into both halves."""
    if tile[0] >> 19 & 3 != 3 or tile[0] >> 21 & 7 != 0:
        return sh.load(kind, image, tile, w0, w1)
    start, line = (tile[0] & 0x1FF) * 8, (tile[0] >> 9 & 0x1FF) * 8
    if kind == 0xF3:
        count = (w1 >> 12 & 0xFFF) + 1
        data = np.frombuffer(rom[image[1]:image[1] + count * 4], np.uint8)
        data = data[:len(data) // 16 * 16].reshape(-1, 4, 4)
        odd = np.arange(len(data)) * (w1 & 0xFFF) // 2048 % 2 == 1
        rows = [(start, data, odd)]
    else:
        left, top, right, bottom = ((w >> s & 0xFFF) >> 2 for w, s in ((w0, 12), (w0, 0), (w1, 12), (w1, 0)))
        width, rows = (image[0] & 0xFFF) + 1, []
        for y in range(top, bottom + 1):
            at = image[1] + (y * width + left) * 4
            data = np.frombuffer(rom[at:at + (right - left + 1) * 4], np.uint8)
            data = np.resize(np.pad(data, (0, -len(data) % 16)), (-(-len(data) // 16), 4, 4))
            rows.append((start + (y - top) * line, data, np.full(len(data), (y - top) % 2 == 1)))
    out = []
    for at, data, odd in rows:
        data = data.copy()
        data[odd] = data[odd][:, [2, 3, 0, 1]]
        out += [(at, data[:, :, :2].tobytes()), (at + 0x800, data[:, :, 2:].tobytes())]
    return tuple(out)


@lru_cache(None)
def texture(loads, tile, size, table):
    memory = bytearray(4096)
    for command in loads:
        for at, data in sh.palette(*command[1:]) if command[0] == 0xF0 else loaded(*command):
            if at < 4096:
                memory[at:at + len(data)] = data[:4096 - at]
    memory = bytes(memory[:4096])
    depth, line, row = tile[0] >> 19 & 3, (tile[0] >> 9 & 0x1FF) * 8, size[0] << (tile[0] >> 19 & 3) >> 1
    half = 2048 if table or depth == 3 else 4096
    if depth == 3:
        row //= 2
    if line == 0 or (tile[0] & 0x1FF) * 8 + line * (size[1] - 1) + row > half or line < row:
        return None
    image = colors_of(memory, tile, size, table)
    if image is None:
        return None
    return Texture(name_of(memory, tile, size, table), image, tile[0] >> 21 & 7, (tile[1] >> 8 & 3, tile[1] >> 18 & 3), size)


def size_of(tile, size):
    out = []
    for low, high, mode, mask in ((0, 2, tile[1] >> 8 & 3, tile[1] >> 4 & 15), (1, 3, tile[1] >> 18 & 3, tile[1] >> 14 & 15)):
        if size is None and (mask == 0 or mode & 2):
            return None
        edge = max((size[high] - size[low] + 4) // 4, 1) if mask == 0 or mode & 2 else 0xFFFF
        out.append(min(edge, 1 << mask if mask else 0xFFFF))
    return tuple(out) if max(out) <= 1024 else None


def scan(start, end, segments, found, missing):
    """All textures the lists in a file use. segments: where each of the 16 is in the ROM: (start, end)"""
    image, tiles, sizes, loads, table, first, steps = None, {}, {}, {}, 0, 0, 0
    seen = set()

    def real(pointer):
        place = segments.get(pointer >> 24)
        at = place[0] + (pointer & 0xFFFFFF) if place else None
        return at if place and at < place[1] else None

    def use():
        for number in (first, first + 1 & 7):
            if number not in tiles or not loads:
                continue
            tile, size = tiles[number], sizes.get(number)
            lookup = table if table else 0x8000 if tile[0] >> 21 & 7 == 2 else 0
            size = size_of(tile, size)
            key = tuple(loads.values()), tile, size, lookup
            if size is None or key in seen:
                continue
            seen.add(key)
            unknown = [c for c in loads.values() if c[1] is None or (c[0] != 0xF0 and c[1][1] is None)]
            if unknown:
                missing.append((start, end, key))
                continue
            result = texture(*key)
            if result is not None and result.name not in found:
                result.where = start
                found[result.name] = result

    def run(at, stop, depth):
        nonlocal image, table, first, steps
        while at + 8 <= stop:
            steps += 1
            w0, w1 = u32(at), u32(at + 4)
            command, number = w0 >> 24, w1 >> 24 & 7
            if command == 0xDF and depth:
                return
            if command == 0xDE and depth < 8 and w0 & 0xFFFF == 0 and w1 & 7 == 0:
                there = real(w1)
                if there is not None:
                    run(there, next(e for s, e in segments.values() if s <= there < e), depth + 1)
                if depth and w0 >> 16 & 255:
                    return
            elif command == 0xFD and w0 & 0x7F000 == 0:
                image = w0, real(w1), w1
            elif command == 0xF5:
                tiles[number] = w0, w1
            elif command == 0xF2:
                sizes[number] = w0 >> 12 & 0xFFF, w0 & 0xFFF, w1 >> 12 & 0xFFF, w1 & 0xFFF
            elif command in (0xF3, 0xF4) and image and number in tiles:
                place = tiles[number][0] & 0x1FF
                loads.pop(place, None)
                loads[place] = command, image, tiles[number], w0, w1
                while len(loads) > 4:
                    loads.pop(next(iter(loads)))
            elif command == 0xF0 and image and number in tiles:
                entry = (tiles[number][0] & 0x1FF) - 256
                loads.pop(("palette", entry), None)
                loads["palette", entry] = command, image[1], entry, (w1 >> 14 & 0x3FF) + 1
            elif command == 0xE3 and w0 & 0xFFFF == 0x1001:
                table = w1 & 0xC000
            elif command == 0xD7:
                first = w0 >> 8 & 7
            elif command in (5, 6) and w0 & 0x010101 == 0 and w1 & 0xFF010101 == 0:
                use()
            at += 8

    run(start, end, 0)


def by_actors(all_files, table, missing, found):
    """Eyes, mouths and other pictures an actor puts into a segment: every picture its code points to is tried"""
    pointers = {}
    for start, end in all_files:
        if end - start > 0x40000 or end > len(rom) or end <= start:
            continue
        words = np.frombuffer(rom[start:end & ~3], ">u4")
        of_object = {int(w) & 0xFFFFFF for w in words[(words >> 24) == 6]}
        if not of_object:
            continue
        code = (words >> 23) == 0x101  # 0x808 to 0x80F, where actors are
        for i in np.flatnonzero(code[4:-3] & code[5:-2] & code[6:-1]):
            number = int(words[i + 2]) >> 16  # an actor's description: number and kind, flags, object, size, functions
            if words[i + 2] & 0xFFFF == 0 and 0 < number < len(table) and 0x13C <= words[i + 3] < 0x4000 and words[i] >> 16 < 0x400:
                pointers.setdefault(table[number], set()).update(of_object)
    for start, end, (loads, tile, size, lookup) in missing:
        changed = [i for i, c in enumerate(loads) if c[0] != 0xF0 and c[1][1] is None and 8 <= c[1][2] >> 24 < 16]
        others = [c for i, c in enumerate(loads) if i not in changed and (c[1] is None or c[0] != 0xF0 and c[1][1] is None)]
        if len(changed) != 1 or others:
            continue
        for pointer in pointers.get((start, end), ()):
            if start + pointer >= end or pointer % 8:
                continue
            command = loads[changed[0]]
            new = command[0], (command[1][0], start + pointer), *command[2:]
            result = texture(loads[:changed[0]] + (new,) + loads[changed[0] + 1:], tile, size, lookup)
            if result is not None and result.name not in found:
                result.where = start
                found[result.name] = result


# Pictures the code draws itself: what's in a file is all of one kind
def pictures(start, end, form, depth, width, height, found, count=None, offset=0):
    bits = 4 << depth
    size, at = width * height * bits // 8, start + offset
    line = (width * (2 if depth == 3 else bits / 8) + 7) // 8
    line = int(line)
    while at + size <= end and count != 0:
        kind = form << 21 | (2 if depth == 0 else depth) << 19  # 4 bit is loaded as 16
        loader = (0xF5000000 | kind, 0x07000000)
        unit = 16 if depth in (0, 2) else 8 << depth - 1 if depth != 3 else 32
        texels = size * 8 // unit - 1
        words = max(line, 1)
        load = 0xF3, (0, at), loader, 0xF3000000, 0x07000000 | texels << 12 | (2048 + words - 1) // words
        tile = 0xF5000000 | form << 21 | depth << 19 | line << 9, 0x00080200
        result = texture((load,), tile, (width, height), 0) if size <= 4096 else None
        if result is not None and result.name not in found and np.ptp(result.image) > 0:
            result.where = start
            found[result.name] = result
        at += size
        count = count - 1 if count else None
