#!/usr/bin/env python3
"""Build this repository's synth engines into open-field packs for the OP-1 Field (OS 1.7.3).

    python build.py fetch            # check out open-field and open-xy at the pinned commits, get the toolchain
    python build.py build [names]    # build every engine (or the named ones) into out/<name>.pack
    python build.py smoke            # build open-field's own example engine `pluck`, to prove the toolchain
    python build.py test [names]     # compile each engine for the PC and run its tests (needs g++ with -m32)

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


def port_of(name):
    """The engine's port.json: the folders laid beside open-field's headers, and the PC tests' extra sources."""
    path = os.path.join(ROOT, name, "port.json")
    return json.load(open(path)) if os.path.exists(path) else {}


def overlay(name, where):
    """Lay the engine's include folders into `where` (open-field's module/, the one folder its build includes), the
    first folder winning, as an include path searches. Answers the files laid, to be taken away after the build."""
    laid = []
    for folder in port_of(name).get("include", []):
        top = os.path.join(OF, name, folder)
        for base, _, files in os.walk(top):
            for f in files:
                rel = os.path.relpath(os.path.join(base, f), top)
                dst = os.path.join(where, rel)
                if os.path.exists(dst):
                    continue
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                shutil.copy(os.path.join(base, f), dst)
                laid.append(dst)
    return laid


def pack(recipe, out, build_dir):
    run([sys.executable, "-I", "tools/pack_build.py", "build3", "--recipe", recipe,
         "--profile", PINS["profile"], "--out", out, "--build-dir", build_dir], OF)


def build(names):
    os.makedirs(OUT, exist_ok=True)
    opxy = os.path.join(OF, "module", "opxy")           # so that <opxy/...> finds the SDK headers kept in common/
    shutil.rmtree(opxy, ignore_errors=True)
    shutil.copytree(os.path.join(ROOT, "common", "opxy"), opxy)
    names = names or engines()
    for name in names:
        src, dst = os.path.join(ROOT, name), os.path.join(OF, name)
        shutil.rmtree(dst, ignore_errors=True)
        shutil.copytree(src, dst, ignore=shutil.ignore_patterns("tests", "*.md"))
        for f in ("port.h", "screen.h", "clawd.h", "scene_tables.h", "fx.h", "fxcore.h"):
            shutil.copy(os.path.join(ROOT, "common", f), dst)
        recipe = f"{name}/recipe.json"
        card = json.load(open(os.path.join(src, "recipe.json")))["sources"][-1]
        run([sys.executable, "-I", "tools/pack_build.py", "card", "--recipe", recipe, "--out", card + ".new"], OF)
        os.replace(os.path.join(OF, card + ".new"), os.path.join(OF, card))
        target = os.path.join(OUT, name + ".pack")
        if os.path.exists(target):
            os.remove(target)
        laid = overlay(name, os.path.join(OF, "module"))
        try:
            pack(recipe, target, f"build-{name}")
        finally:
            for f in laid:
                os.remove(f)
        print(f"built {target}: {os.path.getsize(target)} bytes", flush=True)


def smoke():
    os.makedirs(OUT, exist_ok=True)
    target = os.path.join(OUT, "pluck-smoke.pack")
    if os.path.exists(target):
        os.remove(target)
    pack("examples/pluck/recipe.json", target, "build-smoke")
    print(f"built {target}: {os.path.getsize(target)} bytes")


def test(names):
    """Each engine's tests/test_<name>.cpp, built for the PC against open-field's headers: WAVs and pages in out/test."""
    if not os.path.isdir(OF):
        checkout(PINS["open_field"]["repository"], PINS["open_field"]["commit"], OF)
    where = os.path.join(OUT, "test")
    os.makedirs(where, exist_ok=True)
    failed = []
    for name in names or engines():
        source = os.path.join(ROOT, name, "tests", f"test_{name}.cpp")
        if not os.path.exists(source):
            continue
        exe = os.path.join(where, f"test_{name}")
        # The unit's compiler has 32-bit words as `long`; a PC's as `int`. Compile once the unit's way to catch a mix-up.
        port = port_of(name)
        incs = ["-I" + os.path.join(OF, "module"), "-I" + os.path.join(ROOT, "common")] + \
               ["-I" + os.path.join(ROOT, name, f) for f in port.get("include", []) if "freestanding" not in f]
        extra = [os.path.join(ROOT, name, f) for f in port.get("host_sources", [])]
        run(["g++", "-m32", "-std=gnu++11", "-ffreestanding", "-fsyntax-only", "-w", "-DOP1F_HOST", "-D__INT32_TYPE__=long int", "-D__UINT32_TYPE__=long unsigned int",
             *incs, os.path.join(ROOT, name, f"{name}.cpp")])
        run(["g++", "-m32", "-std=gnu++11", "-O2", "-Wall", "-DOP1F_HOST", *incs, source, *extra, "-o", exe])
        if subprocess.run([exe, where]).returncode:
            failed.append(name)
        for page in sorted(os.listdir(where)):
            if page.startswith(name) and page.endswith(".page"):
                base = os.path.join(where, page[:-5])
                try:
                    subprocess.run([sys.executable, os.path.join(ROOT, "common", "host", "preview.py"), base + ".page", base + ".png",
                                    os.path.join(OF, "module", "build_r6b_paint.cpp")], check=True)
                except Exception as e:
                    print("no preview:", e)
    if failed:
        sys.exit("tests failed: " + ", ".join(failed))


if __name__ == "__main__":
    cmd, rest = (sys.argv[1], sys.argv[2:]) if len(sys.argv) > 1 else ("build", [])
    {"fetch": lambda: fetch(), "build": lambda: build(rest), "smoke": lambda: smoke(), "test": lambda: test(rest)}[cmd]()
