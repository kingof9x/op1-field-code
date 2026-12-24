#!/usr/bin/env python3
"""Writes common/scene_tables.h: the distances and angles the blot and 808 bass screens need, so the unit does no
square roots or arctangents.   python3 common/tools/make_scene_tables.py > common/scene_tables.h"""
import math


def rows(name, kind, data, about):
    print(f"// {about}")
    print(f"static const {kind} {name}[{len(data)}][{len(data[0])}] = {{")
    for r in data:
        print("    {" + ", ".join(str(v) for v in r) + "},")
    print("};")


print("// Made by common/tools/make_scene_tables.py: do not edit. Half pictures, mirrored left to right.")
print("#pragma once\n")
# blot: 24 columns out from the fold by 17 rows, a cell 6 x 8 pixels, the middle 62 pixels down
angle, far = [], []
for r in range(17):
    a, f = [], []
    for c in range(24):
        dx, dy = 3 + 6 * c, (r * 8 + 4 - 62) * 1.25
        a.append(min(63, int((math.atan2(dy, dx) / math.pi + .5) * 64)))
        f.append(min(255, round(math.hypot(dx * .62, dy))))
    angle.append(a)
    far.append(f)
rows("INK_ANGLE", "unsigned char", angle, "the blot: the angle of each cell from straight up (0) to straight down (63)")
rows("INK_FAR", "unsigned char", far, "and how far it is from the middle, in pixels")
# 808 bass: 39 columns out from the middle by 11 rows, the floor seen at a slant
rows("FLOOR_FAR", "unsigned short", [[round(math.hypot(3 + 6 * c, (70 + r * 8 + 4 - 134) * 3.4)) for c in range(39)] for r in range(11)],
     "the floor round the speaker: how far each cell is from its middle")
