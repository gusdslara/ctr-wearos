#!/usr/bin/env python3
"""Compiles the game with 32-bit pointers for a 64-bit CPU (docs/MEMORY_MODEL.md, "64-bit builds").

    ptr32_cc.py --clang CLANG --target TRIPLE --src REPO --work DIR --out OBJ [--main FILE] [--checked] [-- CFLAGS...]

CLANG must be 21 or newer (NDK 29): older ones ignore __ptr32 outside x86. Steps:
  1. ptr32_source.py   copy of game/ and include/ with `*__ptr32` pointers
  2. clang             main.c (unity build) -> unoptimized LLVM IR
  3. ptr32_ir.py       `__ptr32` pointers -> 32-bit integers
  4. clang -O2         -> assembly
  5. ptr32_asm.py      addresses in static data -> self-relative + table
  6. clang             -> object
"""
import argparse
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    argv = sys.argv[1:]
    cflags = []
    if "--" in argv:
        i = argv.index("--")
        argv, cflags = argv[:i], argv[i + 1:]
    ap = argparse.ArgumentParser()
    for name in ("clang", "target", "src", "work", "out"):
        ap.add_argument("--" + name, required=True)
    ap.add_argument("--main", help="unity file to compile (default: main.c of the repository)")
    ap.add_argument("--checked", action="store_true", help="abort when a pointer does not fit in 32 bits (tests)")
    a = ap.parse_args(argv)

    gen = os.path.join(a.work, "src")
    os.makedirs(gen, exist_ok=True)

    def path(name):
        return os.path.join(a.work, name)

    def run(*cmd):
        r = subprocess.run(cmd)
        if r.returncode:
            sys.exit(r.returncode)

    def tool(name, *args):
        run(sys.executable, os.path.join(HERE, name), *args)

    base = [a.clang, f"--target={a.target}"]
    codegen = ["-O2", "-fPIC", "-fvisibility=hidden", "-fno-strict-aliasing", "-gline-tables-only"]
    tool("ptr32_source.py", a.src, gen)
    main_c = os.path.join(gen, "main.c")
    with open(os.path.join(a.src, "main.c"), encoding="utf-8") as f, open(main_c, "w", encoding="utf-8") as g:
        g.write(f.read())
    unit = a.main or main_c
    run(*base, *codegen, "-fms-extensions", "-Xclang", "-disable-llvm-passes", "-S", "-emit-llvm",
        "-Werror=implicit-function-declaration", "-Werror=int-conversion",
        f"-I{gen}/include", f"-I{gen}", f"-I{a.src}", *cflags, unit, "-o", path("game.ll"))
    tool("ptr32_ir.py", *(["--checked"] if a.checked else []), path("game.ll"), path("game32.ll"))
    run(*base, *codegen, "-Wno-override-module", "-S", path("game32.ll"), "-o", path("game32.s"))
    tool("ptr32_asm.py", path("game32.s"), path("game32r.s"))
    run(*base, "-c", path("game32r.s"), "-o", a.out)
    for name in ("game.ll", "game32.ll", "game32.s", "game32r.s"):
        if not os.environ.get("PTR32_KEEP"):
            os.remove(path(name))


if __name__ == "__main__":
    main()
