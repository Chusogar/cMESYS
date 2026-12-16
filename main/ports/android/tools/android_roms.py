#!/usr/bin/env python3
"""The ROMs of one machine of the Android port, from roms/<set>/ (unzipped or
the MAME .zip itself), into an APK's assets (never into git). Those missing
are left out: the app looks for them at run time in its roms folder
(Android/data/<app>/files/roms/<set>/, or imported from the menu). The same
files and checks as tools/gen_roms_computers.py, gen_roms_zxspec.py and
gen_roms_ql.py, written as plain binaries that the app gives its core.

  android_roms.py <machine> <roms dir> <assets dir>

  ql      roms/js.rom (48 KB), jm.rom, minerva.rom, ipc.rom; cartridge.mdv
          (+ cartridge.txt) from the first *.mdv of roms/ql
  zxspec  roms/<model>/rom48.rom (+ banked.rom) for each model there
          (spectrum48, spectrum128, plus3, pentagon, pentagon1024, scorpion)
  cpc     roms/os.rom, roms/amsdos.rom (roms/cpc6128)
  c64     roms/kernal.rom, basic.rom, chargen.rom, dos1541.rom
  msx     roms/msx1/bios.rom, disk.rom; roms/msx2/bios.rom, sub.rom, disk.rom
  lynx    roms/boot.rom (roms/lynx)
  apple2  roms/<set>/main.rom, chr.rom, disk.rom, aid.rom for each set there
          (apple2, apple2p, apple2e, apple2ee)
  apple2gs roms/rom_fc.rom, rom_fe.rom, chr.rom (roms/apple2gs)
  macplus roms/rom_even.rom, rom_odd.rom (roms/macplus)
  macii   roms/macii.rom, card.rom (roms/macii)
  specnext roms/boot.rom: the TBBlue boot ROM (roms/specnext: MAME's tbblue set)
  samcoupe roms/sam.rom: the 32 KB ROM (roms/samcoupe: MAME's samcoupe set, 3.0 first)
  exelv    roms/<exl100|exeltel>/main.rom, sub.rom, sys.rom (roms/exl100, roms/exeltel: MAME's sets)
  amiga   roms/kick13.rom (required), kick12.rom, kick204.rom, kick31.rom (roms/amiga:
          the MAME a500 set, its .zip as it is)
  oric    roms/<oric1|orica>/basic.rom (+ microdisc.rom: the Atmos; roms/oric1, roms/orica,
          roms/oric_microdisc: MAME's sets)
  bbc     roms/<bbca|bbcb|bbcbp128>/os.rom, basic.rom, dfs.rom, saa5050.rom (roms/bbca, bbcb,
          bbcbp128, saa5050: MAME's sets; the B+'s os.rom is bpos2, 32 KB, BASIC in it)
  atarist roms/tos104.rom, tos102.rom, tos100.rom, etos.rom (at least one; roms/atarist: the MAME st
          set's .zip or its files, EmuTOS's etos192*.img)
"""
import glob
import io
import os
import sys
from contextlib import redirect_stdout

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "..", "tools"))


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def computers(machine_set, romdir, out, names):
    import gen_roms_computers as g
    files = g.open_dir(romdir)
    found = []
    for (sym, size, cands, required), name in zip(g.SETS[machine_set], names):
        with redirect_stdout(io.StringIO()):
            src, data = g.find(files, cands, size)
        if data is None:
            if required:
                print("  %s: %s not in %s: the app will look for it in its roms folder" % (machine_set, sym, romdir))
            continue
        write(os.path.join(out, name), data)
        found.append(name)
    return found


def plain(roms, dirs, out, entries):
    """entries: (asset name, size, [(file, crc or None)], required) found in any of roms/<dirs>"""
    import gen_roms_computers as g
    files = {}
    for d in dirs:
        for k, v in g.open_dir(os.path.join(roms, d)).items():
            files.setdefault(k, v)
    found = []
    for name, size, cands, required in entries:
        with redirect_stdout(io.StringIO()):
            src, data = g.find(files, cands, size)
        if data is None:
            if required:
                print("  %s: %s not in roms/%s: the app will look for it in its roms folder" % (dirs[0], name, dirs[0]))
            continue
        write(os.path.join(out, name), data)
        found.append(name)
    return found


