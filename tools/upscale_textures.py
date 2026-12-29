#!/usr/bin/env python3
# Makes "HD Textures", a mod for Ultimate Trial with its textures four times the size: build/gen/hd_textures.rtz.
#
# Real-ESRGAN enlarges them (https://github.com/xinntao/Real-ESRGAN, the realesrgan-ncnn-vulkan program, give the folder
# it's in). Its result is then tied to the original's colors, soft parts stay soft, and what Seam Hunter joins stays
# joined. It's made from the ROM's own pictures, so like the ROM it isn't to be shared.
#
# Pictures the game's code puts together itself are only known in part. --dump takes a folder made by playing with
# UT_DUMP_TEXTURES set to it and adds what's in there.
#
# Needs numpy, pillow and xxhash.
import argparse
import json
import subprocess
import sys
import tempfile
import zipfile
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from PIL import Image

import collect_textures as collect
import seam_hunter as seams

SCALE, PAD = 4, 16
MOD = {
    "game_id": "ultimate_trial", "id": "hd_textures", "version": "1.0.0", "display_name": "HD Textures",
    "short_description": "The game's own textures, upscaled to four times the size.",
    "description": "Every texture enlarged with Real-ESRGAN. Works with Seam Hunter, leave that on.\n\n"
                   "Made from the game's own textures by tools/upscale_textures.py.",
    "authors": ["Vandal33187"], "minimum_recomp_version": "0.1.0", "enabled_by_default": False, "dependencies": [],
}
# What the code draws: file, offset, format, depth, width, height, how many, how many of them side by side (0: on their own)
PICTURES = [
    (7, 0, 0, 3, 32, 32, 95, 0),           # items
    (7, 0x5F3C0, 3, 1, 80, 32, 69, 15),    # pause menu
    (8, 0, 0, 3, 24, 24, None, 0),         # quest items
    (21, 0, 4, 0, 16, 16, None, 0),        # letters
    (1025, 0x2D080, 0, 3, 320, 2, 115, 1),  # opening screens
    (860, 0x5A00, 0, 3, 160, 6, 15, 1),
]


# ---- collecting ----

