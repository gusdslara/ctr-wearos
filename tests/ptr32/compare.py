#!/usr/bin/env python3
"""Compares what two harness builds did: the GPU log and every memory region of the game.

    compare.py REF_EXE REF_OUT NEW_EXE NEW_OUT NM

The builds put things at different addresses, so a word that differs is accepted only when both values
are the same place: same offset in the same region, the same function/variable in the executables, or both on the game's stack.
"""
import bisect
import os
import re
import struct
import subprocess
import sys


def symbols(nm, exe):
    out = subprocess.run([nm, "-n", exe], capture_output=True, text=True, check=True).stdout
    table = []
    for line in out.splitlines():
        p = line.split()
        if len(p) == 3 and p[1] in "tTdDbBrRwWvV":
            table.append((int(p[0], 16), re.sub(r"\.\d+$", "", p[2])))
    return table


class Dump:
    def __init__(self, path, table):
        with open(path, "rb") as f:
            raw = f.read()
        assert raw[:4] == b"CTRH", path
        n = struct.unpack_from("<I", raw, 4)[0]
        at = 8 + 12 * n
        self.regions = []
        for i in range(n):
            kind, address, size = struct.unpack_from("<4sII", raw, 8 + 12 * i)
            self.regions.append((kind.decode(), address, size, raw[at:at + size]))
            at += size
        assert at == len(raw), path
        self.table = table
        self.starts = [a for a, _ in table]

    def place(self, value):
        """every name of this address"""
        names = set()
        for kind, address, size, _ in self.regions:
            if kind == "STAK" and abs(value - address) < 0x10000:
                names.add((kind, 0))  # frames have other sizes in each build
            if address <= value <= address + size:
                names.add((kind, value - address))
        i = bisect.bisect_right(self.starts, value) - 1
        while i >= 0 and value - self.starts[i] < 0x400000:
            start = self.starts[i]
            while i >= 0 and self.starts[i] == start:
                names.add((self.table[i][1], value - start))
                i -= 1
            break
        return names


def compare(a, b, frame):
    bad = pointers = words = 0
    for (kind, _, size, x), (kind2, _, size2, y) in zip(a.regions, b.regions):
        if (kind, size) != (kind2, size2):
            print(f"frame {frame}: region {kind} has {size} bytes, {kind2} has {size2}")
            return 1, 0, 0
        words += size // 4
        if x == y:
            continue
        for i in range(0, size - size % 4, 4):
            if x[i:i + 4] == y[i:i + 4]:
                continue
            u, v = struct.unpack_from("<I", x, i)[0], struct.unpack_from("<I", y, i)[0]
            if a.place(u) & b.place(v):
                pointers += 1
                continue
            # Memory used again: a 16-bit field written over the low half of an old pointer. Two 32-bit
            # builds at different addresses differ in the same way.
            if (u ^ v) & 0xFFFF == 0 and {k for k, _ in a.place(u | 0x8000)} & {k for k, _ in b.place(v | 0x8000)} & {r[0] for r in a.regions}:
                pointers += 1
                continue
            bad += 1
            if bad <= 20:
                print(f"frame {frame}: {kind}+0x{i:x}: {u:08x} {sorted(a.place(u))[:2]} != {v:08x} {sorted(b.place(v))[:2]}")
    return bad, pointers, words


def main():
    ref_exe, ref, new_exe, new, nm = sys.argv[1:]
    status = 0
    with open(os.path.join(ref, "gpu.log")) as f, open(os.path.join(new, "gpu.log")) as g:
        x, y = f.read().splitlines(), g.read().splitlines()
    if x != y:
        k = next((i for i, (p, q) in enumerate(zip(x, y)) if p != q), min(len(x), len(y)))
        print(f"GPU log differs at line {k + 1} ({len(x)} and {len(y)} lines): {x[k:k + 1]} != {y[k:k + 1]}")
        status = 1
    dumps = sorted(d for d in os.listdir(ref) if d.endswith(".dump"))
    if dumps != sorted(d for d in os.listdir(new) if d.endswith(".dump")) or not dumps:
        print("different or missing memory dumps")
        status = 1
    ta, tb = symbols(nm, ref_exe), symbols(nm, new_exe)
    pointers = words = 0
    for d in dumps:
        if not os.path.exists(os.path.join(new, d)):
            break
        bad, p, w = compare(Dump(os.path.join(ref, d), ta), Dump(os.path.join(new, d), tb), int(d[:5]))
        pointers, words = pointers + p, words + w
        if bad:
            print(f"frame {int(d[:5])}: {bad} different words")
            status = 1
            break
    draws = sum(l.startswith("  draw") for l in x)
    print(f"{'DIFFERENT' if status else 'same'}: {len(x)} GPU log lines ({draws} draws), {len(dumps)} memory dumps, "
          f"{words} words, {pointers} relocated pointers")
    sys.exit(status)


if __name__ == "__main__":
    main()
