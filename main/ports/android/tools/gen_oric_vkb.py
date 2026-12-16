#!/usr/bin/env python3
"""Draws the Oric Atmos on-screen keyboard for the Android port (gen_apple_vkb.py's
Board, drawn from scratch, no logos): the Atmos's black keyboard (its keys as
MAME lists them: ESC, DEL, CTRL, FUNCT, RETURN, the two SHIFTs and the four
arrows), grey legends, red for the modifiers, and a top strip with the app's
MENÚ and ▼ buttons. Codes: the Oric's matrix, row * 8 + bit (OK_* of
oric_core.h). SHIFT, CTRL and FUNCT stay down for the next key.

  oric/assets/keyboard.png + keyboard.txt

usage: gen_oric_vkb.py [--preview <dir>]
"""
import os
import sys

from gen_apple_vkb import Board, pal, MOD
from android_dirs import machine_dir

ORIC = {"key": pal((34, 34, 36), (236, 236, 236)), "mod": pal((150, 28, 32), (250, 236, 236)),
        "grey": pal((70, 70, 74), (240, 240, 240))}


def k(row, bit):
    return row * 8 + bit


def oric(preview):
    T = 0.8
    b = Board(15, 5 + T, ((22, 22, 24), (8, 8, 10)), ORIC, None, buttons_units=0)
    s = 0.17 * b.U
    b.c.text(b.ux(0.1), b.uy(T / 2), "ORIC", 0.46 * b.U, (225, 45, 50, 255), anchor="lm")
    b.c.text(b.ux(2.2), b.uy(T / 2), "ATMOS", 0.28 * b.U, (200, 200, 205, 255), anchor="lm")
    g = 0.035 * b.U
    b.buttons = [("menu", (b.ux(10.3) + g, b.uy(0.05) + g, b.ux(12.6) - g, b.uy(T - 0.05) - g)),
                 ("hide", (b.ux(12.7) + g, b.uy(0.05) + g, b.ux(15) - g, b.uy(T - 0.05) - g))]
    b.well(0, T, 15, T + 5, (6, 6, 8))
    y = T
    # ESC 1-0 - = \ DEL
    b.cap(0, y, 1, 1, ["ESC"], k(1, 5), size=s, pal="grey")
    digits = [("!", "1", k(0, 5)), ("@", "2", k(2, 6)), ("#", "3", k(0, 7)), ("$", "4", k(2, 3)), ("%", "5", k(0, 2)),
              ("^", "6", k(2, 1)), ("&", "7", k(0, 0)), ("*", "8", k(7, 0)), ("(", "9", k(3, 1)), (")", "0", k(7, 2)),
              ("£", "-", k(3, 3)), ("+", "=", k(7, 7)), ("|", "\\", k(3, 6))]
    x = 1
    for top, low, code in digits:
        b.cap(x, y, 1, 1, [top, low], code)
        x += 1
    b.cap(x, y, 1, 1, ["DEL"], k(5, 5), size=s, pal="grey")
    # CTRL Q-P [ ] RETURN
    y = T + 1
    b.cap(0, y, 1.5, 1, ["CTRL"], k(2, 4), MOD, size=s, pal="mod")
    x = 1.5
    for c, code in zip("QWERTYUIOP", [k(1, 6), k(6, 7), k(6, 3), k(1, 2), k(1, 1), k(6, 0), k(5, 0), k(5, 1), k(5, 2),
                                      k(5, 3)]):
        b.cap(x, y, 1, 1, [c], code)
        x += 1
    b.cap(x, y, 1, 1, ["{", "["], k(5, 7))
    b.cap(x + 1, y, 1, 1, ["}", "]"], k(5, 6))
    b.cap(x + 2, y, 1.5, 2, ["RETURN"], k(7, 5), size=s, pal="grey")
    # FUNCT A-L ; '
    y = T + 2
    b.cap(0, y, 1.75, 1, ["FUNCT"], k(5, 4), MOD, size=s, pal="mod")
    x = 1.75
    for c, code in zip("ASDFGHJKL", [k(6, 5), k(6, 6), k(1, 7), k(1, 3), k(6, 2), k(6, 1), k(1, 0), k(3, 0), k(7, 1)]):
        b.cap(x, y, 1, 1, [c], code)
        x += 1
    b.cap(x, y, 1, 1, [":", ";"], k(3, 2))
    b.cap(x + 1, y, 1, 1, ['"', "'"], k(3, 7))
    # SHIFT Z-M , . / SHIFT
    y = T + 3
    b.cap(0, y, 2.25, 1, ["SHIFT"], k(4, 4), MOD, size=s, pal="mod")
    x = 2.25
    for c, code in zip("ZXCVBNM", [k(2, 5), k(0, 6), k(2, 7), k(0, 3), k(2, 2), k(0, 1), k(2, 0)]):
        b.cap(x, y, 1, 1, [c], code)
        x += 1
    for top, low, code in [("<", ",", k(4, 1)), (">", ".", k(4, 2)), ("?", "/", k(7, 3))]:
        b.cap(x, y, 1, 1, [top, low], code)
        x += 1
    b.cap(x, y, 15 - x, 1, ["SHIFT"], k(7, 4), MOD, size=s, pal="mod")
    # ← ↓ SPACE ↑ →
    y = T + 4
    arrow = 0.36 * b.U
    b.cap(0, y, 1.5, 1, ["←"], k(4, 5), size=arrow, pal="grey", sym=True, name="LEFT")
    b.cap(1.5, y, 1.5, 1, ["↓"], k(4, 6), size=arrow, pal="grey", sym=True, name="DOWN")
    b.cap(3, y, 9, 1, [""], k(4, 0), name="SPACE")
    b.cap(12, y, 1.5, 1, ["↑"], k(4, 3), size=arrow, pal="grey", sym=True, name="UP")
    b.cap(13.5, y, 1.5, 1, ["→"], k(4, 7), size=arrow, pal="grey", sym=True, name="RIGHT")
    b.save("oric", "keyboard", "the Oric Atmos", preview)
    txt = os.path.join(machine_dir("oric"), "assets", "keyboard.txt")
    lines = open(txt, encoding="utf-8").read().split("\n")
    lines[0] = "# tools/gen_oric_vkb.py (the Oric Atmos), do not edit"
    open(txt, "w", encoding="utf-8").write("\n".join(lines))


def main():
    args = sys.argv[1:]
    oric(args[args.index("--preview") + 1] if "--preview" in args else None)


if __name__ == "__main__":
    main()