def everything(rom):
    collect.rom = seams.rom = rom
    files = collect.files()
    table = collect.objects(files)
    found, missing, joined = {}, [], []
    keep, field = table[1], table[2]
    for i, place in enumerate(table):
        if place[0] < place[1]:
            collect.scan(*place, {6: place, 4: keep if i > 3 else place, 5: place}, found, missing)
    sure = set(found)
    collect.by_actors(files, table, missing, found)
    for name in [n for n in found if n not in sure and noise(found[n].image)]:
        del found[name]
    for number in range(seams.SCENE_COUNT):
        start, rooms = seams.rooms(number)
        end = seams.u32(seams.SCENE_TABLE + number * 0x14 + 4)
        if not start < end <= len(rom):
            continue
        for room in [start] + rooms:
            for place in [f for f in files if f[0] == room]:
                collect.scan(*place, {2: (start, end), 3: place, 4: keep, 5: field}, found, missing)
    for number, offset, form, depth, width, height, count, across in PICTURES:
        members = {}
        start, end = files[number]
        size = width * height * (4 << depth) // 8
        for i in range(count or (end - start - offset) // size):
            one = {}
            collect.pictures(start, end, form, depth, width, height, one, 1, offset + i * size)
            for texture in one.values():
                members[i] = texture
                texture.modes = (2, 2)
                found.setdefault(texture.name, texture)
        if across:
            joined.append((width, height, across, members))
    return found, joined


def add_dump(folder, found):
    formats = {"RGBA": 0, "YUV": 1, "CI": 2, "IA": 3, "I": 4}
    tables = {"None": 0, "RGBA16": 0x8000, "IA16": 0xC000}
    added = 0
    for info in sorted(Path(folder).glob("*.tile.json")):
        name = int(info.name.split(".")[0], 16)
        memory = info.with_name(info.name.replace(".tile.json", ".tmem"))
        if name in found or not memory.exists():
            continue
        described = json.loads(info.read_text())
        t, size, table = described["tile"], (described["width"], described["height"]), tables[described["tlut"]]
        tile = (formats.get(t["fmt"], t["fmt"]) << 21 | t["siz"] << 19 | t["line"] << 9 | t["tmem"], t["palette"] << 20)
        data = memory.read_bytes()
        image = collect.colors_of(data, tile, size, table) if max(size) <= 1024 and len(data) == 4096 else None
        if image is None or collect.name_of(data, tile, size, table) != name:
            continue
        modes = tuple(2 if t[m] == 0 else t[c] for m, c in (("masks", "cms"), ("maskt", "cmt")))
        found[name] = collect.Texture(name, image, tile[0] >> 21 & 7, modes, size)
        added += 1
    return added


def noise(image):
    """Whether it's something else read as a picture: neighbors are no more alike than any two pixels"""
    values = image[..., :3].mean(-1) + image[..., 3]
    spread = values.std()
    if spread < 1 or min(values.shape) < 8:
        return False
    near = (np.abs(np.diff(values, axis=0)).mean() + np.abs(np.diff(values, axis=1)).mean()) / 2
    return near > 0.85 * spread


# ---- enlarging ----

def padded(image, modes):
    kinds = ["edge" if m & 2 else "symmetric" if m & 1 else "wrap" for m in modes]
    image = np.pad(image, ((0, 0), (PAD, PAD), (0, 0)), kinds[0])
    return np.pad(image, ((PAD, PAD), (0, 0), (0, 0)), kinds[1])


def spread_colors(image):
    """Gives what can't be seen the colors next to it, so edges don't get a dark rim"""
    color, known = image[..., :3].copy(), image[..., 3] > 8
    if known.all() or not known.any():
        return color
    for _ in range(12):
        if known.all():
            break
        total, count = np.zeros_like(color), np.zeros(known.shape)
        for axis, step in ((0, 1), (0, -1), (1, 1), (1, -1)):
            there = np.roll(known, step, axis)
            total += np.roll(color, step, axis) * there[..., None]
            count += there
        new = ~known & (count > 0)
        color[new] = total[new] / count[new][:, None]
        known = known | new
    color[~known] = color[known].mean(0)
    return color


def smooth(image):
    """Four times the size without adding anything"""
    layers = [np.asarray(Image.fromarray(image[..., i].astype(np.float32)).resize(
        (image.shape[1] * SCALE, image.shape[0] * SCALE), Image.BICUBIC)) for i in range(image.shape[2])]
    return np.stack(layers, -1).astype(np.float64)


def smaller(image, by=SCALE):
    height, width, depth = image.shape
    return image.reshape(height // by, by, width // by, by, depth).mean((1, 3))


def corrected(result, original):
    """The new detail with the original's colors"""
    plain = smooth(original)
    gray = original.mean(-1)
    around = np.stack([np.roll(gray, (y, x), (0, 1)) for y in (-1, 0, 1) for x in (-1, 0, 1)])
    detail = np.clip((np.ptp(around, axis=0) - 4) / 16, 0, 1)
    result = plain + (result - plain) * np.clip(smooth(detail[..., None]), 0, 1)
    for _ in range(3):
        result = np.clip(result + smooth(original - smaller(result)), 0, 255)
    return result


def prepare(texture):
    """What to enlarge: colors and, if it has any, transparency"""
    image = padded(texture.image, texture.modes)
    alpha = image[..., 3:]
    if texture.form == 4:
        return image[..., :3], None
    return spread_colors(image), alpha if np.ptp(alpha) > 0 else None


def finish(texture, color, alpha, new_color, new_alpha):
    color = corrected(new_color, color) if new_color is not None else np.clip(smooth(color), 0, 255)
    if texture.form in (3, 4):  # shades of gray
        color = np.repeat(color.mean(-1, keepdims=True), 3, -1)
    if texture.form == 4:
        out = np.concatenate([color, color[..., :1]], -1)
    else:
        if alpha is None:
            clear = np.full(color.shape[:2] + (1,), texture.image[0, 0, 3])
        else:
            clear = corrected(new_alpha.mean(-1, keepdims=True), alpha) if new_alpha is not None else np.clip(smooth(alpha), 0, 255)
            if np.isin(alpha, (0, 255)).all():
                clear = np.clip((clear - 127.5) * 2.5 + 127.5, 0, 255)
        out = np.concatenate([color, clear], -1)
    edge = PAD * SCALE
    return whole_numbers(out[edge:-edge, edge:-edge])


def whole_numbers(image):
    return (image + 0.5).clip(0, 255).astype(np.uint8)


def finish_one(job):
    texture, folder = job

    def new(kind):
        path = Path(folder) / f"{texture.name:016x}{kind}.png"
        return np.asarray(Image.open(path).convert("RGB")).astype(np.float64) if path.exists() else None

    return finish(texture, *prepare(texture), new("c"), new("a"))


def enlarge_all(textures, program, model):
    """By name. The program does whole folders, that's much faster."""
    result = {}
    with tempfile.TemporaryDirectory(dir=Path(program).parent) as work:
        source, target = Path(work) / "in", Path(work) / "out"
        source.mkdir()
        target.mkdir()
        for name, texture in textures.items():
            color, alpha = prepare(texture)
            if min(texture.image.shape[:2]) < 12:
                continue
            Image.fromarray((color + 0.5).clip(0, 255).astype(np.uint8)).save(source / f"{name:016x}c.png", compress_level=1)
            if alpha is not None:
                Image.fromarray(np.repeat(alpha, 3, -1).astype(np.uint8)).save(source / f"{name:016x}a.png", compress_level=1)
        wanted = len(list(source.iterdir()))
        print(f"enlarging {wanted} pictures", flush=True)
        subprocess.run([str(Path(program).resolve()), "-i", str(source.resolve()), "-o", str(target.resolve()), "-n", model, "-g", "0",
                        "-m", str((Path(program).parent / "models").resolve())], check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)
        made = len(list(target.iterdir()))
        if made != wanted:
            sys.exit(f"only {made} of {wanted} came back")

        with ProcessPoolExecutor(6) as workers:
            jobs = ((t, target) for t in textures.values())
            for name, image in zip(textures, workers.map(finish_one, jobs, chunksize=16)):
                result[name] = image
    return result


# ---- writing ----

WEIGHTS = np.array([0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64])


def bc7(image):
    """Blocks of 4 x 4 as BC7, all in its mode 6: two colors with transparency and 16 steps between them"""
    height, width = image.shape[:2]
    image = np.pad(image, ((0, -height % 4), (0, -width % 4), (0, 0)), "edge")
    rows, columns = image.shape[0] // 4, image.shape[1] // 4
    pixels = image.reshape(rows, 4, columns, 4, 4).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 4).astype(np.float64)
    middle = pixels.mean(1, keepdims=True)
    off = pixels - middle
    spread = np.einsum("bij,bik->bjk", off, off)
    axis = np.abs(off).sum(1) + 1e-6
    axis = np.where(np.einsum("bij,bi->bj", off, off[..., :3].sum(-1)) < 0, -axis, axis)
    for _ in range(6):
        axis = np.einsum("bjk,bk->bj", spread, axis) + 1e-9
        axis /= np.linalg.norm(axis, axis=1, keepdims=True)
    along = np.einsum("bij,bj->bi", off, axis)
    ends = np.stack([middle[:, 0] + axis * along.min(1, keepdims=True), middle[:, 0] + axis * along.max(1, keepdims=True)], 1)
    solid = (pixels[..., 3] >= 254.5).all(1)

    def quantize(ends):
        best, error = None, None
        for low in (0, 1):
            value = np.clip(np.round((ends - low) / 2), 0, 127).astype(np.int64)
            wrong = ((value * 2 + low - ends) ** 2).sum(-1)
            if low == 0:
                wrong = np.where(solid[:, None], 1e9, wrong)
                best, error, bit = value, wrong, np.zeros(wrong.shape, np.int64)
            else:
                better = wrong < error
                best = np.where(better[..., None], value, best)
                bit = np.where(better, 1, bit)
        return best, bit

    def indices(value, bit):
        real = value * 2 + bit[..., None]
        line = (real[:, 1] - real[:, 0]).astype(np.float64)
        length = np.maximum((line ** 2).sum(-1), 1e-9)
        at = np.einsum("bij,bj->bi", pixels - real[:, :1], line) / length[:, None]
        return np.abs(at[..., None] * 64 - WEIGHTS).argmin(-1)

    value, bit = quantize(np.clip(ends, 0, 255))
    index = indices(value, bit)
    # the two colors that fit the steps chosen best
    part = WEIGHTS[index] / 64
    a, b, c = ((1 - part) ** 2).sum(1), (part * (1 - part)).sum(1), (part ** 2).sum(1)
    size = a * c - b * b
    x, y = np.einsum("bi,bij->bj", 1 - part, pixels), np.einsum("bi,bij->bj", part, pixels)
    safe = np.where(size > 1e-6, size, 1)[:, None]
    fitted = np.stack([(x * c[:, None] - y * b[:, None]) / safe, (y * a[:, None] - x * b[:, None]) / safe], 1)
    fitted = np.where((size > 1e-6)[:, None, None], np.clip(fitted, 0, 255), ends.clip(0, 255))
    value2, bit2 = quantize(fitted)
    index2 = indices(value2, bit2)

    def wrong(value, bit, index):
        real, part = value * 2 + bit[..., None], WEIGHTS[index][..., None] / 64
        return ((real[:, :1] * (1 - part) + real[:, 1:] * part - pixels) ** 2).sum((1, 2))

    better = wrong(value2, bit2, index2) < wrong(value, bit, index)
    value, bit = np.where(better[:, None, None], value2, value), np.where(better[:, None], bit2, bit)
    index = np.where(better[:, None], index2, index)
    turn = index[:, 0] >= 8  # the first index has one bit less
    value, bit = np.where(turn[:, None, None], value[:, ::-1], value), np.where(turn[:, None], bit[:, ::-1], bit)
    index = np.where(turn[:, None], 15 - index, index).astype(np.uint64)
    value, bit = value.astype(np.uint64), bit.astype(np.uint64)
    first = np.full(len(value), 0x40, np.uint64)
    for i in range(4):
        for e in (0, 1):
            first |= value[:, e, i] << np.uint64(7 + 14 * i + 7 * e)
    first |= bit[:, 0] << np.uint64(63)
    second = bit[:, 1] | index[:, 0] << np.uint64(1)
    for i in range(1, 16):
        second |= index[:, i] << np.uint64(4 * i)
    return np.stack([first, second], 1).astype("<u8").tobytes()


def dds(image):
    """A DDS file with smaller versions for the distance"""
    height, width = image.shape[:2]
    levels, now = [], image.astype(np.float64)
    while True:
        levels.append(bc7(now))
        if min(now.shape[:2]) < 8 or now.shape[0] % 2 or now.shape[1] % 2:
            break
        now = smaller(now, 2)
    header = np.zeros(37, "<u4")
    header[0] = 0x20534444
    header[1:8] = 124, 0xA1007, height, width, len(levels[0]), 0, len(levels)
    header[19:22] = 32, 4, 0x30315844
    header[27] = 0x401008
    header[32:37] = 98, 3, 0, 1, 0
    return header.tobytes() + b"".join(levels)


def main():
    root = Path(__file__).resolve().parent.parent
    gen = root / "build" / "gen"
    parser = argparse.ArgumentParser()
    parser.add_argument("upscaler", help="the folder with realesrgan-ncnn-vulkan and its models")
    parser.add_argument("--rom", default=gen / "ut_decompressed.z64", help="decompressed, from prepare_ut.py")
    parser.add_argument("--model", default="realesrgan-x4plus")
    parser.add_argument("--dump", help="folder with dumped textures")
    parser.add_argument("--without", action="append", default=[], help="another texture mod (.rtz) that was on while dumping, its textures are left out")
    parser.add_argument("--preview", help="folder for pictures of the result")
    parser.add_argument("-o", "--output", default=gen / "hd_textures.rtz")
    args = parser.parse_args()
    sys.setrecursionlimit(10000)
    found, together = everything(Path(args.rom).read_bytes())
    print(f"{len(found)} textures in the ROM")
    if args.dump:
        print(f"{add_dump(args.dump, found)} more in the dump")
    for other in args.without:
        with zipfile.ZipFile(other) as pack:
            for texture in json.loads(pack.read("rt64.json"))["textures"]:
                found.pop(texture["hashes"]["rt64"], None)
    textures = {n: t for n, t in found.items() if min(t.size) >= 4 and max(t.size) >= 8 and np.ptp(t.image, axis=(0, 1)).max() > 0}

    # what's cut into pieces goes through in one piece
    whole = {}
    for number, (width, height, across, members) in enumerate(together):
        picture = np.zeros((height * (max(members) // across + 1), width * across, 4))
        for i, texture in members.items():
            y, x = i // across * height, i % across * width
            picture[y:y + height, x:x + width] = texture.image
        form = next(iter(members.values())).form
        whole[number] = collect.Texture(number, picture, form, (2, 2), picture.shape[1::-1])
    pieces = {t.name for *_, members in together for t in members.values()}
    result = enlarge_all({**{n: t for n, t in textures.items() if n not in pieces}, **whole}, Path(args.upscaler) / "realesrgan-ncnn-vulkan", args.model)
    for number, (width, height, across, members) in enumerate(together):
        picture = result.pop(number)
        for i, texture in members.items():
            y, x = i // across * height * SCALE, i % across * width * SCALE
            result[texture.name] = picture[y:y + height * SCALE, x:x + width * SCALE]

    # what Seam Hunter changes on the plain ones is changed here as well
    images, _ = seams.join()
    both = [name for name in images if name in result]
    for name in both:
        result[name] = whole_numbers(result[name] + images[name] - seams.enlarge(found[name].image))
    print(f"{len(both)} of {len(images)} joined")

    if args.preview:
        Path(args.preview).mkdir(parents=True, exist_ok=True)
        for name, image in result.items():
            Image.fromarray(image).save(Path(args.preview) / f"{name:016x}.png", compress_level=1)
    database = {"configuration": {"autoPath": "rt64", "configurationVersion": 3, "hashVersion": 5,
                                  "defaultOperation": "stream", "defaultShift": "half"}, "textures": []}
    with zipfile.ZipFile(args.output, "w", zipfile.ZIP_STORED) as pack, ProcessPoolExecutor(6) as workers:
        pack.writestr("mod.json", json.dumps(MOD, indent=4))
        names = sorted(result)
        for name, data in zip(names, workers.map(dds, (result[n] for n in names), chunksize=16)):
            pack.writestr(f"{name:016x}.dds", data)
            database["textures"].append({"path": f"{name:016x}.dds", "hashes": {"rt64": f"{name:016x}", "rice": ""}})
        pack.writestr("rt64.json", json.dumps(database))
    print(f"{len(names)} textures in {args.output}, {Path(args.output).stat().st_size >> 20} MB")


if __name__ == "__main__":
    main()
