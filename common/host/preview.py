#!/usr/bin/env python3
"""Draw a page recorded by common/host/host.h as a PNG at 2x, pixel for pixel as open-field's base paints it.

    python preview.py page.page page.png path/to/open-field/module/build_r6b_paint.cpp

The last argument is the base's paint unit, whose 5 x 7 font is read from its source.
"""
import re
import sys
from PIL import Image

W, H = 480, 224


def rgb(c):
    return ((c >> 11) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31)


def font(path):
    text = open(path, encoding="utf-8").read().split("FONT[GLYPHS]", 1)[1]
    return [[int(v, 16) for v in m.split(",")] for m in re.findall(r"\{((?:\s*0x[0-9a-f]{2},?){7})\s*\}", text)]


def draw(lines, glyphs):
    page = [[0] * W for _ in range(H)]

    def box(x, y, w, h, c):
        for r in range(max(0, y), min(H, y + h)):
            for q in range(max(0, x), min(W, x + w)):
                page[r][q] = c

    for line in lines:
        line = line.rstrip("\n")
        kind = line.split(" ", 1)[0]
        if kind == "text":
            x, y, scale, c = map(int, line.split(" ")[1:5])
            for i, ch in enumerate(line.split(" ", 5)[5]):
                rows = glyphs[ord(ch) - 32 if 32 <= ord(ch) < 127 else ord("?") - 32]
                for r in range(7):
                    for b in range(5):
                        if rows[r] & (16 >> b):
                            box(x + (i * 6 + b) * scale, y + r * scale, scale, scale, c & 0xffff)
        elif kind == "block":
            x, y, w, h, key, pixels = line.split(" ")[1:7]
            x, y, w, h, key = int(x), int(y), int(w), int(h), int(key)
            for r in range(h):
                for q in range(w):
                    p = int(pixels[(r * w + q) * 4:][:4], 16)
                    if p != key and 0 <= x + q < W and 0 <= y + r < H:
                        page[y + r][x + q] = p
        elif kind == "box":
            x, y, w, h, c = map(int, line.split(" ")[1:6])
            box(x, y, w, h, c & 0xffff)
        elif kind == "line":
            x0, y0, x1, y1, pen, c = map(int, line.split(" ")[1:7])
            back, dx, dy = (pen - 1) >> 1, abs(x1 - x0), -abs(y1 - y0)
            sx, sy, error = 1 if x0 < x1 else -1, 1 if y0 < y1 else -1, dx + dy
            while True:
                box(x0 - back, y0 - back, pen, pen, c & 0xffff)
                if (x0, y0) == (x1, y1):
                    break
                twice = error * 2
                if twice >= dy:
                    error += dy
                    x0 += sx
                if twice <= dx:
                    error += dx
                    y0 += sy
    return page


def main(src, dst, paint_unit):
    page = draw(open(src), font(paint_unit))
    im = Image.new("RGB", (W, H))
    im.putdata([rgb(c) for row in page for c in row])
    im.resize((W * 2, H * 2), Image.NEAREST).save(dst)


if __name__ == "__main__":
    main(*sys.argv[1:4])
