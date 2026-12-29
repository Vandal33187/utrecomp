#!/usr/bin/env python3
# Makes "Seam Hunter", a mod for Ultimate Trial that gets rid of the lines in pictures and other things made of tiles.
#
# What's bigger than the N64's texture memory is made of several textures, and it can't blend one into the next. The mod
# is a texture pack of those, four times the size, each going over into what's next to it: build/gen/seam_hunter.rtz. It's
# made from the ROM's own pictures, so like the ROM it isn't to be shared.
#
# Textures shown once but set to repeat also have a bit of one edge on the opposite one. --table prints where they are for
# src/ut/single_tiles.inc, the game stops those from repeating while the mod is on.
#
# Needs numpy, pillow and xxhash.
import argparse
import io
import json
import struct
import zipfile
from collections import defaultdict
from functools import lru_cache
from pathlib import Path

import numpy as np
import xxhash
from PIL import Image

SCENE_TABLE, SCENE_COUNT = 0xCB2200, 0x65
SCALE = 4
WIDE = 4  # texels over which an even step in color is spread
CLAMP_S, CLAMP_T = 0x200, 0x80000
MOD = {
    "game_id": "ultimate_trial", "id": "seam_hunter", "version": "1.0.0", "display_name": "Seam Hunter",
    "short_description": "Removes the lines in paintings, shelves and other things made of tiles.",
    "description": "The N64 has to cut big pictures into tiles, and lines show where they meet. This joins them.\n\n"
                   "Made from the game's own textures by tools/seam_hunter.py.",
    "authors": ["Vandal33187"], "minimum_recomp_version": "0.1.0", "enabled_by_default": True, "dependencies": [],
}

rom = b""


def u32(at):
    return struct.unpack_from(">I", rom, at)[0]


def s16(at):
    return struct.unpack_from(">h", rom, at)[0]


def rooms(scene):
    at, end = u32(SCENE_TABLE + scene * 0x14), u32(SCENE_TABLE + scene * 0x14 + 4)
    start = at
    if not 0 < start < end <= len(rom):
        return start, []
    while at < end and rom[at] != 0x14:
        if rom[at] == 0x04:
            entries = start + (u32(at + 4) & 0xFFFFFF)
            return start, [u32(entries + 8 * i) for i in range(rom[at + 1])]
        at += 8
    return start, []


# ---- textures ----

