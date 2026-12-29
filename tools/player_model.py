#!/usr/bin/env python3
"""Turns a player model or voice made for Ship of Harkinian into a mod for this port (an .rtz with link.bin and voice.bin).

    tools/player_model.py --get miku                       asks, downloads it from its GameBanana page and converts it
    tools/player_model.py --id my_model --name "My model" file.zip [more .zip or .o2r files]

Later files win over earlier ones, so textures in a higher resolution come last. Archives in a .zip are taken in the order of
their names. Most of these models may not be passed on in changed form (CC BY-NC-ND), and what this makes is a changed form:
keep the result for yourself.

Files made for Link's own skeleton with display lists as XML work, as Fast64 exports them. What's held (swords, shields, bows)
stays the game's.
"""
import argparse
import io
import json
import math
import re
import struct
import sys
import urllib.request
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image

import seam_hunter as textures

KNOWN = {
    "miku": dict(page=637761, file="hatsune_miku_model_voice_konatizer_colorable.zip", name="Hatsune Miku", author="konatizer",
                 licence="CC BY-NC-ND 4.0", skip=()),
    "linkle": dict(page=741411, file="alm_all-in-one_hd_de463.zip", name="Linkle", author="Aik3", licence="CC BY-NC-ND 4.0",
                   skip=("Dark",)),
}
LIMBS = 22  # Link's limbs count from 1 here, as in link_model.cpp
WITH_LIST = [1, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20]  # the matrices in segment 0xD, limbs from 0
EYES = ["Open", "Half", "Closedf", "RollLeft", "RollRight", "Shock", "Unk1", "Unk2"]
SHEATH = 20
AGES = [
    # For each age: hands that are open, closed and with a bottle, then in first person with the bow and the hookshot
    ("objects/object_link_boy/gLinkAdult", {16: ["LeftHandNearDL", "LeftHandClosedNearDL", "LeftHandOutNearDL"],
                                            19: ["RightHandNearDL", "RightHandClosedNearDL", "RightHandNearDL"]},
     ["RightHandHoldingBowFirstPersonDL", "RightHandHoldingHookshotFarDL"]),
    ("objects/object_link_child/gLinkChild", {16: ["LeftHandNearDL", "LeftFistNearDL", "LeftHandUpNearDL"],
                                              19: ["RightHandNearDL", "RightHandClosedNearDL", "RightHandNearDL"]},
     ["RightArmStretchedSlingshotDL", None]),
]
# Models for changeable equipment have just a hand for first person. It's put where the game's own is, which is far bigger than
# in third person: scale and place on the limb, and whether the arm is still needed.
BARE_HANDS = [("objects/object_custom_equip/gCustomAdultFPSHandDL", 14.6, (0, 702, 50), True),
              ("objects/object_custom_equip/gCustomChildFPSHandDL", 1, (0, 0, 0), False)]
GAMES_WEAPON, WITH_ARM = 0x80000000, 0x40000000
MODES = {"G_ZBUFFER": 1, "G_SHADE": 4, "G_CULL_FRONT": 0x200, "G_CULL_BACK": 0x400, "G_CULL_BOTH": 0x600, "G_FOG": 0x10000,
         "G_LIGHTING": 0x20000, "G_TEXTURE_GEN": 0x40000, "G_TEXTURE_GEN_LINEAR": 0x80000, "G_SHADING_SMOOTH": 0x200000}
COLORS = {"COMBINED": 0, "TEXEL0": 1, "TEXEL1": 2, "PRIMITIVE": 3, "SHADE": 4, "ENVIRONMENT": 5, "1": 6, "COMBINED_ALPHA": 7,
          "TEXEL0_ALPHA": 8, "TEXEL1_ALPHA": 9, "PRIMITIVE_ALPHA": 10, "SHADE_ALPHA": 11, "ENV_ALPHA": 12, "0": 31}
