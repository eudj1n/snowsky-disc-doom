#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Draw app/icon.png, every game app's icon: our own artwork for the home carousel, in the manner of stock's icons
(tilted glassy cards on black, a white glyph). A horned skull with glowing eyes; no id or
Bethesda logo. Needs Pillow. Run from the repository root: python3 tools/icon/make_icon.py"""
import math
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

SIZE = 180  # stock's limit is 180x180 px and 256 KiB
SS = 4  # drawn at 4x, then reduced: smooth edges
N = SIZE * SS
OUT = sys.argv[1] if len(sys.argv) > 1 else "app/icon.png"


def gradient(top, bottom):
    """A vertical RGB gradient over the whole canvas."""
    img = Image.new("RGB", (1, N))
    for y in range(N):
        t = y / (N - 1)
        img.putpixel((0, y), tuple(round(a + (b - a) * t) for a, b in zip(top, bottom)))
    return img.resize((N, N))


def card(cx, cy, side, radius, angle):
    """The mask of a rounded square centred at (cx, cy), rotated by angle degrees."""
    m = Image.new("L", (N, N), 0)
    ImageDraw.Draw(m).rounded_rectangle(
        (cx - side / 2, cy - side / 2, cx + side / 2, cy + side / 2), radius, fill=255)
    return m.rotate(angle, resample=Image.BICUBIC, center=(cx, cy))


def horn(cx, cy, side, s):
    """One horn as a polygon: a crescent from the top of the skull, out and up."""
    pts_out, pts_in = [], []
    for i in range(13):
        t = i / 12
        # outer edge: from the skull's side, sweeping out and up to the tip
        a = math.radians(200 - 95 * t)
        pts_out.append((cx + side * (0.62 + 0.40 * math.cos(a)) * s, cy - 0.38 * side + 0.55 * side * math.sin(a) * -1 * (1 - 0.15 * t)))
        # inner edge: thinner, meeting the tip
        b = math.radians(205 - 100 * t)
        r = 0.27 + 0.13 * t
        pts_in.append((cx + side * (0.50 + r * math.cos(b)) * s, cy - 0.30 * side - 0.40 * side * math.sin(b) * (1 - 0.1 * t)))
    return pts_out + pts_in[::-1]


def skull_mask(cx, cy, k):
    """The white glyph (255) and its eyes (separate mask), k = the glyph's half-width."""
    g = Image.new("L", (N, N), 0)
    d = ImageDraw.Draw(g)
    # horns first, so the cranium covers their roots
    for s in (-1, 1):
        base = [(cx + s * 0.55 * k, cy - 0.55 * k), (cx + s * 0.95 * k, cy - 0.95 * k),
                (cx + s * 1.18 * k, cy - 1.45 * k), (cx + s * 1.12 * k, cy - 1.75 * k),
                (cx + s * 1.00 * k, cy - 1.40 * k), (cx + s * 0.72 * k, cy - 1.05 * k),
                (cx + s * 0.30 * k, cy - 0.80 * k)]
        d.polygon(base, fill=255)
    d.ellipse((cx - 0.82 * k, cy - 1.0 * k, cx + 0.82 * k, cy + 0.55 * k), fill=255)  # cranium
    d.rounded_rectangle((cx - 0.52 * k, cy + 0.10 * k, cx + 0.52 * k, cy + 0.98 * k), 0.18 * k, fill=255)  # jaw
    # cheekbones: the cranium narrows into the jaw
    d.polygon([(cx - 0.80 * k, cy + 0.05 * k), (cx - 0.52 * k, cy + 0.75 * k), (cx - 0.40 * k, cy + 0.1 * k)], fill=255)
    d.polygon([(cx + 0.80 * k, cy + 0.05 * k), (cx + 0.52 * k, cy + 0.75 * k), (cx + 0.40 * k, cy + 0.1 * k)], fill=255)
    holes = Image.new("L", (N, N), 0)
    h = ImageDraw.Draw(holes)
    eyes = Image.new("L", (N, N), 0)
    e = ImageDraw.Draw(eyes)
    for s in (-1, 1):  # slanted, angry eyes
        eye = [(cx + s * 0.66 * k, cy - 0.38 * k), (cx + s * 0.12 * k, cy - 0.12 * k),
               (cx + s * 0.16 * k, cy + 0.14 * k), (cx + s * 0.58 * k, cy + 0.06 * k)]
        e.polygon(eye, fill=255)
    h.polygon([(cx, cy + 0.22 * k), (cx - 0.12 * k, cy + 0.44 * k), (cx + 0.12 * k, cy + 0.44 * k)], fill=255)  # nose
    for i in range(-2, 3):  # teeth
        x = cx + i * 0.19 * k
        h.rectangle((x - 0.035 * k, cy + 0.62 * k, x + 0.035 * k, cy + 0.98 * k), fill=255)
    h.rectangle((cx - 0.52 * k, cy + 0.60 * k, cx + 0.52 * k, cy + 0.66 * k), fill=255)  # the mouth line
    g = ImageChops.subtract(g, holes)
    g = ImageChops.subtract(g, eyes)
    return g, eyes


def main():
    img = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    # the back card: bright, tilted, up and to the right (as stock's cards sit)
    back = card(N * 0.58, N * 0.40, N * 0.58, N * 0.10, -14)
    img.paste(gradient((255, 128, 40), (214, 30, 18)), (0, 0), back)
    # the front card: darker, translucent, with a light rim; the glyph sits on it
    front = card(N * 0.45, N * 0.55, N * 0.66, N * 0.11, 0)
    glass = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    glass.paste(gradient((150, 22, 16), (70, 6, 6)), (0, 0), front)
    glass.putalpha(front.point(lambda v: v * 222 // 255))
    img = Image.alpha_composite(img, glass)
    rim = ImageChops.subtract(front, front.filter(ImageFilter.MinFilter(9)))
    rim_layer = Image.new("RGBA", (N, N), (255, 190, 150, 0))
    rim_layer.putalpha(rim.point(lambda v: v * 110 // 255))
    img = Image.alpha_composite(img, rim_layer)
    # the glyph
    cx, cy, k = N * 0.45, N * 0.57, N * 0.175
    glyph, eyes = skull_mask(cx, cy, k)
    glow = eyes.filter(ImageFilter.GaussianBlur(SS * 3))
    glow_layer = Image.new("RGBA", (N, N), (255, 150, 30, 0))
    glow_layer.putalpha(glow.point(lambda v: min(255, v * 2)))
    img = Image.alpha_composite(img, glow_layer)
    eye_layer = Image.new("RGBA", (N, N), (255, 214, 64, 0))
    eye_layer.putalpha(eyes)
    img = Image.alpha_composite(img, eye_layer)
    white = Image.new("RGBA", (N, N), (255, 255, 255, 0))
    white.putalpha(glyph)
    img = Image.alpha_composite(img, white)
    img = img.resize((SIZE, SIZE), Image.LANCZOS)
    # fully transparent pixels black, for a reader that ignores alpha (the carousel is black)
    px = img.load()
    for y in range(SIZE):
        for x in range(SIZE):
            if px[x, y][3] == 0:
                px[x, y] = (0, 0, 0, 0)
    img.save(OUT, optimize=True)
    print(f"{OUT}: {SIZE}x{SIZE} RGBA")


if __name__ == "__main__":
    main()