def ql(roms, out):
    d = os.path.join(roms, "ql")

    def read(name, size):
        p = os.path.join(d, name)
        if not os.path.exists(p):
            return None
        b = open(p, "rb").read()
        return b if len(b) == size else None
    js = [read("ql.js 0000.ic33", 0x8000), read("ql.js 8000.ic34", 0x4000)]
    ipc = read("ipc8049.ic24", 0x800)
    if None in js or ipc is None:
        print("  roms/ql has no 'ql.js 0000.ic33', 'ql.js 8000.ic34', 'ipc8049.ic24': the app will look for them in its roms folder")
        return []
    write(os.path.join(out, "roms/js.rom"), js[0] + js[1])
    write(os.path.join(out, "roms/ipc.rom"), ipc)
    jm = [read("ql.jm 0000.ic33", 0x8000), read("ql.jm 8000.ic34", 0x4000)]
    if None not in jm:
        write(os.path.join(out, "roms/jm.rom"), jm[0] + jm[1])
    mi = read("minerva.rom", 0xc000)
    if mi:
        write(os.path.join(out, "roms/minerva.rom"), mi)
    mdvs = sorted(glob.glob(os.path.join(d, "*.mdv")))
    if mdvs and os.path.getsize(mdvs[0]) == 255 * 686:
        write(os.path.join(out, "cartridge.mdv"), open(mdvs[0], "rb").read())
        write(os.path.join(out, "cartridge.txt"), os.path.splitext(os.path.basename(mdvs[0]))[0].encode())
    return sorted(os.listdir(os.path.join(out, "roms"))) + (["cartridge.mdv"] if mdvs else [])


def zxspec(roms, out):
    import gen_roms_zxspec as g
    found = []
    for model in g.MODELS:
        d = os.path.join(roms, model)
        if not os.path.isdir(d):
            continue
        try:
            with redirect_stdout(io.StringIO()):
                rom48, banked = g.load_model_roms(d, model)
        except SystemExit as e:
            print("  %s: left out (%s)" % (model, e))
            continue
        write(os.path.join(out, "roms", model, "rom48.rom"), rom48)
        if banked:
            write(os.path.join(out, "roms", model, "banked.rom"), banked)
        found.append(model)
    if not found:
        print("  no ZX Spectrum ROMs in %s/<model>/: the app will look for them in its roms folder" % roms)
    return found


AMIGA_KICKS = [  # (file in the APK, size, names in the set (first found wins), required)
    ("kick13.rom", 0x40000, [("315093-02.u2", 0xc4f0f55f), ("kick13.rom", None), ("kick34005.a500", None)], True),
    ("kick12.rom", 0x40000, [("315093-01.u2", 0xa6ce1636), ("kick12.rom", None)], False),
    ("kick204.rom", 0x80000, [("390979-01.u2", 0xc3bdb240), ("kick204.rom", None)], False),
    ("kick31.rom", 0x80000, [("kick40063.u2", 0xfc24ae0d), ("kick31.rom", None)], False),
]


def amiga(roms, out):
    import gen_roms_computers as g
    files = g.open_dir(os.path.join(roms, "amiga"))
    found = []
    for name, size, cands, required in AMIGA_KICKS:
        with redirect_stdout(io.StringIO()):
            src, data = g.find(files, cands, size)
        if data is None:
            if required:
                print("  amiga: no Kickstart 1.3 in %s/amiga: the app will look for it in its roms folder" % roms)
            continue
        write(os.path.join(out, "roms", name), data)
        found.append(name)
    return found


ST_TOS = [  # (file in the APK, names in the set (first found wins))
    ("tos104.rom", [("tos104.bin", 0x90f4fbff), ("tos104.img", None)]),
    ("tos102.rom", [("tos102.bin", 0xd3c32283), ("tos102.img", None)]),
    ("tos100.rom", [("tos100.bin", 0xd331af30), ("tos100.img", None)]),
    ("etos.rom", [("etos192uk.img", None), ("etos192us.img", None), ("etos192de.img", None),
                  ("etos192fr.img", None), ("etos192es.img", None)]),
]


