#!/usr/bin/env python3
"""Draws the cMESYS ESP32-S3 kit's wiring (schematic.svg next to this file):
the DevKit in the middle, each module's pins with the net they go to.
The pins come from kit_pins.h, so the drawing follows the code."""
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
pins = {}
for line in open(os.path.join(HERE, "kit_pins.h")):
    m = re.match(r"#define (PIN_\w+)\s+(-?\d+)", line)
    if m:
        pins[m.group(1)] = int(m.group(2))

def g(name):
    return "GPIO%d" % pins[name]

W, H = 1400, 1060
out = []
def add(s):
    out.append(s)

FONT = "font-family='DejaVu Sans, Arial, sans-serif'"
INK, MUTED, LINE = "#1a1a1a", "#5a5a5a", "#333"
NET = {"spi": "#1f6fb2", "touch": "#2a8c4a", "sd": "#8a5a00", "i2s": "#a8327a",
       "btn": "#5b4bb7", "pwr": "#c0392b", "gnd": "#222", "usb": "#0a7d7d"}

def box(x, y, w, h, title, sub=None):
    add(f"<rect x='{x}' y='{y}' width='{w}' height='{h}' rx='10' fill='#fafafa' stroke='{LINE}' stroke-width='2'/>")
    add(f"<text x='{x + w / 2}' y='{y + 24}' text-anchor='middle' {FONT} font-size='16' font-weight='bold' fill='{INK}'>{title}</text>")
    if sub:
        add(f"<text x='{x + w / 2}' y='{y + 42}' text-anchor='middle' {FONT} font-size='11' fill='{MUTED}'>{sub}</text>")

def pin(x, y, side, label, net, kind):
    """A module pin at (x, y) on the box's side, a stub and the net's label."""
    c = NET[kind]
    if side == "r":
        add(f"<text x='{x - 8}' y='{y + 4}' text-anchor='end' {FONT} font-size='12' fill='{INK}'>{label}</text>")
        add(f"<line x1='{x}' y1='{y}' x2='{x + 34}' y2='{y}' stroke='{c}' stroke-width='2'/>")
        add(f"<circle cx='{x}' cy='{y}' r='3' fill='{c}'/>")
        add(f"<text x='{x + 40}' y='{y + 4}' {FONT} font-size='12' font-weight='bold' fill='{c}'>{net}</text>")
    else:
        add(f"<text x='{x + 8}' y='{y + 4}' {FONT} font-size='12' fill='{INK}'>{label}</text>")
        add(f"<line x1='{x}' y1='{y}' x2='{x - 34}' y2='{y}' stroke='{c}' stroke-width='2'/>")
        add(f"<circle cx='{x}' cy='{y}' r='3' fill='{c}'/>")
        add(f"<text x='{x - 40}' y='{y + 4}' text-anchor='end' {FONT} font-size='12' font-weight='bold' fill='{c}'>{net}</text>")

add(f"<svg xmlns='http://www.w3.org/2000/svg' width='{W}' height='{H}' viewBox='0 0 {W} {H}'>")
add(f"<rect width='{W}' height='{H}' fill='white'/>")
add(f"<text x='{W / 2}' y='38' text-anchor='middle' {FONT} font-size='24' font-weight='bold' fill='{INK}'>cMESYS ESP32-S3 kit: conexiones</text>")
add(f"<text x='{W / 2}' y='60' text-anchor='middle' {FONT} font-size='13' fill='{MUTED}'>Cada pin lleva el nombre de la señal a la que va (GPIOn = pin de la ESP32-S3-DevKitC-1). Los pines salen de kit_pins.h.</text>")

# --- the TFT module (left)
tx, ty, tw = 60, 90, 300
tft = [
    ("VCC", "5V", "pwr"), ("GND", "GND", "gnd"), ("CS", g("PIN_LCD_CS"), "spi"),
    ("RESET", "3V3", "pwr"), ("DC/RS", g("PIN_LCD_DC"), "spi"), ("SDI (MOSI)", g("PIN_LCD_MOSI"), "spi"),
    ("SCK", g("PIN_LCD_SCLK"), "spi"), ("LED", g("PIN_LCD_BL"), "spi"), ("SDO (MISO)", "sin conectar", "gnd"),
    ("T_CLK", g("PIN_T_CLK"), "touch"), ("T_CS", g("PIN_T_CS"), "touch"), ("T_DIN", g("PIN_T_MOSI"), "touch"),
    ("T_DO", g("PIN_T_MISO"), "touch"), ("T_IRQ", "sin conectar", "gnd"),
    ("SD_CS", g("PIN_SD_CS"), "sd"), ("SD_MOSI", g("PIN_SD_MOSI"), "sd"), ("SD_MISO", g("PIN_SD_MISO"), "sd"),
    ("SD_SCK", g("PIN_SD_SCK"), "sd"),
]
th = 60 + len(tft) * 26
box(tx, ty, tw, th, "TFT 2.8\" 320x240 SPI", "ILI9341 + táctil XPT2046 + microSD")
for i, (lab, net, k) in enumerate(tft):
    pin(tx + tw, ty + 64 + i * 26, "r", lab, net, k)

# --- the DevKit (middle)
dx, dy, dw, dh = 560, 90, 280, 560
box(dx, dy, dw, dh, "ESP32-S3-DevKitC-1", "N16R8: 16 MB flash, 8 MB PSRAM")
add(f"<text x='{dx + dw / 2}' y='{dy + 90}' text-anchor='middle' {FONT} font-size='12' fill='{MUTED}'>Libres / reservados:</text>")
notes = ["GPIO19/20: USB (host)", "GPIO26-32: flash", "GPIO33-37: PSRAM", "GPIO43/44: UART (log)",
         "GPIO38/48: LED RGB", "GPIO3: libre", "", "Alimentación: USB-C \"UART\"", "(5 V a todo el kit)", "",
         "SELECT = botón BOOT", "(GPIO0, ya en la placa)"]
