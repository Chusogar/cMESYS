#!/usr/bin/env python3
"""Writes the Galagino build (README.md) as a Fritzing sketch
(cmesys_galagino.fzz next to this file): an ESP32 DevKitC (ESP32-WROOM-32D,
38 pins), the 2.8" ILI9341 without touch, the microSD module on its bus, a
PAM8302 amplifier on the DAC (GPIO25) with its speaker and the 7 buttons.
Pins from galagino_pins.h.

The parts, the sketch and the .fzz are made by the S3 kit's generator
(ports/esp32s3-kit/gen_fritzing.py: its Part class and its build), with
this build's parts, places and nets: breadboard wires, a schematic with net
labels, the footprints in the PCB view."""
import importlib.util
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("fz", os.path.join(HERE, "..", "esp32s3-kit", "gen_fritzing.py"))
fz = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fz)
Part, txt, escape = fz.Part, fz.txt, fz.escape

P = {}
for line in open(os.path.join(HERE, "galagino_pins.h")):
    m = re.match(r"#define (PIN_\w+)\s+(-?\d+)", line)
    if m:
        P[m.group(1)] = int(m.group(2))

def gp(name):
    return str(P[name])

# ESP32-DevKitC V4 (ESP32-WROOM-32D), 38 pins: J2 (left) and J3 (right), top
# to bottom with the antenna at the top and the micro-USB at the bottom
J2 = ["3V3", "EN", "36", "39", "34", "35", "32", "33", "25", "26", "27", "14", "12", "GND", "13", "9", "10", "11", "5V"]
J3 = ["GND", "23", "22", "1", "3", "21", "GND", "19", "18", "5", "17", "16", "4", "0", "2", "15", "8", "7", "6"]
NAMES = {"36": "VP", "39": "VN", "1": "TX", "3": "RX", "9": "SD2", "10": "SD3", "11": "CMD", "8": "SD1", "7": "SD0",
         "6": "CLK"}

def esp_label(n):
    return "GPIO%s/%s" % (n, NAMES[n]) if n in NAMES else fz.gpio(n)

def draw_esp32(p):
    w, h = p.bb_w, p.bb_h
    o = ["<rect x='0' y='0' width='%d' height='%d' rx='50' fill='#1d1d1f' stroke='#000' stroke-width='10'/>" % (w, h),
         "<rect x='170' y='40' width='%d' height='820' rx='16' fill='#2a3b8f'/>" % (w - 340),
         "<path d='M210 70 h%d v40 h-%d v40 h%d v40' fill='none' stroke='#d4af37' stroke-width='14'/>" % (w - 420, w - 420, w - 420),
         "<rect x='200' y='260' width='%d' height='560' rx='14' fill='#c9ccd1' stroke='#8d9096' stroke-width='8'/>" % (w - 400),
         txt(w / 2, 470, "ESP32-", 85, "#333"), txt(w / 2, 560, "WROOM-32D", 70, "#333"),
         txt(w / 2, 650, "4 MB", 60, "#333"),
         "<rect x='150' y='%d' width='150' height='110' rx='14' fill='#d9d9d9'/>" % (h - 330),
         "<rect x='%d' y='%d' width='150' height='110' rx='14' fill='#d9d9d9'/>" % (w - 300, h - 330),
         txt(225, h - 350, "EN", 50), txt(w - 225, h - 350, "BOOT", 50),
         "<rect x='%g' y='%d' width='300' height='150' rx='30' fill='#bfc3c7' stroke='#7c8085' stroke-width='8'/>" % (w / 2 - 150, h - 160),
         txt(w / 2, h - 190, "micro-USB", 45), txt(w / 2, h - 420, "ESP32-DevKitC", 58)]
    for nm, x, y in p.pins:
        lab = NAMES.get(nm, nm)
        o.append(txt(x + 60, y + 20, lab, 50, "#ffffff", "start") if x < w / 2 else txt(x - 60, y + 20, lab, 50, "#ffffff", "end"))
    return o

class Esp32(Part):
    def pin_label(self, nm):
        return esp_label(nm) if nm[0].isdigit() else nm

esp = Esp32(
    "esp32", "ESP32-DevKitC V4 (ESP32-WROOM-32D)", "U",
    "Espressif ESP32-DevKitC V4 with an ESP32-WROOM-32D (classic ESP32, 4 MB flash, no PSRAM), 38 pins: J2 on the left, "
    "J3 on the right, the micro-USB at the bottom.", "microcontroller board (esp32)",
    1100, 2300, draw_esp32, [(n, 50, 300 + i * 100) for i, n in enumerate(J2)] + [(n, 1050, 300 + i * 100) for i, n in enumerate(J3)],
    list(J2), list(J3), "ESP32-DevKitC (WROOM-32D)", 1500, buses=("GND",),
    exits=lambda nm, x, y: (-1, 0) if x < 550 else (1, 0))
