#!/usr/bin/env python3
"""Makes assets/gerudo.rtz, which puts a Gerudo of the game's own in place of Link.

The mod has nothing from the game in it. It only says which object of the ROM has her, and where on Link's limbs each of her
own goes; src/ut/link_model.cpp loads her from the player's ROM. The numbers for Link are how far apart his joints are.

In the game's skeletons x runs along a limb and z to the left, so most of her limbs only have to be made as long as his.
"""
import json
import struct
import zipfile
from pathlib import Path

import numpy as np

OBJECT, SKELETON, COLOR = 0x169, 0xA8E8, 0xE1FF00FF
EYES = (0x3F38, 0x4338, 0x4738)  # open, half, closed
# Her limbs with something to draw: what it is, and the address of its display list. They have the matrices in this order.
LIMBS = [(1, 0x600A390), (3, 0x600A3D8), (4, 0x600A3F0), (5, 0x600A408), (6, 0x600A4A0), (7, 0x600A4B8), (9, 0x600A4F0), (11, 0x600A518),
         (12, 0x600A530), (14, 0x600A568), (16, 0x600A590), (17, 0x600A5A8), (18, 0x600A610), (19, 0x600A658), (20, 0x600A670),
         (21, 0x600A6A8), (22, 0x600A6F0)]
CHEST, TAIL, HEAD, HIPS = 1, 3, (4, 5), 22
# Which of Link's limbs each hangs on. The ponytail goes with his cap.
ON_LINK = {1: 21, 22: 2, 3: 12, 4: 11, 5: 11, 6: 17, 7: 18, 9: 19, 11: 14, 12: 15, 14: 16, 16: 7, 17: 8, 18: 9, 19: 4, 20: 5, 21: 6}
LONG = {6: 1050, 7: 850, 11: 1050, 12: 850, 16: 1500, 17: 1414, 19: 1500, 20: 1414}  # her own lengths
AGES = [  # his upper and lower arm, upper and lower leg, the middle of the hips on limb 2, his head as the cap sees it when he stands
    dict(arm=(919, 754), leg=(1305, 1257), hips=(547.5, 72.5, 7.5),
         cap=((-0.33, 0.944, 0, 562.5), (-0.944, -0.33, 0, -512.3), (0, 0, 1, 0)),
         size=0.9, thick=0.92, apart=40, hand=0.92, foot=0.95, chest=(1.03, 0.93, 1.08), chest_at=-90, wide=0.95, head=1.0, neck=60),
    dict(arm=(579, 520), leg=(696, 821), hips=(436, 53.5, 1),
         cap=((-0.397, 0.918, 0, 469.9), (-0.918, -0.397, 0, -600.6), (0, 0, 1, 0)),
         size=0.6, thick=0.64, apart=20, hand=0.68, foot=0.7, chest=(0.72, 0.66, 0.74), chest_at=-60, wide=0.7, head=1.3, neck=40),
]
# In her lists: what draws the swords on her hips, and her veil with its ends
SWORDS, MASK = (0xA750, 0xA758, 0xA760, 0xA768), (0xA3F0, 0xA3F8, 0xA458, 0xA460, 0xA478, 0xA480)
# The palettes of her collar and gauntlets and of her shoes, how many colors, and the command that loads them
REDS = ((0x38B0, 10, 0x9770), (0x50B8, 15, 0xA008))
# Where her hands go on Link's wrists, and what turns her right hand into the mirror image of the left one
HAND_AT = np.array([0, 0, 60])
RIGHT_TURN = np.array([[0.921, 0.388, 0.026], [-0.311, 0.694, 0.649], [0.234, -0.606, 0.76]])
RIGHT_MOVE = np.array([170.2, 99.7, -124.2])
SHOULDERS_IN, ARMS_OUT, ELBOWS = (2.0, 1.4), 0.12, 0.7  # with empty hands, in the area's units and radians, and a part of the bend
UNDER_SWORDS = 0xA268  # sets the color of a bit of the trousers
# The game's own sounds of Gerudo by the number of Link's: Twinrova's shouts, a fighter who is hit and who dies, Nabooru, and the
# guards in the garden. The fighters' attack (0x3998) and breath (0x39C6) have next to no voice in them, only a whoosh.
SHOUT, LONG_SHOUT, HURT, DIES, EFFORT, GASP, CALL = 0x39B4, 0x39B3, 0x3999, 0x399A, 0x685C, 0x685A, 0x6872
VOICE = {SHOUT: (0, 2, 23, 28), LONG_SHOUT: (1, 21), HURT: (5, 6, 11, 26, 30, 31), DIES: (7, 8, 12, 13, 29),
         EFFORT: (3, 4, 20, 24, 25), GASP: (9, 10, 14, 15, 17, 18, 19), CALL: (22,)}  # drinking (16) stays


def matrix(turn, place):
    out = np.eye(4)
    out[:3, :3], out[:3, 3] = turn, place
    return out


