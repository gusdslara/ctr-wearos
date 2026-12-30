#!/usr/bin/env python3
"""Tests of the 64-bit build on a Linux x86_64 PC, without a disc.

    run.py --ndk NDK_29 [--work DIR] [--skip-build] [--arm64 QEMU]

1. Low memory and pointer relocation (lowmem_test.c).
2. The whole game, headless, on synthetic game files: the 32-bit build (reference) and the 64-bit one
   load the same levels with the same clock. The GPU log, the sound and every memory region of the
   game must match, frame by frame, pointers included (compare.py). The 64-bit build also stops at
   any pointer that does not fit in 32 bits.

When a scenario differs, first link the 32-bit build at another address (ld.lld --image-base) and compare
it with itself: if that differs too, the synthetic files are missing something and the game is reading
whatever follows in memory.

--arm64 also run the arm64 build with qemu-aarch64. The 32-bit reference needs gcc-multilib or
CTR_M32_ROOT, see build_harness.sh.
"""
import argparse
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))

DRIVE = ["500-1500:6", "600-630:80", "700-715:79", "760-764:225", "800-830:80", "900-903:25", "1000-1003:25", "1200-1240:79"]
START = ["%d-%d:40" % (i, i + 3) for i in range(400, 3000, 90)]

# name, "level,mode bits" to boot into (None: the normal start), frames, scripted keys (SDL scancodes:
# 6 = C accelerates, 79/80 steer, 225 = shift jumps, 25 = V uses the item, 40 = Return is START)
SCENARIOS = [
    ("start, intro and next level", None, 2400, []),
    ("start with START pressed", None, 2400, START),
    ("main menu", "39,0", 1500, START),
    ("arcade race on Crash Cove", "3,400000", 1500, DRIVE),
    ("race on Dingo Canyon", "0,400000", 1500, DRIVE),
    ("battle on Nitro Court", "18,20", 1500, DRIVE),
    ("adventure hub", "25,0", 1500, DRIVE),
]


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--ndk", required=True)
    p.add_argument("--work", default="/tmp/ctr-ptr32-test")
    p.add_argument("--skip-build", action="store_true")
    p.add_argument("--arm64", metavar="QEMU")
    a = p.parse_args()
    work = os.path.abspath(a.work)
    os.makedirs(work, exist_ok=True)
    archs = ["i686", "x86_64"] + (["aarch64"] if a.arm64 else [])
    runner = {"aarch64": [os.path.abspath(a.arm64)] if a.arm64 else []}
    bin_dir = os.path.join(a.ndk, "toolchains/llvm/prebuilt/linux-x86_64/bin")
    repo = os.path.join(HERE, "../..")
    failures = []

    for arch in archs[1:]:
        test = os.path.join(work, "lowmem-" + arch)
        subprocess.run([os.path.join(bin_dir, "clang"), f"--target={arch}-linux-android21", "-static", "-O2", "-Wall", "-Werror",
                        "-Wl,--gc-sections", "-I" + os.path.join(repo, "include"), os.path.join(HERE, "lowmem_test.c"),
                        os.path.join(repo, "platform/native_lowmem.c"), os.path.join(repo, "platform/native_ptr32.c"), "-o", test], check=True)
        if subprocess.run(runner.get(arch, []) + [test]).returncode:
            failures.append("lowmem " + arch)

    if not a.skip_build:
        subprocess.run([os.path.join(HERE, "build_harness.sh"), a.ndk, work] + archs, check=True)
    data = os.path.join(work, "data")
    subprocess.run([sys.executable, os.path.join(HERE, "make_game_files.py"), data], check=True)

    for name, level, frames, keys in SCENARIOS:
        env = {k: v for k, v in os.environ.items() if not k.startswith("HARNESS_")}
        if level:
            env["HARNESS_LEVEL"] = level
        outs = {}
        for arch in archs:
            out = outs[arch] = os.path.join(work, "out-" + arch)
            shutil.rmtree(out, ignore_errors=True)
            os.makedirs(out)
            with open(os.path.join(out, "out.txt"), "w") as log:
                r = subprocess.run(runner.get(arch, []) + [os.path.join(work, "game-" + arch), data, out, str(frames), "100"] + keys,
                                   env=env, stdout=log, stderr=log, timeout=600)
            if r.returncode:
                failures.append(f"{name}: {arch} ended with {r.returncode}, see {out}/out.txt")
        for arch in archs[1:]:
            print(f"{name}, {arch}: ", end="", flush=True)
            if subprocess.run([sys.executable, os.path.join(HERE, "compare.py"), os.path.join(work, "game-i686"), outs["i686"],
                               os.path.join(work, "game-" + arch), outs[arch], os.path.join(bin_dir, "llvm-nm")]).returncode:
                failures.append(f"{name}: {arch} differs from the 32-bit build")
    print("\n".join(["FAILED"] + failures) if failures else "all ptr32 checks passed")
    sys.exit(bool(failures))


if __name__ == "__main__":
    main()
