#!/usr/bin/env python3
"""Draws the cMESYS ESP32-S3 kit's circuit with its wires (wiring.svg next to
this file): the DevKit's two pin headers as they are on the board, each signal
a wire to its module, 5V / 3V3 / GND as rail symbols. Pins from kit_pins.h."""
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
P = {}
for line in open(os.path.join(HERE, "kit_pins.h")):
    m = re.match(r"#define (PIN_\w+)\s+(-?\d+)", line)
    if m:
        P[m.group(1)] = int(m.group(2))

# ESP32-S3-DevKitC-1: J1 (left) and J3 (right), top to bottom (USB ports at the bottom)
J1 = ["3V3", "3V3", "RST", "4", "5", "6", "7", "15", "16", "17", "18", "8", "3", "46", "9", "10", "11", "12",
      "13", "14", "5V", "G"]
J3 = ["G", "TX", "RX", "1", "2", "42", "41", "40", "39", "38", "37", "36", "35", "0", "45", "48", "47", "21",
      "20", "19", "G", "G"]
W, H = 1560, 1120
FONT = "font-family='DejaVu Sans, Arial, sans-serif'"
INK, MUTED = "#1a1a1a", "#666"
C = {"lcd": "#1f6fb2", "touch": "#2a8c4a", "sd": "#b07800", "i2s": "#a8327a", "btn": "#5b4bb7", "usb": "#0a8a8a"}
out = []
add = out.append

def text(x, y, s, size=12, anchor="start", color=INK, bold=False):
    w = " font-weight='bold'" if bold else ""
    add(f"<text x='{x}' y='{y}' text-anchor='{anchor}' {FONT} font-size='{size}' fill='{color}'{w}>{s}</text>")

def box(x, y, w, h, title, sub=None, fill="#f7f7f7"):
    add(f"<rect x='{x}' y='{y}' width='{w}' height='{h}' rx='8' fill='{fill}' stroke='#333' stroke-width='2'/>")
    text(x + w / 2, y + 22, title, 15, "middle", bold=True)
    if sub:
        text(x + w / 2, y + 38, sub, 10.5, "middle", MUTED)

def dot(x, y, c="#333"):
    add(f"<circle cx='{x}' cy='{y}' r='3.5' fill='{c}'/>")

def wire(pts, c):
    d = " ".join(f"{x},{y}" for x, y in pts)
    add(f"<polyline points='{d}' fill='none' stroke='{c}' stroke-width='2.2' stroke-linejoin='round'/>")
    dot(*pts[0], c)
    dot(*pts[-1], c)

def rail(x, y, kind, side):
    """A power symbol at the end of a short stub from (x, y)."""
    dx = 26 if side == "r" else -26
    add(f"<line x1='{x}' y1='{y}' x2='{x + dx}' y2='{y}' stroke='#333' stroke-width='2'/>")
    dot(x, y)
    ex = x + dx
    if kind == "GND":
        for i, w in enumerate((12, 8, 4)):
            add(f"<line x1='{ex + (i * 4 if side == 'r' else -i * 4)}' y1='{y - w}' x2='{ex + (i * 4 if side == 'r' else -i * 4)}' y2='{y + w}' stroke='#333' stroke-width='2'/>")
    else:
        col = "#c0392b"
        add(f"<line x1='{ex}' y1='{y - 9}' x2='{ex}' y2='{y + 9}' stroke='{col}' stroke-width='3'/>")
        text(ex + (6 if side == "r" else -6), y + 4, kind, 11, "start" if side == "r" else "end", col, True)

add(f"<svg xmlns='http://www.w3.org/2000/svg' width='{W}' height='{H}' viewBox='0 0 {W} {H}'>")
add(f"<rect width='{W}' height='{H}' fill='white'/>")
text(W / 2, 36, "cMESYS ESP32-S3 kit: circuito", 24, "middle", bold=True)
text(W / 2, 58, "Cables de señal dibujados; alimentación (5V, 3V3) y masa (GND) con símbolos. Todas las masas unidas.", 12.5, "middle", MUTED)

# --- the DevKit
dkx, dky, dkw = 680, 110, 220
step, y0 = 30, 170
dkh = y0 - dky + step * len(J1) + 10
box(dkx, dky, dkw, dkh, "ESP32-S3-DevKitC-1", "N16R8 (vista de arriba)", "#eef3fa")
pinpos = {}
for i, n in enumerate(J1):
    y = y0 + i * step
    text(dkx + 14, y + 4, n if not n.isdigit() else "GPIO" + n, 11.5)
    pinpos[("L", n, i)] = (dkx, y)
for i, n in enumerate(J3):
    y = y0 + i * step
    lab = {"TX": "TX (43)", "RX": "RX (44)"}.get(n, n if not n.isdigit() else "GPIO" + n)
    text(dkx + dkw - 14, y + 4, lab, 11.5, "end")
    pinpos[("R", n, i)] = (dkx + dkw, y)
