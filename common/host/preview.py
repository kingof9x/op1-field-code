#!/usr/bin/env python3
"""Draw a page recorded by common/host/host.h (box/line/text lines) as a PNG, at 2x."""
import sys
from PIL import Image, ImageDraw, ImageFont

def rgb(c):
    c &= 0xffff
    return ((c >> 11) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31)

def main(src, dst, scale=2):
    im = Image.new("RGB", (480 * scale, 224 * scale), (0, 0, 0))
    d = ImageDraw.Draw(im)
    for line in open(src):
        p = line.rstrip("\n").split(" ", 5 if line.startswith("text") else 99)
        if p[0] == "box":
            x, y, w, h, c = map(int, p[1:6])
            d.rectangle([x * scale, y * scale, (x + w) * scale - 1, (y + h) * scale - 1], fill=rgb(c))
        elif p[0] == "line":
            x0, y0, x1, y1, w, c = map(int, p[1:7])
            d.line([x0 * scale, y0 * scale, x1 * scale, y1 * scale], fill=rgb(c), width=max(1, w * scale))
        elif p[0] == "text":
            x, y, s, c = map(int, p[1:5])
            font = ImageFont.load_default(size=9 * s * scale)
            d.text((x * scale, y * scale - s * scale), p[5], fill=rgb(c), font=font)
    im.save(dst)

if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