esp.module_id = "cmesys_galagino_esp32"

def draw_tft9(p):
    w, h = p.bb_w, p.bb_h
    o = ["<rect x='0' y='0' width='%d' height='%d' rx='40' fill='#c0262d' stroke='#7d1418' stroke-width='10'/>" % (w, h),
         "<rect x='300' y='160' width='%d' height='%d' fill='#101820' stroke='#444' stroke-width='12'/>" % (w - 720, h - 320),
         txt((w - 120) / 2, h / 2 - 40, "2.8\" TFT SPI 240x320", 110, "#9fb3c8"),
         txt((w - 120) / 2, h / 2 + 100, "ILI9341", 90, "#9fb3c8")]
    for nm, x, y in p.pins:
        o.append(txt(x - 60, y + 20, nm, 50, "#ffffff", "end"))
    return o

TFT = ["VCC", "GND", "CS", "RESET", "DC/RS", "SDI(MOSI)", "SCK", "LED", "SDO(MISO)"]
tft = Part("tft", "2.8\" TFT SPI 240x320 (ILI9341)", "LCD",
           "A 2.8\" SPI module with an ILI9341 (no touch needed: its T_* pins stay unconnected).", "display (tft)",
           3400, 2200, draw_tft9, [(n, 3300, 700 + i * 100) for i, n in enumerate(TFT)], [], TFT,
           "TFT 2.8\" ILI9341", 1300, exits=lambda nm, x, y: (1, 0))
tft.module_id = "cmesys_galagino_tft"

def draw_sd(p):
    w, h = p.bb_w, p.bb_h
    o = ["<rect x='0' y='0' width='%d' height='%d' rx='30' fill='#2a6fb0' stroke='#173e63' stroke-width='10'/>" % (w, h),
         "<rect x='%g' y='60' width='560' height='520' rx='20' fill='#c9ccd1' stroke='#8d9096' stroke-width='10'/>" % (w / 2 - 280),
         txt(w / 2, 340, "microSD", 70, "#333")]
    o += [txt(x, y - 60, nm, 45, "#ffffff", rot=-90) for nm, x, y in p.pins]
    return o

SD = ["GND", "VCC", "MISO", "MOSI", "SCK", "CS"]
sd = Part("sd", "microSD card module (SPI)", "J", "A microSD module for SPI (with its 3.3 V regulator: VCC to 5V).",
          "storage (microSD)", 800, 1100, draw_sd, [(n, 150 + i * 100, 1020) for i, n in enumerate(SD)], SD, [],
          "microSD", 900)
sd.module_id = "cmesys_galagino_sd"

def draw_pam(p):
    w, h = p.bb_w, p.bb_h
    o = ["<rect x='0' y='0' width='%d' height='%d' rx='30' fill='#1f3f8f' stroke='#0f1f4f' stroke-width='10'/>" % (w, h),
         "<rect x='%g' y='260' width='180' height='180' fill='#222'/>" % (w / 2 - 90),
         txt(w / 2, 520, "PAM8302", 65), txt(w / 2, 590, "2.5 W mono", 45),
         "<rect x='%g' y='20' width='320' height='170' rx='10' fill='#1b8f3a' stroke='#0c4f1e' stroke-width='8'/>" % (w / 2 - 160)]
    for nm, x, y in p.pins:
        o.append(txt(x, y - 60, nm, 45, "#ffffff", rot=-90) if y > h / 2 else txt(x, y + 100, nm, 45, "#ffffff"))
    return o

PAM = ["A+", "A-", "SD", "VIN", "GND"]
pam = Part("pam", "PAM8302 amplifier", "AMP",
           "A PAM8302 mono class D amplifier board (2.5 W): the DAC's GPIO25 into A+, A- to GND, SD left open (on).",
           "audio amplifier", 700, 900, draw_pam,
           [(n, 150 + i * 100, 820) for i, n in enumerate(PAM)] + [("SPK+", 250, 100), ("SPK-", 450, 100)],
           PAM, ["SPK+", "SPK-"], "PAM8302", 900, exits=lambda nm, x, y: (0, 1) if y > 450 else (0, -1))
pam.module_id = "cmesys_galagino_pam"