for i, t in enumerate(notes):
    add(f"<text x='{dx + dw / 2}' y='{dy + 112 + i * 18}' text-anchor='middle' {FONT} font-size='12' fill='{INK}'>{t}</text>")
# the USB-A socket (host): below the DevKit
ux0, uy0, uw = dx + 10, dy + dh + 40, 260
usb = [("VBUS", "5V", "pwr"), ("D-", "GPIO19", "usb"), ("D+", "GPIO20", "usb"), ("GND", "GND", "gnd")]
box(ux0, uy0, uw, 60 + len(usb) * 26, "Conector USB-A hembra", "(breakout) teclado y/o ratón USB")
for i, (lab, net, k) in enumerate(usb):
    pin(ux0 + uw, uy0 + 64 + i * 26, "r", lab, net, k)
# --- the MAX98357A (right top)
ax, ay, aw = 1040, 90, 300
amp = [("VIN", "5V", "pwr"), ("GND", "GND", "gnd"), ("SD", "VIN (5V)", "pwr"), ("GAIN", "sin conectar (9 dB)", "gnd"),
       ("DIN", g("PIN_I2S_DOUT"), "i2s"), ("BCLK", g("PIN_I2S_BCLK"), "i2s"), ("LRC", g("PIN_I2S_LRCK"), "i2s")]
ah = 60 + len(amp) * 26
box(ax, ay, aw, ah, "MAX98357A", "amplificador I2S clase D, 3 W")
for i, (lab, net, k) in enumerate(amp):
    pin(ax, ay + 64 + i * 26, "l", lab, net, k)
# speaker
sx, sy = ax + aw - 60, ay + ah + 40
add(f"<line x1='{ax + aw - 20}' y1='{ay + ah}' x2='{ax + aw - 20}' y2='{sy + 10}' stroke='{NET['i2s']}' stroke-width='2'/>")
add(f"<text x='{ax + aw - 14}' y='{ay + ah + 18}' {FONT} font-size='11' fill='{MUTED}'>+ / -</text>")
add(f"<rect x='{sx - 60}' y='{sy + 10}' width='120' height='44' rx='6' fill='#fbeff6' stroke='{NET['i2s']}' stroke-width='2'/>")
add(f"<text x='{sx}' y='{sy + 37}' text-anchor='middle' {FONT} font-size='13' font-weight='bold' fill='{INK}'>Altavoz 4-8 Ω</text>")

# --- the buttons (right bottom)
bx, by, bw = 1040, 470, 300
btns = [("ARRIBA", "PIN_BTN_UP"), ("ABAJO", "PIN_BTN_DOWN"), ("IZQUIERDA", "PIN_BTN_LEFT"), ("DERECHA", "PIN_BTN_RIGHT"),
        ("A", "PIN_BTN_A"), ("B", "PIN_BTN_B"), ("X", "PIN_BTN_X"), ("Y", "PIN_BTN_Y"), ("START", "PIN_BTN_START")]
bh = 70 + len(btns) * 26
box(bx, by, bw, bh, "9 pulsadores (6x6 mm)", "cada uno entre su GPIO y GND")
for i, (lab, p) in enumerate(btns):
    y = by + 64 + i * 26
    pin(bx, y, "l", lab, g(p), "btn")
    # the switch symbol to GND
    add(f"<line x1='{bx + 120}' y1='{y}' x2='{bx + 150}' y2='{y}' stroke='{LINE}' stroke-width='1.5'/>")
    add(f"<line x1='{bx + 150}' y1='{y}' x2='{bx + 176}' y2='{y - 9}' stroke='{LINE}' stroke-width='1.5'/>")
    add(f"<line x1='{bx + 180}' y1='{y}' x2='{bx + 210}' y2='{y}' stroke='{LINE}' stroke-width='1.5'/>")
    add(f"<text x='{bx + 218}' y='{y + 4}' {FONT} font-size='12' font-weight='bold' fill='{NET['gnd']}'>GND</text>")
add(f"<text x='{bx + bw / 2}' y='{by + bh - 10}' text-anchor='middle' {FONT} font-size='11' fill='{MUTED}'>(pull-up interno; SELECT = BOOT de la placa)</text>")

# legend
lx, ly = 60, 990
for i, (k, t) in enumerate([("spi", "LCD (SPI2)"), ("touch", "táctil"), ("sd", "microSD (SPI3)"), ("i2s", "audio I2S"),
                            ("btn", "pulsadores"), ("usb", "USB"), ("pwr", "alimentación"), ("gnd", "GND / sin conectar")]):
    x = lx + i * 165
    add(f"<line x1='{x}' y1='{ly}' x2='{x + 28}' y2='{ly}' stroke='{NET[k]}' stroke-width='4'/>")
    add(f"<text x='{x + 34}' y='{ly + 4}' {FONT} font-size='12' fill='{INK}'>{t}</text>")
add(f"<text x='{lx}' y='{ly + 40}' {FONT} font-size='12' fill='{MUTED}'>Todas las masas (GND) juntas. 5V = pin 5V de la DevKit (viene del USB-C \"UART\"). El módulo TFT lleva regulador: VCC a 5 V.</text>")
add("</svg>")
open(os.path.join(HERE, "schematic.svg"), "w").write("\n".join(out) + "\n")
print("schematic.svg")
