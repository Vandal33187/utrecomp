"""Draws the names of the aspect ratio options for the game's own menus into src/ut/aspect_labels.inl: python3 tools/aspect_labels.py

The pause menu's are 128x24 in the middle, the ones for a new file 64x16 on the left. A byte is 4 bits of brightness and 4 of opacity."""
import os
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
big = 8


def label(text, font, cap, width, height, baseline, left, grow, soft, edge):
    face = ImageFont.truetype(font, 100)
    box = face.getbbox("H")
    face = ImageFont.truetype(font, round(100 * cap * big / (box[3] - box[1])))
    glyphs = Image.new("L", (width * big, height * big))
    x = left * big if left is not None else width * big / 2
    ImageDraw.Draw(glyphs).text((x, baseline * big), text, 255, face, anchor="ls" if left is not None else "ms")
    around = glyphs.filter(ImageFilter.GaussianBlur(grow * big / 2)).point(lambda v: 255 if v > 20 else 0)
    around = around.filter(ImageFilter.GaussianBlur(soft * big)).point(lambda v: round(v * edge))
    small = lambda image: image.resize((width, height), Image.BOX)
    bright, solid = small(glyphs), small(ImageChops.lighter(glyphs, around))
    return [(round(i / 17) << 4) | round(a / 17) for i, a in zip(bright.getdata(), solid.getdata())]


pause = (os.path.join(root, "assets/ChiaroBold.otf"), 13.5, 128, 24, 17.5, None, 2.2, 0.5, 0.67)
new_file = ("/usr/share/fonts/liberation/LiberationSans-Bold.ttf", 7.4, 64, 16, 12, 4, 2.2, 0.4, 1)
with open(os.path.join(root, "src/ut/aspect_labels.inl"), "w") as out:
    out.write("// Made by tools/aspect_labels.py\n")
    for name, style in (("pause", pause), ("new_file", new_file)):
        out.write(f"static const uint8_t {name}_labels[2][{style[2] * style[3]}] = {{\n")
        for text in ("Original", "Expand"):
            data = label(text, *style)
            out.write("    {\n")
            for i in range(0, len(data), 32):
                out.write("        " + ",".join(map(str, data[i:i + 32])) + ",\n")
            out.write("    },\n")
        out.write("};\n")