def atarist(roms, out):
    import gen_roms_computers as g
    files = g.open_dir(os.path.join(roms, "atarist"))
    found = []
    for name, cands in ST_TOS:
        with redirect_stdout(io.StringIO()):
            src, data = g.find(files, cands, 0x30000)
        if data is None:
            continue
        write(os.path.join(out, "roms", name), data)
        found.append(name)
    if not found:
        print("  atarist: no TOS in %s/atarist: the app will look for it in its roms folder" % roms)
    return found


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    machine, roms, out = sys.argv[1:]
    if machine == "ql":
        found = ql(roms, out)
    elif machine == "zxspec":
        found = zxspec(roms, out)
    elif machine == "cpc":
        found = computers("cpc6128", os.path.join(roms, "cpc6128"), out, ["roms/os.rom", "roms/amsdos.rom"])
    elif machine == "c64":
        found = computers("c64", os.path.join(roms, "c64"), out,
                          ["roms/kernal.rom", "roms/basic.rom", "roms/chargen.rom", "roms/dos1541.rom"])
    elif machine == "msx":
        found = []
        for model, names in (("msx1", ["bios.rom", "sub.rom", "disk.rom"]), ("msx2", ["bios.rom", "sub.rom", "disk.rom"])):
            d = os.path.join(roms, model)
            if os.path.isdir(d):
                found += [model + "/" + n for n in computers(model, d, os.path.join(out, "roms", model), names)]
    elif machine == "amiga":
        found = amiga(roms, out)
    elif machine == "atarist":
        found = atarist(roms, out)
    elif machine == "apple2":
        found = []
        for model in ("apple2", "apple2p", "apple2e", "apple2ee"):
            d = os.path.join(roms, model)
            if os.path.isdir(d):
                found += [model + "/" + n for n in computers(model, d, os.path.join(out, "roms", model),
                                                             ["main.rom", "chr.rom", "disk.rom", "aid.rom"])]
    elif machine == "apple2gs":
        found = computers("apple2gs", os.path.join(roms, "apple2gs"), out,
                          ["roms/rom_fc.rom", "roms/rom_fe.rom", "roms/chr.rom"])
    elif machine == "macplus":
        found = computers("macplus", os.path.join(roms, "macplus"), out, ["roms/rom_even.rom", "roms/rom_odd.rom"])
    elif machine == "specnext":
        found = computers("specnext", os.path.join(roms, "specnext"), out, ["roms/boot.rom"])
    elif machine == "exelv":
        found = []
        for model in ("exl100", "exeltel"):
            d = os.path.join(roms, model)
            if os.path.isdir(d):
                found += [model + "/" + n for n in computers(model, d, os.path.join(out, "roms", model),
                                                             ["main.rom", "sub.rom", "sys.rom"])]
    elif machine == "oric":
        found = []
        if os.path.isdir(os.path.join(roms, "oric1")):
            found += plain(roms, ["oric1"], out, [("roms/oric1/basic.rom", 0x4000, [("basic10.rom", 0xf18710b4)], True)])
        if os.path.isdir(os.path.join(roms, "orica")):
            found += plain(roms, ["orica", "oric_microdisc"], out,
                           [("roms/orica/basic.rom", 0x4000, [("basic11b.rom", 0xc3a92bef)], True),
                            ("roms/orica/microdisc.rom", 0x2000, [("microdis.rom", 0xa9664a9c)], False)])
    elif machine == "bbc":
        found = []
        saa = ("saa5050.rom", 960, [("saa5050", 0x201490f3)], True)
        for model in ("bbca", "bbcb"):
            if os.path.isdir(os.path.join(roms, model)):
                e = [("os.rom", 0x4000, [("os12.rom", 0x3c14fc70)], True),
                     ("basic.rom", 0x4000, [("basic2.rom", 0x79434781)], True), saa]
                if model == "bbcb":
                    e.append(("dfs.rom", 0x2000, [("dfs090.rom", 0x3ce609cf)], False))
                found += plain(roms, [model, "saa5050"], out, [("roms/%s/%s" % (model, n), z, c, r) for n, z, c, r in e])
        if os.path.isdir(os.path.join(roms, "bbcbp128")):
            e = [("os.rom", 0x8000, [("bpos2.ic71", 0x9f356396)], True),
                 ("dfs.rom", 0x4000, [("ddfs223.rom", 0x7891f9b7)], False), saa]
            found += plain(roms, ["bbcbp128", "saa5050"], out, [("roms/bbcbp128/" + n, z, c, r) for n, z, c, r in e])
    elif machine == "samcoupe":
        found = computers("samcoupe", os.path.join(roms, "samcoupe"), out, ["roms/sam.rom"])
    elif machine == "macii":
        found = computers("macii", os.path.join(roms, "macii"), out, ["roms/macii.rom", "roms/card.rom"])
    elif machine == "lynx":
        found = computers("lynx", os.path.join(roms, "lynx"), out, ["roms/boot.rom"])
    else:
        sys.exit("unknown machine %s" % machine)
    print("ROMs (%s): %s" % (machine, ", ".join(found)))


if __name__ == "__main__":
    main()
