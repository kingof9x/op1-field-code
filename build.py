#!/usr/bin/env python3
"""Build this repository's synth engines into open-field packs for the OP-1 Field (OS 1.7.3).

    python build.py fetch            # check out open-field and open-xy at the pinned commits, get the toolchain
    python build.py build [names]    # build every engine (or the named ones) into out/<name>.pack
    python build.py smoke            # build open-field's own example engine `pluck`, to prove the toolchain

The Blackfin toolchain open-field uses comes only for Windows and macOS, so the packs are built by GitHub Actions
on Windows (.github/workflows/build.yml). Standard library only.
"""
import json, os, shutil, subprocess, sys

ROOT = os.path.dirname(os.path.abspath(__file__))
PINS = json.load(open(os.path.join(ROOT, "open-field.json")))
WORK = os.path.join(ROOT, "work")
OF = os.path.join(WORK, "open-field")
OUT = os.path.join(ROOT, "out")


def run(cmd, cwd=None):
    print("+", " ".join(cmd), flush=True)
    subprocess.run(cmd, cwd=cwd, check=True)


def checkout(repo, commit, where):
    if os.path.isdir(os.path.join(where, ".git")):
        return
    os.makedirs(where, exist_ok=True)
    run(["git", "init", "-q"], where)
    run(["git", "fetch", "-q", "--depth", "1", repo, commit], where)
    run(["git", "checkout", "-q", "FETCH_HEAD"], where)


def fetch():
    checkout(PINS["open_field"]["repository"], PINS["open_field"]["commit"], OF)
    xy = os.path.join(OF, "open-xy")
    checkout(PINS["open_xy"]["repository"], PINS["open_xy"]["commit"], xy)
    run([sys.executable, "sdk.py", "toolchain", "fetch"], xy)


def engines():
    return [d for d in sorted(os.listdir(ROOT)) if os.path.isfile(os.path.join(ROOT, d, "recipe.json"))]


def pack(recipe, out, build_dir):
    run([sys.executable, "-I", "tools/pack_build.py", "build3", "--recipe", recipe,
         "--profile", PINS["profile"], "--out", out, "--build-dir", build_dir], OF)


def build(names):
    os.makedirs(OUT, exist_ok=True)
    names = names or engines()
    for name in names:
        src, dst = os.path.join(ROOT, name), os.path.join(OF, name)
        shutil.rmtree(dst, ignore_errors=True)
        shutil.copytree(src, dst, ignore=shutil.ignore_patterns("tests", "*.md", "host"))
        recipe = f"{name}/recipe.json"
        card = json.load(open(os.path.join(src, "recipe.json")))["sources"][-1]
        run([sys.executable, "-I", "tools/pack_build.py", "card", "--recipe", recipe, "--out", card + ".new"], OF)
        os.replace(os.path.join(OF, card + ".new"), os.path.join(OF, card))
        target = os.path.join(OUT, name + ".pack")
        if os.path.exists(target):
            os.remove(target)
        pack(recipe, target, f"build-{name}")
        print(f"built {target}: {os.path.getsize(target)} bytes", flush=True)


def smoke():
    os.makedirs(OUT, exist_ok=True)
    target = os.path.join(OUT, "pluck-smoke.pack")
    if os.path.exists(target):
        os.remove(target)
    pack("examples/pluck/recipe.json", target, "build-smoke")
    print(f"built {target}: {os.path.getsize(target)} bytes")


if __name__ == "__main__":
    cmd, rest = (sys.argv[1], sys.argv[2:]) if len(sys.argv) > 1 else ("build", [])
    {"fetch": lambda: fetch(), "build": lambda: build(rest), "smoke": lambda: smoke()}[cmd]()
