#!/usr/bin/env python3
"""Draws the BBC Micro on-screen keyboard for the Android port (gen_apple_vkb.py's
Board, drawn from scratch, no logos): the beige case, the black keys and the
red function keys f0-f9 with BREAK, the BBC's own layout (ESCAPE, TAB, CAPS
LOCK, SHIFT LOCK, CTRL, DELETE, COPY, the arrows on the right) and a top strip
with the app's MENÚ and ▼ buttons. Codes: the BBC's matrix, row * 16 +
column (BK_* of bbc_core.h), BREAK 0x7f. SHIFT and CTRL stay down for the
next key.

  bbc/assets/keyboard.png + keyboard.txt

usage: gen_bbc_vkb.py [--preview <dir>]
"""
import os
import sys

from gen_apple_vkb import Board, pal, MOD
from android_dirs import machine_dir

BBC = {"key": pal((40, 38, 36), (238, 236, 230)), "fn": pal((176, 34, 28), (250, 236, 230)),
       "mod": pal((84, 80, 74), (245, 242, 236)), "ivory": pal((205, 196, 170), (40, 38, 34))}


def k(row, col):
    return row * 16 + col


def bbc(preview):
    T = 0.8
    W = 16.5
    b = Board(W, 6 + T, ((222, 208, 176), (190, 176, 146)), BBC, None, buttons_units=0)
    s = 0.16 * b.U
    b.c.text(b.ux(0.1), b.uy(T / 2), "BBC Microcomputer", 0.34 * b.U, (60, 50, 40, 255), anchor="lm")
    g = 0.035 * b.U
    b.buttons = [("menu", (b.ux(W - 4.7) + g, b.uy(0.05) + g, b.ux(W - 2.4) - g, b.uy(T - 0.05) - g)),
                 ("hide", (b.ux(W - 2.3) + g, b.uy(0.05) + g, b.ux(W) - g, b.uy(T - 0.05) - g))]
    b.well(0, T, W, T + 6, (60, 56, 50))
    # f0-f9, BREAK
    y = T
    fkeys = [k(2, 0), k(7, 1), k(7, 2), k(7, 3), k(1, 4), k(7, 4), k(7, 5), k(1, 6), k(7, 6), k(7, 7)]
    x = 1.5
    for i, code in enumerate(fkeys):
        b.cap(x, y, 1, 1, ["f%d" % i], code, size=0.22 * b.U, pal="fn")
        x += 1
    b.cap(x + 0.5, y, 1.5, 1, ["BREAK"], 0x7f, size=s, pal="mod")
    # ESCAPE 1-0 - ^ \ ← →
    y = T + 1
    b.cap(0, y, 1.5, 1, ["ESCAPE"], k(7, 0), size=s, pal="mod")
    digits = [("!", "1", k(3, 0)), ('"', "2", k(3, 1)), ("#", "3", k(1, 1)), ("$", "4", k(1, 2)), ("%", "5", k(1, 3)),
              ("&", "6", k(3, 4)), ("'", "7", k(2, 4)), ("(", "8", k(1, 5)), (")", "9", k(2, 6)), ("", "0", k(2, 7)),
              ("=", "-", k(1, 7)), ("~", "^", k(1, 8)), ("|", "\\", k(7, 8))]
    x = 1.5
    for top, low, code in digits:
        b.cap(x, y, 1, 1, [top, low] if top else [low], code)
        x += 1
    arrow = 0.36 * b.U
    b.cap(x, y, 1, 1, ["←"], k(1, 9), size=arrow, pal="ivory", sym=True, name="LEFT")
    b.cap(x + 1, y, 1, 1, ["→"], k(7, 9), size=arrow, pal="ivory", sym=True, name="RIGHT")
    # TAB Q-P @ [ _ ↑ ↓
    y = T + 2
    b.cap(0, y, 1.5, 1, ["TAB"], k(6, 0), size=s, pal="mod")
    x = 1.5
    for c, code in zip("QWERTYUIOP", [k(1, 0), k(2, 1), k(2, 2), k(3, 3), k(2, 3), k(4, 4), k(3, 5), k(2, 5), k(3, 6),
                                      k(3, 7)]):
        b.cap(x, y, 1, 1, [c], code)
        x += 1
    b.cap(x, y, 1, 1, ["@"], k(4, 7))
    b.cap(x + 1, y, 1, 1, ["{", "["], k(3, 8))
    b.cap(x + 2, y, 1, 1, ["£", "_"], k(2, 8))
    b.cap(x + 3, y, 1, 1, ["↑"], k(3, 9), size=arrow, pal="ivory", sym=True, name="UP")
    b.cap(x + 4, y, 1, 1, ["↓"], k(2, 9), size=arrow, pal="ivory", sym=True, name="DOWN")
    # CAPS LOCK, CTRL, A-L ; : ] RETURN
    y = T + 3
    b.cap(0, y, 1.25, 1, ["CAPS", "LOCK"], k(4, 0), size=0.14 * b.U, pal="mod")
    b.cap(1.25, y, 1.25, 1, ["CTRL"], k(0, 1), MOD, size=s, pal="mod")
    x = 2.5
    for c, code in zip("ASDFGHJKL", [k(4, 1), k(5, 1), k(3, 2), k(4, 3), k(5, 3), k(5, 4), k(4, 5), k(4, 6), k(5, 6)]):
        b.cap(x, y, 1, 1, [c], code)
        x += 1
    b.cap(x, y, 1, 1, ["+", ";"], k(5, 7))
    b.cap(x + 1, y, 1, 1, ["*", ":"], k(4, 8))
    b.cap(x + 2, y, 1, 1, ["}", "]"], k(5, 8))
    b.cap(x + 3, y, W - x - 3, 1, ["RETURN"], k(4, 9), size=s, pal="mod")
    # SHIFT LOCK, SHIFT, Z-M , . / SHIFT DELETE COPY
    y = T + 4
    b.cap(0, y, 1.25, 1, ["SHIFT", "LOCK"], k(5, 0), size=0.14 * b.U, pal="mod")
    b.cap(1.25, y, 1.75, 1, ["SHIFT"], k(0, 0), MOD, size=s, pal="mod")
    x = 3
    for c, code in zip("ZXCVBNM", [k(6, 1), k(4, 2), k(5, 2), k(6, 3), k(6, 4), k(5, 5), k(6, 5)]):
        b.cap(x, y, 1, 1, [c], code)
        x += 1
    for top, low, code in [("<", ",", k(6, 6)), (">", ".", k(6, 7)), ("?", "/", k(6, 8))]:
        b.cap(x, y, 1, 1, [top, low], code)
        x += 1
    b.cap(x, y, 1.25, 1, ["SHIFT"], k(0, 0), MOD, size=0.14 * b.U, pal="mod")
    b.cap(x + 1.25, y, 1.1, 1, ["DELETE"], k(5, 9), size=0.13 * b.U, pal="mod")
    b.cap(x + 2.35, y, W - x - 2.35, 1, ["COPY"], k(6, 9), size=s, pal="mod")
    # SPACE
    y = T + 5
    b.cap(3, y, 9, 1, [""], k(6, 2), name="SPACE")
    b.save("bbc", "keyboard", "the BBC Micro", preview)
    txt = os.path.join(machine_dir("bbc"), "assets", "keyboard.txt")
    lines = open(txt, encoding="utf-8").read().split("\n")
    lines[0] = "# tools/gen_bbc_vkb.py (the BBC Micro), do not edit"
    open(txt, "w", encoding="utf-8").write("\n".join(lines))


def main():
    args = sys.argv[1:]
    bbc(args[args.index("--preview") + 1] if "--preview" in args else None)


if __name__ == "__main__":
    main()