spk, btn = fz.PARTS["spk"], fz.PARTS["btn"]
spk.module_id, btn.module_id = "cmesys_galagino_spk", "cmesys_galagino_btn"
fz.PARTS.clear()
fz.PARTS.update({"esp32": esp, "tft": tft, "sd": sd, "pam": pam, "spk": spk, "btn": btn})

# --- the nets
NETS = {}
def link(net, *ends):
    NETS.setdefault(net, []).extend(ends)

BUTTONS = [("UP", "PIN_BTN_UP"), ("DOWN", "PIN_BTN_DOWN"), ("LEFT", "PIN_BTN_LEFT"), ("RIGHT", "PIN_BTN_RIGHT"),
           ("FIRE", "PIN_BTN_FIRE"), ("START", "PIN_BTN_START"), ("COIN", "PIN_BOOT_BTN")]
link("5V", ("U1", "5V", 0), ("LCD1", "VCC", 0), ("SD1", "VCC", 0), ("AMP1", "VIN", 0))
link("GND", ("U1", "GND", 0), ("LCD1", "GND", 0), ("SD1", "GND", 0), ("AMP1", "GND", 0), ("AMP1", "A-", 0))
link("SPI_SCK", ("U1", gp("PIN_LCD_SCLK"), 0), ("LCD1", "SCK", 0), ("SD1", "SCK", 0))
link("SPI_MOSI", ("U1", gp("PIN_LCD_MOSI"), 0), ("LCD1", "SDI(MOSI)", 0), ("SD1", "MOSI", 0))
link("SD_MISO", ("U1", gp("PIN_SD_MISO"), 0), ("SD1", "MISO", 0))
link("SD_CS", ("U1", gp("PIN_SD_CS"), 0), ("SD1", "CS", 0))
link("LCD_CS", ("U1", gp("PIN_LCD_CS"), 0), ("LCD1", "CS", 0))
link("LCD_DC", ("U1", gp("PIN_LCD_DC"), 0), ("LCD1", "DC/RS", 0))
link("LCD_RST", ("U1", gp("PIN_LCD_RST"), 0), ("LCD1", "RESET", 0))
link("LCD_BL", ("U1", gp("PIN_LCD_BL"), 0), ("LCD1", "LED", 0))
link("AUDIO", ("U1", "25", 0), ("AMP1", "A+", 0))
for i, (b, pin) in enumerate(BUTTONS):
    link("BTN_" + b, ("U1", gp(pin), 0), ("S%d" % (i + 1), "1", 0))
    link("GND", ("S%d" % (i + 1), "2", 0))
DIRECT = [("SPK+", ("AMP1", "SPK+", 0), ("LS1", "+", 0)), ("SPK-", ("AMP1", "SPK-", 0), ("LS1", "-", 0))]

# instance -> (part, breadboard (x, y), schematic (x, y), pcb (x, y)) in inches
INST = {
    "U1": ("esp32", (5.2, 0.6), (4.1, 0.0), (5.0, 0.0)),
    "LCD1": ("tft", (0.0, 0.4), (0.0, 0.0), (0.0, 0.0)),
    "SD1": ("sd", (8.2, 0.2), (8.4, 0.0), (8.2, 0.2)),
    "AMP1": ("pam", (8.2, 1.9), (8.4, 1.0), (8.2, 1.9)),
    "LS1": ("spk", (9.4, 1.6), (11.0, 1.0), (9.4, 1.6)),
}
BTN_BB = {"UP": (5.0, 3.6), "LEFT": (4.4, 4.2), "RIGHT": (5.6, 4.2), "DOWN": (5.0, 4.8), "FIRE": (7.6, 4.2),
          "START": (6.6, 3.4), "COIN": (7.4, 3.4)}
for i, (b, pin) in enumerate(BUTTONS):
    INST["S%d" % (i + 1)] = ("btn", BTN_BB[b], (8.4 + (i % 2) * 2.3, 2.3 + (i // 2) * 0.6),
                             (5.0 + (i % 4) * 0.7, 3.0 + (i // 4) * 0.7))

fz.NETS, fz.DIRECT, fz.INST = NETS, DIRECT, INST
fz.BTN_TITLE = {"S%d" % (i + 1): b for i, (b, _) in enumerate(BUTTONS)}
fz.GND_LR = (0, 1)                          # (J2's GND, J3's top one)
fz.SKETCH_TITLE = "cMESYS on Galagino's build (ESP32-WROOM-32D)"

if __name__ == "__main__":
    fz.write(os.path.join(HERE, "cmesys_galagino.fzz"), "cmesys_galagino")
