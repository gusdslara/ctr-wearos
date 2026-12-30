#!/usr/bin/env python3
"""Synthetic game files with the shape of the real ones and no game data: enough for the game to pass
its asset check, boot, load its first level and draw. Writes OUT/assets/...

    make_game_files.py OUT_DIR
"""
import os
import random
import re
import struct
import sys

SECTOR = 2048
rnd = random.Random(926)

ENTRIES = 0x260
MODELS = 0xE2  # one of every kind (gGT->modelPtr)
VISMEM = 0x190  # offsetof(struct Level, visMem)


def u32(*v):
    return struct.pack("<%dI" % len(v), *[x & 0xFFFFFFFF for x in v])


def dram(payload, pointers=()):
    """DRAM file: offset of the pointer map, payload, map (bytes, offsets of the pointers)."""
    payload = payload.ljust(-(-len(payload) // 4) * 4, b"\0")
    return u32(len(payload)) + payload + u32(4 * len(pointers), *pointers)


def tim(x, y, w, h):
    pixels = bytes(rnd.getrandbits(8) for _ in range(w * h * 2))
    return u32(0x10, 2, 12 + len(pixels)) + struct.pack("<4h", x, y, w, h) + pixels


def tims(*images):
    out = u32(0x20)
    for t in images:
        out += u32(len(t)) + t
    return out + u32(0)


def language(count=700):
    text = b""
    offsets = []
    for i in range(count):
        offsets.append(8 + len(text))
        text += b"STRING %d\0" % i
    text = text.ljust(-(-len(text) // 4) * 4, b"\0")
    return u32(count, 8 + len(text)) + text + u32(*offsets)


class Blob:
    """A DRAM payload whose pointers are written as labels."""

    def __init__(self):
        self.data = bytearray()
        self.labels = {}
        self.fixups = {}

    def here(self, name):
        self.data += bytes(-len(self.data) % 4)
        self.labels[name] = len(self.data)

    def add(self, name, *fields):
        """struct made of ints (u32), labels (pointers) and bytes"""
        self.here(name)
        for f in fields:
            if isinstance(f, str):
                self.fixups[len(self.data)] = f
                self.data += bytes(4)
            else:
                self.data += u32(f) if isinstance(f, int) else f

    def file(self):
        for at, name in self.fixups.items():
            struct.pack_into("<I", self.data, at, self.labels[name])
        return dram(bytes(self.data), sorted(self.fixups))


CHARACTERS = ["crash", "cortex", "tiny", "coco", "ngin", "dingo", "polar", "pura"]


def h(*v):
    return struct.pack("<%dh" % len(v), *v)


# origin, 16 bytes, offset of the vertices, 12 vertices: a box twisted into one strip
FRAME = h(-128, 0, -128, 0) + bytes(16) + u32(0x1C) + bytes(
    [0, 0, 0, 255, 0, 0, 0, 0, 255, 255, 0, 255, 0, 255, 255, 255, 255, 255, 0, 255, 0, 255, 255, 0, 0, 0, 0, 255, 0, 0, 255, 255, 255, 255, 0, 255])


def model(b, name, number=-1):
    """a model with one LOD, 16 animations of 30 equal frames, and one strip of triangles"""
    b.add(name, name.encode().ljust(16, b"\0"), h(number, 1), name + "_hi")
    b.add(name + "_hi", (name + "_hi").encode().ljust(16, b"\0"), 0, h(0x7FFF, 0), h(4096, 4096, 4096, 0),
          name + "_cmd", name + "_frame", name + "_cmd", "colors", 0, 16, "anims", 0)
    if "anims" not in b.labels:
        b.add("anims", *["anim"] * 16)
        b.add("anim", b"idle".ljust(16, b"\0"), h(30, 64), 0, *[FRAME] * 31)
        b.add("colors", 0x0000C0, 0x00C000, 0xC00000, 0x00C0C0)
    # Colors used, then per vertex: 0x80 starts a strip, slot of the vertex, color. Texture 0 is none.
    b.add(name + "_cmd", 4, *[(0x80000000 if i == 0 else 0) | (i + 1) << 16 | (i % 4) << 9 for i in range(12)], 0xFFFFFFFF)
    b.add(name + "_frame", FRAME)


def icons(b):
    """every global icon and icon group, plus the ones looked up by name"""
    names = ["lightredoff", "lightredon", "lightgreenoff", "lightgreenon"]
    groups = ["circle", "clod", "dustpuff", "smokering", "sparkle"]
    pad = lambda name: name.encode().ljust(16, b"\0")
    b.add("icons", 0x88, "icon0", 0x11, "groups")
    for i in range(0x88):
        u, v = i % 16 * 8, i // 16 * 8
        texture = bytes([u, v, 0, 0, u + 8, v, 8, 0, u, v + 8, u + 8, v + 8])
        b.add("icon%d" % i, pad(names[i] if i < 4 else "icon%d" % i), i, texture)
    b.add("iconend", bytes(32))
    b.add("groups", *["group%d" % i for i in range(0x11)])
    for i in range(0x11):
        b.add("group%d" % i, pad(groups[i - 1] if 1 <= i <= len(groups) else "group%d" % i), h(i, 32),
              *["icon%d" % ((i * 7 + k) % 0x88) for k in range(32)])


def racer(name):
    b = Blob()
    model(b, name)
    return b.file()


def pack():
    """MPK: icons, then the drivers' models"""
    b = Blob()
    b.add("mpk", "icons", *CHARACTERS, 0)
    icons(b)
    for c in CHARACTERS:
        model(b, c)
    return b.file()


def track():
    """A flat square of 16 x 16 quadblocks, two BSP leaves, four checkpoints. No scenery."""
    n, step = 16, 1024
    half = n * step // 2
    side = 2 * n + 1
    b = Blob()
    level = [0] * (0x1F4 // 4)
    level[8 // 4] = "animtex"
    level[0x3C // 4], level[0x40 // 4] = "icons", "icon0"
    level[0x14 // 4], level[0x18 // 4] = MODELS, "models"
    level[0x188 // 4] = "nav"
    level[0x18C // 4] = 0x40
    level[0] = "mesh"
    level[0x1C // 4] = level[0x20 // 4] = "empty"
    level[0x28 // 4] = level[0x170 // 4] = "empty"
    for i in range(8):
        level[(0x6C + 12 * i) // 4] = h(256 * i - 900, 64)
        level[(0x70 + 12 * i) // 4] = h(-600, 0)
        level[(0x74 + 12 * i) // 4] = h(0, 0)
    level[0x134 // 4] = "spawn1"
    level[0x138 // 4], level[0x13C // 4] = 16, "places"
    level[0x140 // 4], level[0x144 // 4] = 16, "places"
    level[0x148 // 4], level[0x14C // 4] = 4, "nodes"
    level[VISMEM // 4] = "vismem"
    b.add("level", *level)
    b.add("empty", bytes(256))
    icons(b)
    b.add("models", *["model%d" % i for i in range(MODELS)], 0)
    for i in range(MODELS):
        model(b, "model%d" % i, i)
    b.add("animtex", "animtex")  # an empty list points to itself
    b.add("nav", "empty", "empty", "empty")
    b.add("spawn1", 7, *["spawnpos"] * 7)
    b.add("spawnpos", *[h(100 * (i % 32), 300, 200, 0) for i in range(1500)])  # also the path of the menu camera
    b.add("places", *[32, "place"] * 16)
    b.add("place", bytes(12000))  # also camera paths of the cutscenes
    b.add("mesh", n * n, side * side, 0, "quads", "verts", 0, "bsp", 3)
    b.here("verts")
    for z in range(side):
        for x in range(side):
            b.data += h(x * step // 2 - half, 0, z * step // 2 - half, 0) + bytes([90 + 5 * x, 120, 60 + 5 * z, 0, 80, 100, 120, 0])

    def box(z0, z1):
        return h(-half, -64, z0, half, 64, z1)

    leaf = 0x4000
    b.add("bsp", h(0, 0), box(-half, half), h(0, 0, 4096, 0), h(leaf | 1, leaf | 2, 0, 0))
    for i in (1, 2):
        b.add("leaf%d" % i, h(1, i), box(-half if i == 1 else 0, 0 if i == 1 else half), 0, "empty", n * n // 2, "quads" if i == 1 else "quads2")
    b.add("tex", bytes([0, 0, 0, 0, 63, 0, 8, 0, 0, 63, 63, 63]) * 4)  # one texture per distance
    b.add("pvs", "ones", "ones", "empty", "ones")
    b.add("ones", b"\xff" * 256)
    b.here("quads")
    for q in range(n * n):
        if q == n * n // 2:
            b.here("quads2")
        x, z = 2 * (q % n), 2 * (q // n)
        v = z * side + x
        corners = [v, v + 2, v + 2 * side, v + 2 * side + 2, v + 1, v + side, v + side + 1, v + side + 2, v + 2 * side + 1]
        x0, z0 = q % n * step - half, q // n * step - half
        b.add("q%d" % q, struct.pack("<9HH", *corners, 0x3000), 0, 0, "tex", "tex", "tex", "tex", h(x0, 0, z0, x0 + step, 0, z0 + step),
              bytes([0, 0, 0, 0x7F]), h(q), bytes([(2 if z0 >= 0 else 0) + (x0 >= 0), 18]), "tex", "pvs", h(*[4096] * 10))
        assert len(b.data) - b.labels["q%d" % q] == 0x5C
    b.add("nodes", *[h(x, 0, z, dist) + bytes([(i + 1) % 4, 255, (i + 3) % 4, 255])
                     for i, (x, z, dist) in enumerate([(-4000, -4000, 2000), (4000, -4000, 1500), (4000, 4000, 1000), (-4000, 4000, 500)])])
    b.add("vismem", *["vis%d" % i for i in range(36)])
    for i in range(36):
        b.add("vis%d" % i, bytes(64))
    return b.file()


def bigfile():
    level = dram(bytes(0x4000))
    entries = [level] * ENTRIES
    entries[index("BI_ARCADETRACKS"):index("BI_ADVENTUREHUB")] = [track()] * (index("BI_ADVENTUREHUB") - index("BI_ARCADETRACKS"))
    entries[index("BI_NDBOX"):index("BI_NDBOX") + 2] = [track()] * 2
    entries[index("BI_MAINMENUFILE"):index("BI_MAINMENUFILE") + 6] = [track()] * 6
    # Hubs and cutscenes: textures, level without a map (-1), pointer map in a file of its own.
    whole = track()
    size = struct.unpack_from("<I", whole)[0]
    parts = [b"\0" * 64, u32(-1) + whole[4:4 + size], whole[4 + size:]]
    for name, count in (("BI_ADVENTUREHUB", 5), ("BI_CUTSCENES_INTRO", 9), ("BI_CREDITS", 20)):
        entries[index(name):index(name) + 3 * count] = parts * count
    drivers = [racer(c) for c in CHARACTERS]
    for name in ("BI_RACERMODELHI", "BI_RACERMODELMED", "BI_RACERMODELLOW"):
        entries[index(name):index(name) + len(drivers)] = drivers
    for name, count in (("BI_1PARCADEPACK", 48), ("BI_2PARCADEPACK", 8), ("BI_4PARCADEPACK", 16)):
        entries[index(name):index(name) + count] = [pack()] * count
    entries[0x1FD] = tim(0, 0, 512, 216)       # "SCEA presents"
    entries[0x1FE] = tim(0, 0, 512, 216)
    entries[0x102] = tims(tim(512, 0, 128, 256), tim(640, 256, 64, 128), tim(960, 0, 64, 64))
    lang = index("BI_LANGUAGEFILE")
    for i in range(lang, lang + 8):
        entries[i] = language()
    header_sectors = 8
    table, body = [], b""
    where = {}
    for e in entries:
        if id(e) not in where:
            where[id(e)] = header_sectors + len(body) // SECTOR
            body += e.ljust(-(-len(e) // SECTOR) * SECTOR, b"\0")
        table += [where[id(e)], len(e)]
    head = u32(0, ENTRIES) + u32(*table)
    return head.ljust(header_sectors * SECTOR, b"\0") + body


def index(name):
    """value of a BI_* constant, read from the header so it cannot drift"""
    repo = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
    values = {}
    for line in open(os.path.join(repo, "include/namespace_Load.h"), encoding="utf-8"):
        m = re.match(r"\s*(BI_\w+) = ([^,]+),?\s*(?://.*)?$", line)
        if m:
            values[m.group(1)] = eval(m.group(2), {"__builtins__": {}}, values)
    return values[name]


def howl(songs=40, banks=80):
    """KART.HWL: header, tables, then one-sector banks and songs with nothing to play."""
    spu, other, engine = 32, 32, 16
    tables = bytes(4 * spu) + bytes(8 * other) + bytes(8 * engine)
    size = len(tables) + 2 * banks + 2 * songs
    first = -(-(0x28 + size) // SECTOR)
    offsets = struct.pack("<%dH" % (banks + songs), *([first] * banks + [first + 1] * songs))
    head = b"HOWL" + u32(0x80, 0, 0, spu, other, engine, banks, songs, size)
    out = (head + tables + offsets).ljust(first * SECTOR, b"\0")
    out += bytes(SECTOR)  # bank with no samples
    # CseqHeader (8), one song offset, then the song: no sequences
    # and a tempo, because the intro waits for the song to reach a point
    out += (u32(SECTOR) + bytes([0, 0]) + struct.pack("<3H2B2h", 1, 0, 0, 0, 0, 120, 480)).ljust(SECTOR, b"\0")
    return out + bytes(4 * SECTOR)


def main():
    out = os.path.join(sys.argv[1], "assets")
    files = {
        "BIGFILE.BIG": bigfile(),
        "SOUNDS/KART.HWL": howl(),
        "TEST.STR": bytes(SECTOR * 4),
        # "XINF", version 102, 3 types, no tracks
        "XA/ENG.XNF": (b"XINF" + u32(102, 3)).ljust(SECTOR, b"\0"),
    }
    for name, data in files.items():
        path = os.path.join(out, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)


if __name__ == "__main__":
    main()