@lru_cache(None)
def load(kind, image, tile, w0, w1):
    """What a load command puts into texture memory: (address, bytes)"""
    bits = 4 << (image[0] >> 19 & 3)
    if image[1] is None:
        return ()
    if kind == 0xF3:  # block, every other row has its halves swapped
        size = min(((w1 >> 12 & 0xFFF) + 1) * bits // 8 + 7 & ~7, 4096)
        data = np.frombuffer(rom[image[1]:image[1] + size], np.uint8)
        data = data[:len(data) & ~7].reshape(-1, 8).copy()
        odd = np.arange(len(data)) * (w1 & 0xFFF) // 2048 % 2 == 1
        data[odd] = data[odd][:, [4, 5, 6, 7, 0, 1, 2, 3]]
        return ((tile[0] & 0x1FF) * 8, data.tobytes()),
    left, top, right, bottom = ((w >> s & 0xFFF) >> 2 for w, s in ((w0, 12), (w0, 0), (w1, 12), (w1, 0)))
    width, row, out = (image[0] & 0xFFF) + 1, (tile[0] >> 9 & 0x1FF) * 8, []
    for y in range(top, bottom + 1):
        at = image[1] + (y * width + left) * bits // 8
        data = rom[at:at + (right - left + 1) * bits // 8]
        data += bytes(-len(data) % 8)
        if (y - top) % 2:
            data = b"".join(data[i + 4:i + 8] + data[i:i + 4] for i in range(0, len(data), 8))
        out.append(((tile[0] & 0x1FF) * 8 + (y - top) * row, data))
    return tuple(out)


@lru_cache(None)
def palette(image, first, count):
    if image is None:
        return ()
    return (0x800 + first * 8, b"".join(rom[image + 2 * i:image + 2 * i + 2] * 4 for i in range(count))),


@lru_cache(None)
def decode(loads, tile, size, table):
    """A texture as RGBA and the hash the renderer knows it by (RT64's TMEMHasher, version 5)"""
    memory = bytearray(4096)
    for command in loads:
        for at, data in palette(*command[1:]) if command[0] == 0xF0 else load(*command):
            if at < 4096:
                memory[at:at + len(data)] = data[:4096 - at]
    memory = bytes(memory[:4096])
    w0, w1 = tile
    form, depth, (width, height) = w0 >> 21 & 7, w0 >> 19 & 3, size
    bits, line, start = 4 << depth, (w0 >> 9 & 0x1FF) * 8, (w0 & 0x1FF) * 8
    row = max(width * bits // 8, 1)
    half = 0x800 if table else 4096
    if depth == 3 or line < row or row % 8 or start + line * (height - 1) + row > half:
        return None
    rows = []
    for y in range(height):
        data = memory[start + y * line:start + y * line + row]
        rows.append(b"".join(data[i + 4:i + 8] + data[i:i + 4] for i in range(0, row, 8)) if y % 2 else data)
    hashed = b"".join(memory[start + y * line:start + y * line + row] for y in range(height)) if line > row else \
        memory[start:start + line * (height - 1) + row]
    raw = np.frombuffer(b"".join(rows), np.uint8)
    index = raw if bits != 4 else np.stack([raw >> 4, raw & 15], -1).reshape(-1)

    def rgba16(v):
        v = v.astype(np.int32)
        return np.stack([(v >> 11 & 31) * 255 / 31, (v >> 6 & 31) * 255 / 31, (v >> 1 & 31) * 255 / 31, (v & 1) * 255], -1)

    if table:
        if bits == 16:
            return None
        base = 0x800 + ((w1 >> 20 & 15) << 7 if bits == 4 else 0)
        used = sorted({int(i) for i in np.unique(index)})
        hashed += b"".join(memory[base + i * 8:base + i * 8 + 8] for i in used)
        colors = np.frombuffer(memory, ">u2")[base // 2:][::4]
        if table != 0x8000:
            return None
        image = rgba16(colors[index])
    elif (form, depth) == (0, 2):
        image = rgba16(raw.view(">u2"))
    elif (form, depth) == (3, 2):
        image = np.stack([raw[::2] * 1.0] * 3 + [raw[1::2] * 1.0], -1)
    elif (form, depth) == (3, 1):
        image = np.stack([(raw >> 4) * 17.0] * 3 + [(raw & 15) * 17.0], -1)
    elif (form, depth) == (3, 0):
        image = np.stack([(index >> 1) * 255 / 7] * 3 + [(index & 1) * 255.0], -1)
    elif form == 4 and depth < 2:
        image = np.stack([index * (17.0 if depth == 0 else 1.0)] * 4, -1)
    else:
        return None
    name = xxhash.xxh3_64(hashed + struct.pack("<HHIHBB", width, height, table, line // 8, depth, form)).intdigest()
    return name, image.reshape(height, width, 4).astype(np.float64)


# ---- geometry ----

class Surface:
    """What a triangle is drawn with"""
    def __init__(self, at, tile, size, texture):
        self.at, self.tile, self.size = at, tile, size
        self.name, self.image = texture
        self.modes = tile[1] >> 8 & 3, tile[1] >> 18 & 3


# Every triangle of a room: its surface, corners and where they are in the texture, in texels
def triangles(scene, room):
    def real(pointer):
        return {2: scene, 3: room}[pointer >> 24] + (pointer & 0xFFFFFF) if pointer >> 24 in (2, 3) else None

    found, vertices, surfaces, steps = [], {}, {}, 0
    image, tiles, sizes, loads, table, scale = None, {}, {}, {}, None, (1.0, 1.0)

    def surface():
        if 0 not in tiles or 0 not in sizes or not loads:
            return None
        at, w0, w1 = tiles[0]
        key = at, w0, w1, sizes[0], tuple(loads.values()), table
        if key not in surfaces:
            left, top, right, bottom = sizes[0]
            size = []
            for edge, mode, mask in ((right - left, w1 >> 8 & 3, w1 >> 4 & 15), (bottom - top, w1 >> 18 & 3, w1 >> 14 & 15)):
                tile = max((edge + 4) // 4, 1) if mask == 0 or mode & 2 else 0xFFFF
                size.append(min(tile, 1 << mask if mask else 0xFFFF))
            lookup = table if table is not None else 0x8000 if w0 >> 21 & 7 == 2 else 0
            texture = decode(key[4], (w0, w1), tuple(size), lookup) if max(size) <= 1024 else None
            surfaces[key] = Surface(at, (w0, w1), tuple(size), texture) if texture else None
        return surfaces[key]

    def run(pointer, depth):
        nonlocal steps, image, table, scale
        at = real(pointer)
        if at is None or depth > 12:
            return
        while at + 8 <= len(rom) and steps < 200000:
            steps += 1
            w0, w1 = u32(at), u32(at + 4)
            command, number = w0 >> 24, w1 >> 24 & 7
            if command == 0xDF:
                return
            if command == 0xDE:
                run(w1, depth + 1)
                if w0 >> 16 & 255:
                    return
            elif command == 0xFD:
                image = w0, real(w1)
            elif command == 0xF5:
                tiles[number] = at, w0, w1
            elif command == 0xF2:
                sizes[number] = w0 >> 12 & 0xFFF, w0 & 0xFFF, w1 >> 12 & 0xFFF, w1 & 0xFFF
            elif command in (0xF3, 0xF4) and image and number in tiles:
                place = tiles[number][1] & 0x1FF
                loads.pop(place, None)
                loads[place] = command, image, tiles[number][1:], w0, w1
                while len(loads) > 4:  # the oldest
                    loads.pop(next(iter(loads)))
            elif command == 0xF0 and image and number in tiles:
                first = (tiles[number][1] & 0x1FF) - 256
                loads.pop(("palette", first), None)
                loads["palette", first] = command, image[1], first, (w1 >> 14 & 0x3FF) + 1
            elif command == 0xE3 and w0 & 0xFFFF == 0x1001:
                table = w1 & 0xC000
            elif command == 0xD7:
                scale = (w1 >> 16) / 0x10000 if w1 >> 16 != 0xFFFF else 1.0, (w1 & 0xFFFF) / 0x10000 if w1 & 0xFFFF != 0xFFFF else 1.0
            elif command == 0x01 and real(w1) is not None:
                count, last = w0 >> 12 & 255, (w0 & 255) >> 1
                for i in range(count):
                    v = real(w1) + 16 * i
                    vertices[last - count + i] = (s16(v), s16(v + 2), s16(v + 4)), (s16(v + 8) / 32, s16(v + 10) / 32)
            elif command in (0x05, 0x06):
                now = surface()
                if now is None:
                    at += 8
                    continue
                shift = [1 / (1 << s) if s <= 10 else 1 << 16 - s for s in (now.tile[1] & 15, now.tile[1] >> 10 & 15)]
                for word in (w0,) if command == 0x05 else (w0, w1):
                    corners = [vertices.get((word >> s & 255) // 2) for s in (16, 8, 0)]
                    if None not in corners:
                        uv = [[c[1][a] * scale[a] * shift[a] - sizes[0][a] / 4 for a in (0, 1)] for c in corners]
                        found.append((now, np.array([c[0] for c in corners], float), np.array(uv)))
            at += 8

    at, mesh = room, None
    while rom[at] != 0x14 and at < room + 0x200:
        if rom[at] == 0x0A:
            mesh = real(u32(at + 4))
        at += 8
    if mesh is None or rom[mesh] == 1:
        return found
    entry, stride, skip = real(u32(mesh + 4)), *((16, 8) if rom[mesh] == 2 else (8, 0))
    for i in range(rom[mesh + 1]):
        for part in (0, 4):
            pointer = u32(entry + stride * i + skip + part)
            if pointer:
                run(pointer, 0)
    return found


# ---- joining ----

def enlarge(image):
    height, width, _ = image.shape
    padded = np.pad(image, ((1, 1), (1, 1), (0, 0)), "edge")

    def axis(count):
        at = (np.arange(count * SCALE) + 0.5) / SCALE + 0.5
        return np.floor(at).astype(int), at - np.floor(at)

    (y, fy), (x, fx) = axis(height), axis(width)
    fy, fx = fy[:, None, None], fx[None, :, None]
    top = padded[y][:, x] * (1 - fx) + padded[y][:, x + 1] * fx
    bottom = padded[y + 1][:, x] * (1 - fx) + padded[y + 1][:, x + 1] * fx
    return top * (1 - fy) + bottom * fy


# One line of pixels along a side: left, right, top, bottom
def line(image, side, depth=0):
    return (image[:, depth], image[:, -1 - depth], image[depth], image[-1 - depth])[side]


# Texels to where they are in the texture itself, however it repeats
def fold(at, size, mode):
    if mode & 2:
        limit = 2 * size if mode & 1 else size
        at = np.clip(at, -0.5, limit - 0.5001)
    at = at + 0.5
    period = np.floor(at / size)
    at = at - period * size
    return np.where((period % 2 == 1) & bool(mode & 1), size - at, at) - 0.5


# The colors of an enlarged texture at some places
def sample(image, surface, uv):
    out = []
    for axis, size in enumerate(surface.size):
        at = np.clip((fold(uv[:, axis], size, surface.modes[axis]) + 0.5) * SCALE - 0.5, 0, size * SCALE - 1)
        low = np.minimum(np.floor(at).astype(int), size * SCALE - 1)
        out.append((low, np.minimum(low + 1, size * SCALE - 1), (at - low)[:, None]))
    (x0, x1, fx), (y0, y1, fy) = out
    return (image[y0, x0] * (1 - fx) + image[y0, x1] * fx) * (1 - fy) + (image[y1, x0] * (1 - fx) + image[y1, x1] * fx) * fy


# Which side of its texture an edge is on: (side, how many pixels before the end it is), or None
def side_of(surface, uv, a, b):
    for axis in (0, 1):
        if abs(uv[a][axis] - uv[b][axis]) > 0.26 or abs(uv[a][1 - axis] - uv[b][1 - axis]) < 1:
            continue
        size, mode = surface.size[axis], surface.modes[axis]
        at, inside = (uv[a][axis] + uv[b][axis]) / 2, uv[:, axis].mean()
        if mode & 2:
            at = min(max(at, -0.5), (2 * size if mode & 1 else size) - 0.5)
        place = (at + 0.5) / size
        nearest = round(place)
        off = (place - nearest) * size * (1 if inside > at else -1)  # how far inside the texture
        if not -0.6 <= off <= 2:
            continue
        last = inside < at
        if mode & 1 and (nearest - last) % 2:
            last = not last
        return 2 * axis + int(last), max(off, 0) * SCALE
    return None


class Meeting:
    """A side of a texture next to something else: for some rows, where the neighbor's color is found"""
    def __init__(self, rows, other, uv, partner, depth):
        self.rows, self.other, self.uv, self.partner, self.depth = rows, other, uv, partner, depth


def meetings(found):
    """All of them in a room, by (texture, side)"""
    result = defaultdict(list)
    if not found:
        return result
    corners = np.array([f[1] for f in found])
    normals = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
    normals /= np.maximum(np.linalg.norm(normals, axis=1), 1e-9)[:, None]
    middles = corners.mean(1)
    starts, ends = corners.reshape(-1, 3), corners[:, [1, 2, 0]].reshape(-1, 3)
    along = ends - starts
    lengths = np.maximum(np.linalg.norm(along, axis=1), 1e-9)
    low, high = np.minimum(starts, ends) - 1.01, np.maximum(starts, ends) + 1.01
    for t, (surface, points, uv) in enumerate(found):
        for i in range(3):
            j = (i + 1) % 3
            side = side_of(surface, uv, i, j)
            if side is None:
                continue
            a, b = points[i], points[j]
            ahead = (b - a) / max(np.linalg.norm(b - a), 1e-9)
            out = np.cross(ahead, normals[t])
            out *= -1 if out @ (middles[t] - a) > 0 else 1
            near = np.flatnonzero((low <= np.maximum(a, b)).all(1) & (high >= np.minimum(a, b)).all(1))
            near = near[(near // 3 != t) & (normals[near // 3] @ normals[t] > 0.8)]
            near = near[(np.abs(along[near] @ ahead) / lengths[near] > 0.995) & ((middles[near // 3] - a) @ out > 0.1)]
            if not len(near):
                continue
            axis = 1 if side[0] < 2 else 0
            count = max(int(abs(uv[j][axis] - uv[i][axis]) * SCALE), 2)
            share = (np.arange(count) + 0.5)[:, None] / count
            places = a + (b - a) * share
            size = surface.size[axis]
            rows = np.floor((fold(uv[i][axis] + (uv[j][axis] - uv[i][axis]) * share[:, 0], size, surface.modes[axis]) + 0.5)
                            * SCALE).astype(int).clip(0, size * SCALE - 1)
            for edge in near:
                other, k = found[edge // 3], edge % 3
                at = ((places - starts[edge]) @ along[edge]) / lengths[edge] ** 2
                on = (at > -0.002) & (at < 1.002)
                on &= np.linalg.norm(starts[edge] + along[edge] * at[:, None] - places, axis=1) < 1.01
                if on.sum() < 2:
                    continue
                there = other[2][k] + (other[2][(k + 1) % 3] - other[2][k]) * np.clip(at[on], 0, 1)[:, None]
                inward = other[2].mean(0) - there
                there += inward * np.minimum(0.13 / np.maximum(np.abs(inward).max(1), 1e-9), 1)[:, None]
                partner = side_of(other[0], other[2], k, (k + 1) % 3)
                result[surface.name, side[0]].append(
                    Meeting(rows[on], other[0], there, (other[0].name, partner[0]) if partner else None, side[1]))
    return result


def rough(image, axis):
    return np.abs(np.diff(image[..., :3], axis=axis)).mean() if image.shape[axis] > 1 else 0


def join(report=None):
    surfaces, touching, repeats = {}, defaultdict(list), set()
    for scene in range(SCENE_COUNT):
        start, found = rooms(scene)
        for room in found:
            here = triangles(start, room)
            for surface, _, uv in here:
                surfaces.setdefault(surface.name, surface)
                for axis in (0, 1):
                    size, mode = surface.size[axis], surface.modes[axis]
                    if mode != 2 and np.floor((uv[:, axis].min() + 1.1) / size) != np.floor((uv[:, axis].max() - 0.6) / size):
                        repeats.add((surface.name, axis))
            for side, all_of_them in meetings(here).items():
                touching[side] += all_of_them

    @lru_cache(None)
    def usual_step(name):
        return (rough(surfaces[name].image, 0) + rough(surfaces[name].image, 1)) / 2

    result = {name: enlarge(s.image) for name, s in surfaces.items()}
    joined, original, reasons = set(), result, defaultdict(int)

    def wanted(images, side, joins):
        """The colors a side should end in, for the rows that meet something, or why that isn't possible"""
        name, number = side
        if (name, number // 2) in repeats:
            return "repeats"
        own_image = images[name]
        rows = own_image.shape[0 if number < 2 else 1]
        depth = int(np.median([m.depth for m in touching[side]]))
        own = line(own_image, number, depth)
        total, count, ends = np.zeros((rows, 4)), np.zeros(rows), []
        for m in touching[side]:
            theirs = sample(images[m.other.name], m.other, m.uv)
            mine = own[m.rows]
            step = np.abs(mine - theirs)[:, :3].mean()
            # the picture has to go on there: the step is no bigger than what's usual inside
            usual = (rough(surfaces[name].image, 1 if number < 2 else 0) + usual_step(m.other.name)) / 2
            if step > 2 * usual + 6:
                ends.append(len(m.rows))
                continue
            share = 0.5 if m.partner and (joins is None or m.partner in joins) else 1.0
            np.add.at(total, m.rows, mine + (theirs - mine) * share)
            np.add.at(count, m.rows, 1)
        if not count.any():
            return "nothing goes on there"
        met = count > 0
        want = own.copy()
        want[met] = total[met] / count[met][:, None]
        off = weight = 0.0
        for m in touching[side]:
            theirs = sample(images[m.other.name], m.other, m.uv)
            share = 0.5 if m.partner and (joins is None or m.partner in joins) else 1.0
            aim = own[m.rows] + (theirs - own[m.rows]) * share
            off += np.abs(aim - want[m.rows])[:, :3].sum() / 3
            weight += len(m.rows)
        if off / weight > 5:
            return "different things next to it"
        return want, own, depth

    joins = {side for side in touching if not isinstance(wanted(original, side, None), str)}
    blur = np.exp(-np.linspace(-2, 2, 6 * SCALE + 1) ** 2 / 2)
    blur /= blur.sum()
    # left and right first, top and bottom go by the outcome so the corners fit as well
    for axis in ((0, 1), (2, 3)):
        before = {name: image.copy() for name, image in result.items()}
        for side in touching:
            if side[1] not in axis:
                continue
            answer = wanted(before, side, joins)
            if isinstance(answer, str):
                reasons[answer] += 1
                continue
            want, own, start = answer
            step = want - own
            if np.abs(step)[:, :3].mean() < 0.4 and np.abs(step).max() < 6:
                reasons["fits already"] += 1
                continue
            # the even part of the step over a few texels, the rest over the last half texel
            padded = np.pad(step, ((3 * SCALE, 3 * SCALE), (0, 0)), "edge")
            even = np.stack([np.convolve(padded[:, i], blur, "valid") for i in range(4)], -1)
            image = result[side[0]]
            deepest = image.shape[1 if side[1] < 2 else 0] // 2
            for count, part, soft in ((SCALE // 2, step - even, False), (WIDE * SCALE, even, True)):
                for depth in range(min(start + count, deepest)):
                    amount = 1 - max(depth - start, 0) / (count - 0.5)
                    pixels = line(image, side[1], depth)
                    pixels += part * (amount * amount * (3 - 2 * amount) if soft else amount)
            joined.add(side)
            reasons["joined"] += 1
    if report is not None:
        report.update(reasons)
    return {name: result[name] for name in sorted({side[0] for side in joined})}, joined


def write_mod(path, images):
    database = {"configuration": {"autoPath": "rt64", "configurationVersion": 3, "hashVersion": 5,
                                  "defaultOperation": "preload", "defaultShift": "half"}, "textures": []}
    with zipfile.ZipFile(path, "w", zipfile.ZIP_STORED) as pack:
        pack.writestr("mod.json", json.dumps(MOD, indent=4))
        for name, image in images.items():
            data = io.BytesIO()
            Image.fromarray(np.clip(image + 0.5, 0, 255).astype(np.uint8)).save(data, "PNG")
            pack.writestr(f"{name:016x}.png", data.getvalue())
            database["textures"].append({"path": f"{name:016x}.png", "hashes": {"rt64": f"{name:016x}", "rice": ""}})
        pack.writestr("rt64.json", json.dumps(database))


# Where a texture is set to repeat although it's never shown more than once, and that would show: scene, room, offset,
# clamp bits. Room -1 is what's kept in the scene's file and used by several rooms.
def single_tiles(joined):
    for scene in range(SCENE_COUNT):
        start, found = rooms(scene)
        uses = {}
        for number, room in enumerate(found):
            for surface, _, uv in triangles(start, room):
                at = surface.at
                key = (-1, at - start) if start <= at < u32(SCENE_TABLE + scene * 0x14 + 4) else (number, at - room)
                uses.setdefault(key, {}).setdefault(surface.name, [surface, []])[1].append(uv)
        for (number, offset), textures in uses.items():
            clamp = CLAMP_S | CLAMP_T
            for surface, uvs in textures.values():
                uv, alpha = np.concatenate(uvs), surface.image[..., 3] / 255
                w1 = surface.tile[1]
                for axis, (bit, mask, a, b) in enumerate(((CLAMP_S, w1 >> 4 & 15, alpha[:, 0], alpha[:, -1]),
                                                          (CLAMP_T, w1 >> 14 & 15, alpha[0], alpha[-1]))):
                    size = surface.size[axis]
                    once = surface.modes[axis] == 0 and mask and uv[:, axis].min() >= -1.1 and uv[:, axis].max() <= size + 0.6
                    shows = alpha.min() < 0.3 and np.abs(a - b).max() > 0.3 and min(a.mean(), b.mean()) < 0.5
                    if not once or not (shows or (surface.name, 2 * axis) in joined or (surface.name, 2 * axis + 1) in joined):
                        clamp &= ~bit
            if clamp:
                yield scene, number, offset, clamp


def main():
    global rom
    root = Path(__file__).resolve().parent.parent
    gen = root / "build" / "gen"
    parser = argparse.ArgumentParser()
    parser.add_argument("rom", nargs="?", default=gen / "ut_decompressed.z64", help="decompressed, from prepare_ut.py")
    parser.add_argument("-o", "--output", default=gen / "seam_hunter.rtz")
    parser.add_argument("--table", action="store_true", help="also write src/ut/single_tiles.inc")
    args = parser.parse_args()
    rom = Path(args.rom).read_bytes()
    report = {}
    images, joined = join(report)
    write_mod(args.output, images)
    print(f"{len(images)} textures in {args.output}, sides: {report}")
    if args.table:
        lines = ["// Made by tools/seam_hunter.py --table: scene, room (-1 for the scene's own file), offset, clamp bits"]
        lines += [f"{{ 0x{s:02X}, {r}, 0x{o:05X}, 0x{c:05X} }}," for s, r, o, c in single_tiles(joined)]
        (root / "src/ut/single_tiles.inc").write_text("\n".join(lines) + "\n")
        print(len(lines) - 1, "textures that shouldn't repeat")


if __name__ == "__main__":
    main()