add(f"<rect x='{dkx + 30}' y='{dky + dkh - 4}' width='40' height='14' rx='3' fill='#ccc' stroke='#333'/>")
add(f"<rect x='{dkx + 150}' y='{dky + dkh - 4}' width='40' height='14' rx='3' fill='#ccc' stroke='#333'/>")
text(dkx + 50, dky + dkh + 26, "USB-C UART", 10.5, "middle", MUTED)
text(dkx + 170, dky + dkh + 26, "USB-C USB", 10.5, "middle", MUTED)
text(dkx + 50, dky + dkh + 40, "(alimentar y grabar)", 10, "middle", MUTED)

def gp(name):
    """(x, y) of the header pin of GPIO kit_pins.h[name]."""
    n = str(P[name])
    for (side, lab, i), xy in pinpos.items():
        if lab == n:
            return side, xy
    raise KeyError(n)

def hp(side, lab, nth=0):
    hits = sorted([(i, xy) for (s, l, i), xy in pinpos.items() if s == side and l == lab])
    return hits[nth][1]

# power on the DevKit
rail(*hp("L", "5V"), "5V", "l")
rail(*hp("L", "G"), "GND", "l")
rail(*hp("L", "3V3"), "3V3", "l")
rail(*hp("R", "G", 0), "GND", "r")

# --- the TFT module (top left)
tx, ty, tw = 110, 100, 250
tpins = ["VCC", "GND", "CS", "RESET", "DC", "SDI", "SCK", "LED", "SDO", "T_CLK", "T_CS", "T_DIN", "T_DO", "T_IRQ",
         "SD_CS", "SD_MOSI", "SD_MISO", "SD_SCK"]
tstep = 26
box(tx, ty, tw, 56 + tstep * len(tpins), "TFT 2.8\" SPI 320x240", "ILI9341 + XPT2046 + microSD")
tp = {}
for i, n in enumerate(tpins):
    y = ty + 62 + i * tstep
    text(tx + tw - 10, y + 4, n, 11.5, "end")
    tp[n] = (tx + tw, y)
rail(*tp["VCC"], "5V", "r")
rail(*tp["GND"], "GND", "r")
rail(*tp["RESET"], "3V3", "r")
for n in ("SDO", "T_IRQ"):
    x, y = tp[n]
    add(f"<line x1='{x}' y1='{y}' x2='{x + 14}' y2='{y}' stroke='#999' stroke-width='2'/>")
    text(x + 18, y + 4, "×", 13, color="#999")

# --- the MAX98357A (bottom left) and the speaker
ax, ay, aw = 110, 700, 250
apins = ["VIN", "GND", "SD", "GAIN", "DIN", "BCLK", "LRC"]
box(ax, ay, aw, 56 + 26 * len(apins), "MAX98357A", "amplificador I2S, 3 W")
ap = {}
for i, n in enumerate(apins):
    y = ay + 62 + i * 26
    text(ax + aw - 10, y + 4, n, 11.5, "end")
    ap[n] = (ax + aw, y)
rail(*ap["VIN"], "5V", "r")
rail(*ap["GND"], "GND", "r")
rail(*ap["SD"], "5V", "r")
x, y = ap["GAIN"]
add(f"<line x1='{x}' y1='{y}' x2='{x + 14}' y2='{y}' stroke='#999' stroke-width='2'/>")
text(x + 18, y + 4, "× (9 dB)", 11, color="#999")
# speaker on the amplifier's left
sx, sy = ax - 10, ay + 120
add(f"<line x1='{ax}' y1='{ay + 100}' x2='{sx - 20}' y2='{ay + 100}' stroke='#333' stroke-width='2'/>")
add(f"<line x1='{ax}' y1='{ay + 140}' x2='{sx - 20}' y2='{ay + 140}' stroke='#333' stroke-width='2'/>")
add(f"<rect x='{sx - 34}' y='{ay + 92}' width='14' height='56' fill='#fbeff6' stroke='#333' stroke-width='2'/>")
add(f"<polygon points='{sx - 34},{ay + 92} {sx - 56},{ay + 72} {sx - 56},{ay + 168} {sx - 34},{ay + 148}' fill='#fbeff6' stroke='#333' stroke-width='2'/>")
text(sx - 46, ay + 190, "4-8 Ω", 11, "middle")
text(ax + 8, ay + 96, "+", 12)
text(ax + 8, ay + 136, "−", 12)

# --- the USB-A socket (right)
ux, uy, uw = 1240, 760, 210
upins = ["VBUS", "D−", "D+", "GND"]
box(ux, uy, uw, 56 + 26 * len(upins), "USB-A hembra", "teclado y/o ratón")
up = {}
for i, n in enumerate(upins):
    y = uy + 62 + i * 26
    text(ux + 10, y + 4, n, 11.5)
    up[n] = (ux, y)
rail(*up["VBUS"], "5V", "l")
rail(*up["GND"], "GND", "l")

# --- the buttons (bottom right): switch to GND
bx0, by = 1060, 140
btns = [("ARRIBA", "PIN_BTN_UP"), ("ABAJO", "PIN_BTN_DOWN"), ("IZQUIERDA", "PIN_BTN_LEFT"),
        ("DERECHA", "PIN_BTN_RIGHT"), ("A", "PIN_BTN_A"), ("B", "PIN_BTN_B"), ("X", "PIN_BTN_X"),
        ("Y", "PIN_BTN_Y"), ("START", "PIN_BTN_START")]