def bones(a):
    lengths = {6: a["arm"][0], 7: a["arm"][1], 16: a["leg"][0], 17: a["leg"][1]}
    lengths |= {11: lengths[6], 12: lengths[7], 19: lengths[16], 20: lengths[17]}
    size, out = a["size"], {}
    for limb, length in lengths.items():
        side = {16: 1, 19: -1}.get(limb, 0) * a["apart"]
        out[limb] = matrix(np.diag([length / LONG[limb], a["thick"], a["thick"]]), (0, 0, side))
    # Link's hands point along y with the thumb at x, hers along x with the thumb at -y. Her right one is modelled at an angle.
    turned = np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1]]) * a["hand"]
    out[14] = matrix(turned, HAND_AT * a["hand"])
    out[9] = matrix(turned @ RIGHT_TURN, (HAND_AT * (1, 1, -1) + np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1]]) @ RIGHT_MOVE) * a["hand"])
    out[18] = out[21] = matrix(np.eye(3) * a["foot"], (0, 0, 0))
    out[CHEST] = matrix(np.diag(a["chest"]), (a["chest_at"], 0, 0))
    out[HIPS] = matrix(np.array([[0, -1, 0], [0, 0, -1], [1, 0, 0]]) @ np.diag([a["wide"], 1, 1]) * size, np.add(a["hips"], (150 * size, -100 * size, 0)))
    head = matrix(np.array([[0, 1, 0], [-1, 0, 0], [0, 0, 1]]) * size * a["head"], (0, -a["neck"], 0))
    out[4] = out[5] = head
    root = np.vstack([a["cap"], (0, 0, 0, 1)]) @ head @ (900, -300, 0, 1)
    out[TAIL] = matrix(np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1]]) * size * a["head"], root[:3])
    return out


def main():
    data = bytearray(16)

    def add(*commands):
        at = len(data)
        data.extend(b"".join(struct.pack(">II", *c) for c in commands + ((0xDF000000, 0),)))
        data.extend(bytes(-len(data) % 16))
        return at

    setup = add((0xE7000000, 0), (0xE3000A01, 0x00100000), (0xE3001001, 0), (0xE3001201, 0x2000), (0xE200001C, 0xC8112078))
    end = add((0xE7000000, 0), (0xE3001001, 0), (0xFA000000, 0xFFFFFFFF), (0xD7000002, 0xFFFFFFFF), (0xD9000000, 0x00230405), (0xE200001C, 0xC8112078))
    parts = np.zeros((2, 3, 22), int)
    for link in set(ON_LINK.values()):
        commands = []
        for i, (limb, entry) in enumerate(LIMBS):
            if ON_LINK[limb] == link:
                commands += [(0xDA380003, 0x0D000000 + i * 64), (0xDE000000, entry)]
        parts[:, :, link] = add(*commands)
    faces = [EYES[k] for k in (0, 1, 2, 0, 0, 0, 1, 2)] + [0] * 6
    header = struct.pack("<4I", len(LIMBS), len(data), setup, end) + bytes(63 * 4)
    table = b""
    for age in AGES:
        fitted = bones(age)
        for limb, _ in LIMBS:
            table += struct.pack("<i12f", ON_LINK[limb], *fitted[limb][:3].reshape(-1))
    options = b"".join(struct.pack("<8I", *hidden, *[0] * (8 - len(hidden))) for hidden in (SWORDS, MASK))
    options += b"".join(struct.pack("<3I", *red) for red in REDS) + struct.pack("<4fI", *SHOULDERS_IN, ARMS_OUT, ELBOWS, UNDER_SWORDS)
    link = b"LNK4" + header + struct.pack("<160I", *map(int, parts.reshape(-1)), *(faces * 2)) + struct.pack("<2I", OBJECT, COLOR) + options + table + data
    sounds = [0] * 32
    for sound, instead_of in VOICE.items():
        for i in instead_of:
            sounds[i] = sound
    manifest = dict(
        game_id="ultimate_trial", id="gerudo", version="1.0.0", display_name="Gerudo", short_description="The veiled Gerudo in place of Link.",
        description="The Gerudo from the garden in place of Link, with voices of the game's Gerudo. Her clothes have the "
                    "color of the tunic you wear.\n\nHer model and voice come from your own ROM.",
        authors=["Vandal33187"], minimum_recomp_version="0.1.0", enabled_by_default=False, dependencies=[],
        config_schema=dict(options=[dict(id="voice", name="Voice", description="Whose voice is heard.", type="Enum",
                                         options=["Gerudo", "Link"], default="Gerudo"),
                                    dict(id="swords", name="Swords", description="The two swords on her hips.", type="Enum",
                                         options=["Shown", "Hidden"], default="Shown"),
                                    dict(id="mask", name="Mask", description="The veil in front of her face.", type="Enum",
                                         options=["Shown", "Hidden"], default="Shown")]))
    path = Path(__file__).parent.parent / "assets/gerudo.rtz"
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as out:
        for name, content in (("mod.json", json.dumps(manifest, indent=1)), ("link.bin", link), ("voice.bin", b"VOXG" + struct.pack("<32H", *sounds))):
            out.writestr(zipfile.ZipInfo(name, (2026, 12, 30, 0, 0, 0)), content, zipfile.ZIP_DEFLATED)
    print(path, path.stat().st_size, "bytes")


if __name__ == "__main__":
    main()
