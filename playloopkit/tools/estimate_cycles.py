"""A static, pessimistic estimate of one playloopkit_render call's cycles, from the compiled object.
It is an estimate from the compiled code, not a measurement on the unit.

    python build.py build playloopkit
    python -I playloopkit/tools/estimate_cycles.py

Model (Blackfin, the bf707 the compiler targets):
  - every instruction 1 cycle; a 32-bit multiply (`*=`) 5 cycles in all; 16 x 16 multiplies 1;
  - every load 1 extra cycle (a stall if its result is used at once: assumed always);
  - the sound is made in hardware loops (LSETUP) of 32 frames, four times a block: one family's loop, then the
    shared loop (drive, crush, gain and pan). The two costliest loops are taken for every one of the 128 frames,
    which is more than any voice runs;
  - every instruction outside the loops counted 4 times (as if all ran in each quarter block).
It does not model cache misses or interrupts; the declaration adds headroom for those.
"""
import os
import re
import subprocess
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
OBJ = os.path.join(ROOT, "work", "open-field", "build-playloopkit", "playloopkit.cpp.o")
TOOL = os.path.join(ROOT, "work", "open-field", "open-xy", "local", "toolchain", "bin", "bfin-elf-objdump")


def cost(text):
    c = 1
    if "*=" in text:
        c += 4
    if re.search(r"= *[BW]?\[", text):
        c += 1
    return c


def main():
    dis = subprocess.run([TOOL, "-d", "--no-show-raw-insn", OBJ], capture_output=True, text=True, check=True).stdout
    m = re.search(r"^[0-9a-f]+ <(_?playloopkit_render)>:\n(.*?)(?=^[0-9a-f]+ <|\Z)", dis, re.S | re.M)
    if not m:
        sys.exit("playloopkit_render not found")
    ins = []
    for line in m.group(2).splitlines():
        mm = re.match(r"\s*([0-9a-f]+):\s*(.*)", line)
        if mm:
            ins.append((int(mm.group(1), 16), mm.group(2)))
    calls = [t for _, t in ins if re.search(r"\bCALL\b", t)]
    loops = []
    for _, text in ins:
        mm = re.search(r"LSETUP\(0x([0-9a-f]+) .*?, 0x([0-9a-f]+) ", text)
        if mm:
            loops.append((int(mm.group(1), 16), int(mm.group(2), 16)))
    inside, rows = set(), []
    for a, b in loops:
        body = [(x, t) for x, t in ins if a <= x <= b]
        inside.update(x for x, _ in body)
        rows.append((a, b, len(body), sum(cost(t) for _, t in body)))
    frame = sorted((r[3] for r in rows if r[2] > 4), reverse=True)
    per_frame = sum(frame[:2])
    outside = sum(cost(t) for x, t in ins if x not in inside)
    total = per_frame * 128 + outside * 4
    print("instructions in render: %d, hardware loops: %d, calls: %d" % (len(ins), len(rows), len(calls)))
    for a, b, n, c in rows:
        print("  loop 0x%04x-0x%04x: %3d instructions, ~%d cycles an iteration" % (a, b, n, c))
    print("two costliest frame loops: ~%d cycles a frame -> %d for 128 frames" % (per_frame, per_frame * 128))
    print("outside the loops: ~%d cycles, counted 4 times: %d" % (outside, outside * 4))
    print("estimate for one render (one voice, one block): ~%d cycles" % total)
    print("declared in recipe.json: 40000 (the most a drum engine may declare). Only one family runs a voice, so the real worst case is about the costliest family loop plus the shared loop: lower than this estimate")
    if calls:
        sys.exit("the render makes calls: " + "; ".join(calls))


if __name__ == "__main__":
    main()