bstep = 62
box(bx0, by - 40, 390, 30 + bstep * len(btns), "Pulsadores", "a GND, pull-up interno")
bp = {}
for i, (lab, p) in enumerate(btns):
    y = by + 20 + i * bstep
    x = bx0
    bp[p] = (x, y)
    # switch: contact, lever, contact, then GND
    add(f"<line x1='{x}' y1='{y}' x2='{x + 110}' y2='{y}' stroke='#333' stroke-width='2'/>")
    dot(x + 110, y)
    add(f"<line x1='{x + 110}' y1='{y}' x2='{x + 150}' y2='{y - 16}' stroke='#333' stroke-width='2'/>")
    add(f"<line x1='{x + 126}' y1='{y - 22}' x2='{x + 140}' y2='{y - 12}' stroke='#333' stroke-width='2'/>")
    dot(x + 156, y)
    add(f"<line x1='{x + 156}' y1='{y}' x2='{x + 220}' y2='{y}' stroke='#333' stroke-width='2'/>")
    rail(x + 220, y, "GND", "r")
    text(x + 20, y - 8, lab, 11.5, bold=True)
text(bx0 + 195, by - 40 + 30 + bstep * len(btns) - 10, "SELECT = botón BOOT de la placa (GPIO0)", 10.5, "middle", MUTED)

# --- the wires
lanes_l = iter(range(640, 400, -12))      # vertical lanes between the left modules and the DevKit
lanes_r = iter(range(916, 1032, 7))        # ... between the DevKit and the right side
lanes_top = iter(range(96, 68, -7))       # over the top, J3 -> the TFT

def left(src, dst, c):
    x = next(lanes_l)
    wire([src, (x, src[1]), (x, dst[1]), dst], c)

def right(src, dst, c):
    x = next(lanes_r)
    wire([src, (x, src[1]), (x, dst[1]), dst], c)

def to_left_from_right(src, dst, c):
    xr, yt, xl = next(lanes_r), next(lanes_top), next(lanes_l)
    wire([src, (xr, src[1]), (xr, yt), (xl, yt), (xl, dst[1]), dst], c)

def to_right_from_left(src, dst, c):
    # J1 -> the buttons: under the DevKit, then up the right lanes
    xl = next(lanes_l)
    yb = 1000 + next(iter_bottom)
    xr = next(lanes_r)
    wire([src, (xl, src[1]), (xl, yb), (xr, yb), (xr, dst[1]), dst], c)

iter_bottom = iter(range(0, 80, 10))
tft_sig = [("CS", "PIN_LCD_CS", "lcd"), ("DC", "PIN_LCD_DC", "lcd"), ("SDI", "PIN_LCD_MOSI", "lcd"),
           ("SCK", "PIN_LCD_SCLK", "lcd"), ("LED", "PIN_LCD_BL", "lcd"), ("T_CLK", "PIN_T_CLK", "touch"),
           ("T_CS", "PIN_T_CS", "touch"), ("T_DIN", "PIN_T_MOSI", "touch"), ("T_DO", "PIN_T_MISO", "touch")]
for pin_name, gpio, kind in tft_sig:
    side, xy = gp(gpio)
    left(xy, tp[pin_name], C[kind])
for pin_name, gpio in [("SD_CS", "PIN_SD_CS"), ("SD_MOSI", "PIN_SD_MOSI"), ("SD_MISO", "PIN_SD_MISO"),
                       ("SD_SCK", "PIN_SD_SCK")]:
    side, xy = gp(gpio)
    to_left_from_right(xy, tp[pin_name], C["sd"])
for pin_name, gpio in [("DIN", "PIN_I2S_DOUT"), ("BCLK", "PIN_I2S_BCLK"), ("LRC", "PIN_I2S_LRCK")]:
    side, xy = gp(gpio)
    left(xy, ap[pin_name], C["i2s"])
right(hp("R", "19"), up["D−"], C["usb"])
right(hp("R", "20"), up["D+"], C["usb"])
for lab, p in btns:
    side, xy = gp(p)
    if side == "R":
        right(xy, bp[p], C["btn"])
    else:
        to_right_from_left(xy, bp[p], C["btn"])

# legend
lx, ly = 110, 1090
for i, (k, t) in enumerate([("lcd", "pantalla (SPI2)"), ("touch", "táctil"), ("sd", "microSD (SPI3)"),
                            ("i2s", "audio I2S"), ("btn", "pulsadores"), ("usb", "USB host")]):
    x = lx + i * 190
    add(f"<line x1='{x}' y1='{ly}' x2='{x + 30}' y2='{ly}' stroke='{C[k]}' stroke-width='4'/>")
    text(x + 36, ly + 4, t, 12)
add("</svg>")
open(os.path.join(HERE, "wiring.svg"), "w").write("\n".join(out) + "\n")
print("wiring.svg")
