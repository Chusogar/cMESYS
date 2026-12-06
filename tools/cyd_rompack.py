#!/usr/bin/env python3
"""cyd_rompack.py - a CYD firmware image with ROMs inside (no microSD needed).

    cyd_rompack.py [--stored] <game>_..._full.bin <out.bin> rom1.zip [rom2.zip ...]

Takes a full image built with ROMS=external (bootloader at 0x1000, partition
table at 0x8000, app at 0x10000), keeps the bootloader and the app, writes a
new partition table (nvs, phy_init, factory sized to the app, "rompack" with
the files, "arccache" with the rest of the 4 MB) and the ROM pack (the files:
MAME's .zips; see main/rom/romfs_sd.c). --stored writes the .zips again
without compression: larger, but no 32 KB inflate window on the heap (the
arcades of drivers/arcades, which take the heap before their ROMs). Flash it at 0x0.
"""
import hashlib, io, os, struct, sys, zipfile

FLASH = 0x400000


def app_size(img, at):
    """The ESP32 app image at `at`: header, segments, checksum, SHA-256."""
    assert img[at] == 0xE9, "no app image at 0x%x" % at
    nseg = img[at + 1]
    p = at + 24
    for _ in range(nseg):
        _, ln = struct.unpack_from("<II", img, p)
        p += 8 + ln
    p += 1                              # checksum byte, padded to 16
    p = (p - at + 15) // 16 * 16 + at
    if img[at + 23]:                    # hash appended
        p += 32
    return p - at


def stored(path, store):
    """A .zip again without compression: the CYD reads it as it is, with no
    32 KB inflate window (its heap is short once a game has started)."""
    if not store or not path.lower().endswith(".zip"):
        return open(path, "rb").read()
    o = io.BytesIO()
    with zipfile.ZipFile(path) as zi, zipfile.ZipFile(o, "w", zipfile.ZIP_STORED) as zo:
        for i in zi.infolist():
            if not i.is_dir():
                zo.writestr(i.filename, zi.read(i), zipfile.ZIP_STORED)
    return o.getvalue()


def entry(name, ptype, sub, off, size):
    return struct.pack("<2sBBII16sI", b"\xaa\x50", ptype, sub, off, size, name.encode(), 0)


def main():
    args = sys.argv[1:]
    store = "--stored" in args
    args = [a for a in args if a != "--stored"]
    src, out, files = args[0], args[1], args[2:]
    img = open(src, "rb").read()
    boot = img[0x1000:0x8000]
    asz = app_size(img, 0x10000)
    app = img[0x10000:0x10000 + asz]
    # the pack
    names = [os.path.basename(f) for f in files]
    head = 8 + 64 * len(files)
    data, ents, at = b"", b"", (head + 15) // 16 * 16
    for f, n in zip(files, names):
        b = stored(f, store)
        assert len(n.encode()) < 56, n
        ents += struct.pack("<56sII", n.encode(), at, len(b))
        data += b + b"\0" * ((-len(b)) % 16)
        at += len(b) + (-len(b)) % 16
    pack = b"CMPK" + struct.pack("<I", len(files)) + ents
    pack += b"\0" * ((head + 15) // 16 * 16 - len(pack)) + data
    al = lambda v, a: (v + a - 1) // a * a
    app_part = al(asz, 0x10000)
    pack_off = 0x10000 + app_part
    pack_size = al(len(pack), 0x10000)
    cache_off = pack_off + pack_size
    if cache_off >= FLASH:
        sys.exit("does not fit: app %u + pack %u bytes" % (asz, len(pack)))
    table = entry("nvs", 1, 2, 0x9000, 0x6000) + entry("phy_init", 1, 1, 0xF000, 0x1000)
    table += entry("factory", 0, 0, 0x10000, app_part)
    table += entry("rompack", 1, 0x40, pack_off, pack_size)
    table += entry("arccache", 1, 0x40, cache_off, FLASH - cache_off)
    table += b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(table).digest()
    table += b"\xff" * (0xC00 - len(table))
    o = bytearray(b"\xff" * (pack_off + len(pack)))
    o[0x1000:0x1000 + len(boot)] = boot
    o[0x8000:0x8000 + len(table)] = table
    o[0x10000:0x10000 + asz] = app
    o[pack_off:pack_off + len(pack)] = pack
    open(out, "wb").write(bytes(o))
    print("%s: app %u KB, ROMs %u KB (%s), %u KB left for the ROM cache"
          % (out, asz // 1024, len(pack) // 1024, " ".join(names), (FLASH - cache_off) // 1024))


if __name__ == "__main__":
    main()
