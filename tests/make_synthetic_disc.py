#!/usr/bin/env python3
"""Synthetic PlayStation disc images for the tests: no game data involved.

    make_synthetic_disc.py OUT.bin [--boot NAME] [--cooked] [--truncate N] [--file PATH=HOSTFILE ...]
    make_synthetic_disc.py OUT.chd ...       same disc as an uncompressed CHD v5 (what libchdr reads)

The image has one MODE2/2352 data track with an ISO9660 volume, SYSTEM.CNF and any extra file
(PATH uses "/" and goes to its own directory). PATH=HOSTFILE:raw stores 2336-byte raw sectors (XA).
"""
import argparse
import struct

RAW, DATA, XA = 2352, 2048, 2336


def both(v):
    return struct.pack("<I", v) + struct.pack(">I", v)


def record(name, lba, size, is_dir):
    n = len(name)
    length = 33 + n + (1 - n % 2)
    r = bytes([length, 0]) + both(lba) + both(size) + bytes(7) + bytes([2 if is_dir else 0, 0, 0])
    r += struct.pack("<H", 1) + struct.pack(">H", 1) + bytes([n]) + name
    return r.ljust(length, b"\0")


def build(files):
    """files: {"DIR/NAME": (bytes, raw)} -> list of (payload, raw) sectors."""
    dirs = {"": {}}
    for path, item in files.items():
        folder, _, name = path.upper().rpartition("/")
        if folder and folder not in dirs:
            dirs[folder] = {}
            dirs[""].setdefault(folder, None)
        dirs[folder][name] = item

    lba = 18
    dir_lba = {}
    for folder in dirs:
        dir_lba[folder] = lba
        lba += 1
    sectors = {}
    where = {}
    for folder, entries in dirs.items():
        for name, item in entries.items():
            if item is None:
                continue
            data, raw = item
            step = XA if raw else DATA
            count = max(1, -(-len(data) // step))
            where[(folder, name)] = (lba, count * DATA if raw else len(data))
            for i in range(count):
                sectors[lba] = (data[i * step:(i + 1) * step].ljust(step, b"\0"), raw)
                lba += 1

    for folder, entries in dirs.items():
        body = record(b"\0", dir_lba[folder], DATA, True) + record(b"\1", dir_lba[""], DATA, True)
        for name in sorted(entries):
            if entries[name] is None:
                body += record(name.encode(), dir_lba[name], DATA, True)
            else:
                body += record(name.encode() + b";1", *where[(folder, name)], False)
        assert len(body) <= DATA, "directory too large"
        sectors[dir_lba[folder]] = (body.ljust(DATA, b"\0"), False)

    pvd = bytearray(DATA)
    pvd[0:7] = b"\1CD001\1"
    pvd[8:40] = b"PLAYSTATION".ljust(32)
    pvd[40:72] = b"SYNTHETIC".ljust(32)
    pvd[80:88] = both(lba)
    pvd[156:190] = record(b"\0", dir_lba[""], DATA, True)
    sectors[16] = (bytes(pvd), False)
    sectors[17] = ((b"\xffCD001\1").ljust(DATA, b"\0"), False)
    return [sectors.get(i, (bytes(DATA), False)) for i in range(lba)]


def bcd(v):
    return v // 10 << 4 | v % 10


def raw_image(sectors):
    out = bytearray()
    for i, (payload, raw) in enumerate(sectors):
        t = i + 150
        out += b"\0" + b"\xff" * 10 + b"\0" + bytes([bcd(t // 4500), bcd(t // 75 % 60), bcd(t % 75), 2])
        out += payload if raw else bytes([0, 0, 8, 0] * 2) + payload + bytes(280)
    return bytes(out)


def chd_v5(raw, track_type="MODE2_RAW"):
    """Uncompressed CHD v5: 2448-byte units, 8 frames per hunk, CHT2 metadata."""
    unit, per = 2448, 8
    frames = len(raw) // RAW
    hunk = unit * per
    hunks = -(-frames // per)
    header_len, map_off = 124, 124
    meta = (f"TRACK:1 TYPE:{track_type} SUBTYPE:NONE FRAMES:{frames} PREGAP:0 "
            "PGTYPE:MODE1 PGSUB:RW POSTGAP:0\0").encode()
    meta_off = map_off + 4 * hunks
    first = -(-(meta_off + 16 + len(meta)) // hunk)
    header = b"MComprHD" + struct.pack(">II4I", header_len, 5, 0, 0, 0, 0)
    header += struct.pack(">QQQII", frames * unit, map_off, meta_off, hunk, unit) + bytes(60)
    assert len(header) == header_len
    out = bytearray(header)
    out += b"".join(struct.pack(">I", first + i) for i in range(hunks))
    out += b"CHT2" + struct.pack(">I", 1 << 24 | len(meta)) + bytes(8) + meta
    out += bytes(first * hunk - len(out))
    for i in range(frames):
        out += raw[i * RAW:(i + 1) * RAW] + bytes(96)
    out += bytes(first * hunk + hunks * hunk - len(out))
    return bytes(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--boot", default="SCUS_944.26")
    ap.add_argument("--cooked", action="store_true", help="2048-byte ISO")
    ap.add_argument("--truncate", type=int, default=0, help="drop N bytes at the end")
    ap.add_argument("--file", action="append", default=[], metavar="PATH=HOSTFILE[:raw]")
    a = ap.parse_args()

    files = {"SYSTEM.CNF": (f"BOOT = cdrom:\\{a.boot};1\r\nTCB = 4\r\nEVENT = 10\r\n".encode(), False)}
    for spec in a.file:
        path, _, host = spec.partition("=")
        raw = host.endswith(":raw")
        with open(host[:-4] if raw else host, "rb") as f:
            files[path] = (f.read(), raw)
    sectors = build(files)
    if a.cooked:
        image = b"".join(p[:DATA] for p, _ in sectors)
    else:
        image = raw_image(sectors)
        if a.out.lower().endswith(".chd"):
            image = chd_v5(image)
    with open(a.out, "wb") as f:
        f.write(image[:len(image) - a.truncate])


if __name__ == "__main__":
    main()