ALPHAS = {"COMBINED": 0, "TEXEL0": 1, "TEXEL1": 2, "PRIMITIVE": 3, "SHADE": 4, "ENVIRONMENT": 5, "1": 6, "0": 7}
# The game's sounds of Link's voice, each with the samples by name
VOICE = ["Attack \\d", "Strong Attack", "Spur Horse|Hup", "Dangling Gasp", "Climb Edge|Hup", "Hurt \\d", "Dramatic Gasp", "Falling 2",
         "Falling 1", "Pant \\d|Exhausted Panting", "Refreshed", "Knocked Back", "Choking|Dying Gasp", "Choking|Dying Gasp", "Sneeze",
         "Sigh 3|Wiping Off Sweat", "Glug", "Stretching|Yawn and Stretch", "Hup", "Unsettled Moan|Moans From Heat", "Hup",
         "Cast Attack", "Dramatic Gasp", "Cast Attack", "Dangling Grunt|Grunt", "Dangling Grunt|Grunt", "Painful Landing", None,
         "Cast Attack", "Knocked Back", "Hurt \\d", "Hurt \\d"]
VOICE_RATE = 20000


class Files:
    def __init__(self, paths, skip=()):
        self.files, self.names = {}, []
        for path in paths:
            self.add(Path(path).read_bytes(), Path(path).name, skip)

    def add(self, data, name, skip):
        with zipfile.ZipFile(io.BytesIO(data)) as archive:
            inner = sorted(n for n in archive.namelist() if n.lower().endswith((".o2r", ".zip")))
            for n in inner:
                if not any(s in n for s in skip):
                    self.add(archive.read(n), n, skip)
            if inner:
                return
            for info in archive.infolist():
                if info.file_size > 64 << 20:
                    sys.exit(f"{info.filename} in {name} is too big")
                if not info.is_dir():
                    self.files[info.filename.removeprefix("alt/")] = archive.read(info)
            self.names.append(name)

    def get(self, path):
        return self.files.get(path.removeprefix("alt/"))

    def xml(self, path):
        data = self.get(path)
        return ET.fromstring(data) if data is not None and data[:1] == b"<" else None


def picture(data, palette=None):
    """A texture (OTEX) as RGBA"""
    version = struct.unpack_from("<I", data, 8)[0]
    kind, width, height = struct.unpack_from("<3I", data, 64)
    at = 64 + (28 if version == 1 else 16)
    raw = np.frombuffer(data, np.uint8, offset=at)
    n = width * height
    grey = lambda c, a: np.stack([c, c, c, a], -1)
    if kind == 1:
        out = raw[:n * 4]
    elif kind == 2:
        v = raw[:n * 2].view(">u2").astype(int)
        out = np.stack([(v >> 11 & 31) * 255 // 31, (v >> 6 & 31) * 255 // 31, (v >> 1 & 31) * 255 // 31, (v & 1) * 255], -1)
    elif kind in (3, 4):  # with a palette
        v = np.stack([raw[:n // 2] >> 4, raw[:n // 2] & 15], -1).reshape(-1) if kind == 3 else raw[:n]
        colors = picture(palette).reshape(-1, 4) if palette else np.zeros((1, 4), np.uint8)
        out = colors[np.minimum(v, len(colors) - 1)]
    elif kind in (5, 7):  # I4, IA4
        v = np.stack([raw[:n // 2] >> 4, raw[:n // 2] & 15], -1).reshape(-1).astype(int)
        out = grey(v * 17, v * 17) if kind == 5 else grey((v >> 1) * 255 // 7, (v & 1) * 255)
    elif kind == 6:
        out = grey(raw[:n], raw[:n])
    elif kind == 8:
        v = raw[:n].astype(int)
        out = grey((v >> 4) * 17, (v & 15) * 17)
    elif kind == 9:
        out = grey(raw[:n * 2:2], raw[1:n * 2:2])
    else:
        raise ValueError(f"texture type {kind} isn't supported")
    return np.asarray(out).reshape(height, width, 4).astype(np.uint8)


def dds(image):
    levels, level = [], Image.fromarray(image)
    while True:
        levels.append(level.tobytes())
        if level.size == (1, 1):
            break
        level = level.resize((max(level.width // 2, 1), max(level.height // 2, 1)), Image.BOX)
    height, width = image.shape[:2]
    return (b"DDS " + struct.pack("<7I44x", 124, 0x2100F, height, width, width * 4, 0, len(levels)) +
            struct.pack("<2I4s5I", 32, 4, b"DX10", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x401008, 0, 0, 0, 0) +
            struct.pack("<5I", 28, 3, 0, 1, 0) + b"".join(levels))


class Model:
    def __init__(self, files):
        self.files, self.data, self.pictures, self.made, self.missing = files, bytearray(), {}, {}, set()

    def add(self, block):
        while len(self.data) % 16:
            self.data.append(0)
        self.data += block
        return 0x0A000000 + len(self.data) - len(block)

    def finish(self, commands):
        return self.add(b"".join(struct.pack(">II", *c) for c in commands + [(0xDF000000, 0)])) & 0xFFFFFF

    # The renderer finds the picture by a small one in the N64's memory
    def texture(self, path, width, height, palette=None):
        """Address of the small picture for a tile of this size, and by how much the tile was made smaller"""
        key = path, width, height, palette
        if key in self.made:
            return self.made[key]
        data = self.files.get(path)
        if data is None:
            self.missing.add(path)
            image = np.full((8, 8, 4), 255, np.uint8)
        else:
            image = picture(data, self.files.get(palette) if palette else None)
        by_x = by_y = 1
        while (width // by_x) * (height // by_y) > 2048:
            if width // by_x >= height // by_y:
                by_x *= 2
            else:
                by_y *= 2
        w, h = width // by_x, height // by_y
        small = np.asarray(Image.fromarray(image).resize((w, h), Image.BOX)).astype(int)
        colors = small[..., 0] >> 3 << 11 | small[..., 1] >> 3 << 6 | small[..., 2] >> 3 << 1 | small[..., 3] >> 7
        raw = colors.astype(">u2").tobytes()
        tile, load, block = self.tile(w, h)
        textures.rom = raw
        textures.load.cache_clear()
        textures.decode.cache_clear()
        found = textures.decode(((0xF3, (0xFD100000, 0), load, *block),), tile, (w, h), 0)
        name = f"{found[0]:016x}"
        if name not in self.pictures:
            self.pictures[name] = image
        elif not np.array_equal(self.pictures[name], image) and self.pictures[name].size < image.size:
            self.pictures[name] = image
        self.made[key] = self.add(raw), by_x, by_y, w, h
        return self.made[key]

    @staticmethod
    def tile(w, h, wrap=0):
        line = w // 4
        return ((0xF5100000 | line << 9, wrap), (0xF5100000, 0x07000000),
                (0xF3000000, 0x07000000 | (w * h - 1) << 12 | math.ceil(2048 / line)))

    # A display list as triangles, each with what it's drawn with
    def follow(self, path, limb):
        state = dict(image=None, palette=None, on=True, scale=(65535, 65535), wrap=(0, 0), masks=(0, 0), shifts=(0, 0), size=(32, 32),
                     combine=None, prim=(255,) * 4, modes=0x230405, cut=False)
        slots, out = [None] * 64, []
        matrix, wanted = [limb], [None]

        def run(path, depth):
            root = self.files.xml(path)
            if root is None:
                if not path.endswith("gEmptyDL"):
                    self.missing.add(path)
                return
            for e in root:
                number = lambda key, base=10: int(e.get(key, "0"), base)
                target = e.get("Path", "")
                if e.tag == "CallDisplayList":
                    if target.startswith(">"):
                        if target[1:].lower() == "0x0c000000":
                            state["modes"] |= 0x400
                    elif depth < 10:
                        run(target, depth + 1)
                elif e.tag == "Matrix":
                    address = int(target[1:], 16) if target.startswith(">") else 0
                    if address >> 24 == 0xD and (address & 0xFFFFFF) // 64 < len(WITH_LIST):
                        matrix[0] = WITH_LIST[(address & 0xFFFFFF) // 64] + 1
                elif e.tag == "LoadVertices":
                    vertices, first = self.files.xml(target), number("VertexOffset")
                    if vertices is None:
                        self.missing.add(target)
                        continue
                    for i, v in enumerate(list(vertices)[first:first + number("Count")]):
                        slots[number("VertexBufferIndex") + i] = (matrix[0], *(int(v.get(k)) for k in "XYZSTRGBA"))
                elif e.tag in ("Triangle1", "Triangles2"):
                    for keys in (("V00", "V01", "V02"), ("V10", "V11", "V12"))[:1 if e.tag == "Triangle1" else 2]:
                        corners = [slots[number(k)] for k in keys]
                        if None in corners or len({c[:4] for c in corners}) < 3:
                            continue
                        used = dict(state)
                        out.append((used, corners))
                elif e.tag == "SetTextureImage":
                    wanted[0] = target
                elif e.tag in ("LoadBlock", "LoadTile"):
                    state["image"] = wanted[0]
                elif e.tag == "LoadTLUTCmd":
                    state["palette"] = wanted[0]
                elif e.tag == "SetTextureLUT" and e.get("Mode") == "G_TT_NONE":
                    state["palette"] = None
                elif e.tag == "SetTile" and number("Tile") == 0:
                    wrap = lambda a: (1 if "G_TX_MIRROR" in (e.get(a + "0"), e.get(a + "1")) else 0) | \
                                     (2 if "G_TX_CLAMP" in (e.get(a + "0"), e.get(a + "1")) else 0)
                    state.update(wrap=(wrap("Cms"), wrap("Cmt")), masks=(number("MaskS"), number("MaskT")),
                                 shifts=(number("ShiftS"), number("ShiftT")))
                elif e.tag == "SetTileSize":
                    state["size"] = ((number("Lrs") - number("Uls")) // 4 + 1, (number("Lrt") - number("Ult")) // 4 + 1)
                elif e.tag == "Texture":
                    state.update(on=number("On") != 0, scale=(number("S"), number("T")))
                elif e.tag == "SetCombineLERP":
                    state["combine"] = tuple(sorted(e.attrib.items()))
                elif e.tag == "SetPrimColor":
                    state["prim"] = tuple(number(k) for k in "RGBA")
                elif e.tag in ("SetGeometryMode", "ClearGeometryMode"):
                    bits = sum(MODES.get(k, 0) for k in e.attrib)
                    state["modes"] = state["modes"] | bits if e.tag[0] == "S" else state["modes"] & ~bits
                elif e.tag == "SetRenderMode":
                    state["cut"] = "TEX_EDGE" in e.get("Mode2", "") or "XLU" in e.get("Mode2", "")
        run(path, 0)
        return out

    @staticmethod
    def combine(attributes):
        get = dict(attributes)
        color = lambda key, zero: min(COLORS.get(get[key].removeprefix("G_CCMUX_"), 31), zero)
        alpha = lambda key: ALPHAS.get(get[key].removeprefix("G_ACMUX_"), 7)
        a0, b0, c0, d0 = color("A0", 15), color("B0", 15), color("C0", 31), color("D0", 7)
        a1, b1, c1, d1 = color("A1", 15), color("B1", 15), color("C1", 31), color("D1", 7)
        fix = lambda key, value: 7 if get[key] == "G_CCMUX_0" and key[0] == "D" else value
        d0, d1 = fix("D0", d0), fix("D1", d1)
        return (0xFC000000 | a0 << 20 | c0 << 15 | alpha("Aa0") << 12 | alpha("Ac0") << 9 | a1 << 5 | c1,
                b0 << 28 | b1 << 24 | alpha("Aa1") << 21 | alpha("Ac1") << 18 | d0 << 15 | alpha("Ab0") << 12 |
                alpha("Ad0") << 9 | d1 << 6 | alpha("Ab1") << 3 | alpha("Ad1"))

    def surface(self, state):
        """The commands for what a triangle is drawn with, and what its texture coordinates are divided by"""
        combine = self.combine(state["combine"]) if state["combine"] else (0xFC127E03, 0xFFFFFDF8)
        textured = state["on"] and state["image"] is not None and "TEXEL0" in str(state["combine"])
        r, g, b, a = state["prim"]
        out = [(0xE7000000, 0), combine, (0xFA000000, r << 24 | g << 16 | b << 8 | a), (0xD9000000, state["modes"]),
               (0xE200001C, 0xC8113078 if state["cut"] else 0xC8112078)]
        by = (1, 1)
        if textured:
            width, height = state["size"]
            image = state["image"]
            if image.startswith(">"):
                segment = int(image[1:], 16) >> 24
                address, by_x, by_y, w, h = self.face[segment][0]
                address = segment << 24
            else:
                address, by_x, by_y, w, h = self.texture(image, width, height, state["palette"])
            fit = lambda mask, by: max(mask - by.bit_length() + 1, 0)
            (ws, wt), (ms, mt), (ss, st) = state["wrap"], state["masks"], state["shifts"]
            wrap = wt << 18 | fit(mt, by_y) << 14 | st << 10 | ws << 8 | fit(ms, by_x) << 4 | ss
            tile, load, block = self.tile(w, h, wrap)
            scale = state["scale"]
            if state["modes"] & 0x40000:
                scale = scale[0] // by_x, scale[1] // by_y
            else:
                by = by_x, by_y
            out += [(0xD7000002, scale[0] << 16 | scale[1]), (0xFD100000, address), load, (0xE6000000, 0), block, (0xE7000000, 0), tile,
                    (0xF2000000, (w - 1) << 14 | (h - 1) << 2)]
        else:
            out.append((0xD7000000, 0))
        return out, by

    def triangles(self, found, by):
        out, left = [], list(found)
        while left:
            slot, batch, rest = {}, [], []
            for corners in left:  # as many as fit into the 32 places
                fresh = {c for c in corners if c not in slot}
                if len(slot) + len(fresh) <= 32:
                    slot.update((c, 0) for c in fresh)
                    batch.append(corners)
                else:
                    rest.append(corners)
            order = sorted(slot)
            slot = {c: i for i, c in enumerate(order)}
            at = 0
            while at < len(order):
                end = at
                while end < len(order) and order[end][0] == order[at][0]:
                    end += 1
                limit = lambda v: max(-32768, min(32767, v))
                block = b"".join(struct.pack(">3hH2h4B", *v[1:4], 0, limit(round(v[4] / by[0])), limit(round(v[5] / by[1])),
                                             *(c & 255 for c in v[6:])) for v in order[at:end])
                out += [(0xDA380003, 0x0B000000 + (order[at][0] - 1) * 64), (0x01000000 | (end - at) << 12 | end << 1, self.add(block))]
                at = end
            words = [slot[a] << 17 | slot[b] << 9 | slot[c] << 1 for a, b, c in batch]
            for i in range(0, len(words), 2):
                out.append((0x06000000 | words[i], words[i + 1]) if i + 1 < len(words) else (0x05000000 | words[i], 0))
            left = rest
        return out

    def part(self, path, limb, scale=1, move=(0, 0, 0)):
        groups = {}
        for state, corners in self.follow(path, limb):
            if scale != 1:
                corners = [(c[0], *(round(v * scale + m) for v, m in zip(c[1:4], move)), *c[4:]) for c in corners]
            groups.setdefault(tuple(sorted(state.items(), key=lambda i: i[0])), []).append(corners)
        if not groups:
            return 0, 0
        out = []
        for state, corners in sorted(groups.items(), key=lambda g: dict(g[0])["cut"]):
            commands, by = self.surface(dict(state))
            out += commands + self.triangles(corners, by)
        return self.finish(out), sum(map(len, groups.values()))

    def build(self):
        parts, faces, counts = np.zeros((2, 3, LIMBS), int), np.zeros((2, 14), int), [0, 0]
        for age, (prefix, hands, aiming) in enumerate(AGES):
            if self.files.xml(prefix + "Skel") is None:
                continue
            self.face, sizes = {}, {}
            for i, entry in enumerate(self.files.xml(prefix + "Skel")):
                path = self.files.xml(entry.get("Path")).get("DisplayList1", "")
                for state, _ in self.follow(path, i + 1) if path else []:
                    if state["image"] and state["image"].startswith(">"):
                        sizes[int(state["image"][1:], 16) >> 24] = state["size"]
            for segment, names, first in ((8, [f"Eyes{n}Tex" for n in EYES], 0), (9, [f"Mouth{i}Tex" for i in range(1, 5)], 8)):
                size = sizes.get(segment, (64, 32) if segment == 8 else (32, 32))
                self.face[segment] = [self.texture(prefix + n, *size) for n in names]
                faces[age, first:first + len(names)] = [t[0] & 0xFFFFFF for t in self.face[segment]]
            for i, name in enumerate(aiming):
                if name and self.files.get(prefix + name):
                    faces[age, 12 + i] = self.part(prefix + name, 19)[0]
            path, scale, move, arm = BARE_HANDS[age]
            if self.files.get(path):
                hand = self.part(path, 19, scale, move)[0] | GAMES_WEAPON | (WITH_ARM if arm else 0)
                faces[age, 12:14] = [list_ or hand for list_ in faces[age, 12:14]]
            for i, entry in enumerate(self.files.xml(prefix + "Skel")):
                limb = i + 1
                if limb >= LIMBS or limb == SHEATH:
                    continue
                path = self.files.xml(entry.get("Path")).get("DisplayList1", "")
                for pose, name in enumerate(hands.get(limb, [None])):
                    wanted = prefix + name if name and self.files.get(prefix + name) else path
                    if not wanted or wanted.endswith("gEmptyDL"):
                        continue
                    list_, count = self.part(wanted, limb)
                    parts[age, pose, limb] = list_
                    counts[age] += count
                if limb not in hands:
                    parts[age, 1:, limb] = parts[age, 0, limb]
        setup = self.finish([(0xE7000000, 0), (0xE3000A01, 0x00100000), (0xE3001001, 0), (0xE3001201, 0x2000)])
        end = self.finish([(0xE7000000, 0), (0xFA000000, 0xFFFFFFFF), (0xD7000002, 0xFFFFFFFF), (0xD9000000, 0x00230405),
                           (0xE200001C, 0xC8112078)])
        while len(self.data) % 16:
            self.data.append(0)
        bones = b"".join(struct.pack("<i12f", limb, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0) for limb in range(1, LIMBS)) * 2
        header = struct.pack("<4I", LIMBS - 1, len(self.data), setup, end) + bytes(63 * 4)
        print(f"triangles: {counts[0]} grown up, {counts[1]} as a child, {len(self.pictures)} textures")
        for path in sorted(self.missing):
            print("not found:", path)
        return b"LNK2" + header + struct.pack("<160I", *map(int, parts.reshape(-1)), *map(int, faces.reshape(-1))) + bones + bytes(self.data)


def sample(data):
    """A sound (OSMP, the N64's ADPCM) as 16 bit numbers"""
    codec, size = data[64], struct.unpack_from("<I", data, 68)[0]
    if codec != 0:
        raise ValueError(f"sound type {codec} isn't supported")
    coded, at = data[72:72 + size], 72 + size
    states = struct.unpack_from("<I", data, at + 12)[0]
    at += 16 + states * 2
    order, predictors, count = struct.unpack_from("<3I", data, at)
    book = np.frombuffer(data, "<i2", count, at + 12).reshape(predictors, order, 8).astype(int).tolist()
    out, last = [], [0] * 16
    for frame in range(0, len(coded) - 8, 9):
        shift, table = coded[frame] >> 4, book[min(coded[frame] & 15, predictors - 1)]
        steps = [(n - 16 if n > 7 else n) << shift for b in coded[frame + 1:frame + 9] for n in (b >> 4, b & 15)]
        for half in (0, 8):
            before, now, fresh = last[-order:], steps[half:half + 8], []
            for i in range(8):
                total = sum(table[k][i] * before[k] for k in range(order)) + (now[i] << 11)
                total += sum(table[order - 1][i - 1 - k] * now[k] for k in range(i))
                fresh.append(max(-32768, min(32767, total >> 11)))
            out += fresh
            last = fresh
    return np.array(out, "<i2")


def voice(files):
    clips, blocks, tables, at = [], [], [], 0
    for age in ("Adult", "Child"):
        found = {}
        for path, data in files.files.items():
            match = re.fullmatch(rf"audio/samples/{age} Link - (.*)_META", path)
            if match:
                block = sample(data)
                found[match[1]] = len(clips)
                clips.append((at, len(block)))
                blocks.append(block)
                at += len(block)
        table = bytearray(b"\xff" + bytes(15)) * 34
        for event, wanted in enumerate(VOICE if found else []):
            for choice in (wanted or "").split("|"):
                fitting = [i for name, i in sorted(found.items()) if choice and re.match(choice, name) and "Unused" not in name][:15]
                if fitting:
                    table[event * 16:event * 16 + 1 + len(fitting)] = bytes([len(fitting), *fitting])
                    break
        tables.append(bytes(table))
    if not clips:
        return None
    print(f"sounds: {len(clips)}")
    return b"VOX2" + struct.pack("<2I", VOICE_RATE, len(clips)) + b"".join(struct.pack("<2I", *c) for c in clips) + \
        b"".join(tables) + b"".join(b.tobytes() for b in blocks)


def download(known, folder):
    import hashlib
    with urllib.request.urlopen(f"https://gamebanana.com/apiv11/Mod/{known['page']}/DownloadPage") as answer:
        entry = next((f for f in json.load(answer)["_aFiles"] if f["_sFile"] == known["file"]), None)
    if entry is None:
        sys.exit(f"{known['file']} isn't on https://gamebanana.com/mods/{known['page']} anymore, download the current one there "
                 "and give it to this program")
    print(f"{known['name']} by {known['author']}, https://gamebanana.com/mods/{known['page']}\n"
          f"Licence: {known['licence']}. It's for yourself, the converted mod may not be passed on. Read the page for more terms.\n"
          f"File: {entry['_sFile']}, {entry['_nFilesize'] / 1e6:.1f} MB")
    if input("Download it and agree to the terms? Type yes: ").strip().lower() != "yes":
        sys.exit("Nothing was downloaded.")
    with urllib.request.urlopen(entry["_sDownloadUrl"]) as answer:
        data = answer.read()
    if hashlib.md5(data).hexdigest() != entry["_sMd5Checksum"]:
        sys.exit("The file arrived damaged.")
    path = folder / known["file"]
    path.write_bytes(data)
    return path


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="*", type=Path)
    parser.add_argument("--get", choices=sorted(KNOWN), help="a model this knows, files that are there already aren't downloaded")
    parser.add_argument("--id")
    parser.add_argument("--name")
    parser.add_argument("--author", default="")
    parser.add_argument("-o", "--output", type=Path)
    options = parser.parse_args()
    known = KNOWN.get(options.get, {})
    if not known and not (options.files and options.id and options.name):
        parser.error("either --get, or files with --id and --name")
    name, author, mod = options.name or known["name"], options.author or known.get("author", ""), options.id or options.get
    paths = options.files or [download(known, Path.cwd())]
    files = Files(paths, known.get("skip", ()))
    print("from", ", ".join(files.names))
    model, output = Model(files), options.output or Path(f"{mod}.rtz")
    link, sounds = model.build(), voice(files)
    choice = lambda id_, name_, text, choices: dict(id=id_, name=name_, description=text, type="Enum", options=choices, default=choices[0])
    manifest = dict(game_id="ultimate_trial", id=mod, version="1.0.0", display_name=name, short_description=f"{name} in place of Link.",
                    description=f"{name} in place of Link. The model is by {author or 'someone else'}, converted on this computer. "
                                "Not to be passed on.",
                    authors=[author] if author else [], minimum_recomp_version="0.1.0", enabled_by_default=False)
    if sounds:
        manifest["config_schema"] = dict(options=[choice("voice", "Voice", "Whose voice is heard.", [name, "Link"])])
    with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED) as out:
        out.writestr("mod.json", json.dumps(manifest, indent=1))
        out.writestr("link.bin", link)
        if sounds:
            out.writestr("voice.bin", sounds)
        out.writestr("rt64.json", json.dumps(dict(
            configuration=dict(autoPath="rt64", configurationVersion=3, hashVersion=5, defaultOperation="preload", defaultShift="none"),
            textures=[dict(path=f"{n}.dds", hashes=dict(rt64=n, rice="")) for n in model.pictures])))
        for n, image in model.pictures.items():
            out.writestr(f"{n}.dds", dds(image))
    print(f"{output}: {output.stat().st_size / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
