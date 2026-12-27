#!/usr/bin/env python3
"""Writes the cMESYS ESP32-S3 kit as a Fritzing sketch (cmesys_s3kit.fzz next
to this file): its parts, the wires in the breadboard view and the schematic
with net labels. Pins from kit_pins.h.

Fritzing has no part for the ESP32-S3-DevKitC-1, the 2.8" TFT module or the
MAX98357A board, so the kit's parts are made here and travel inside the .fzz
(part.<id>.fzp and svg.<view>.<id>.svg, as Fritzing bundles its own): it
opens with nothing else installed. Each part has a breadboard picture, a
schematic symbol and a PCB footprint (0.1" headers).

The breadboard view has every wire (5V red, 3V3 orange, GND black). The
schematic view puts a short wire and a net label on each pin used: labels
with the same name are the same net (Fritzing joins them), so the symbols
stay apart and readable. The PCB view has the footprints only (its
ratsnest comes from the other two).

Units: the SVGs in mils (viewBox), the sketch in Fritzing's px (90 a inch)."""
import os
import re
import zipfile
from xml.sax.saxutils import escape

HERE = os.path.dirname(os.path.abspath(__file__))
P = {}
for line in open(os.path.join(HERE, "kit_pins.h")):
    m = re.match(r"#define (PIN_\w+)\s+(-?\d+)", line)
    if m:
        P[m.group(1)] = int(m.group(2))

PX = 0.09                                   # Fritzing px per mil (90 dpi)
FONT = "font-family='Droid Sans, DejaVu Sans, sans-serif'"

# ESP32-S3-DevKitC-1: J1 (left) and J3 (right), top to bottom (the USB ports at the bottom)
J1 = ["3V3", "3V3", "RST", "4", "5", "6", "7", "15", "16", "17", "18", "8", "3", "46", "9", "10", "11", "12",
      "13", "14", "5V", "GND"]
J3 = ["GND", "TX", "RX", "1", "2", "42", "41", "40", "39", "38", "37", "36", "35", "0", "45", "48", "47", "21",
      "20", "19", "GND", "GND"]

def gpio(n):
    return n if not n.isdigit() else "GPIO" + n

# ----------------------------------------------------------------------------
# The parts
# ----------------------------------------------------------------------------
class Part:
    """pins: [(name, bb_x, bb_y)] in mils (the breadboard picture's); sch: the
    schematic symbol's pins [(name, side 'L'/'R'/'T'/'B', index)]"""

    def __init__(self, key, title, label, desc, family, bb_w, bb_h, bb_draw, pins, sch_left, sch_right,
                 sch_title=None, sch_w=1400, buses=(), sch_draw=None, box=True, exits=None):
        self.key, self.title, self.label, self.desc, self.family = key, title, label, desc, family
        self.module_id = "cmesys_s3kit_" + key
        self.bb_w, self.bb_h, self.bb_draw = bb_w, bb_h, bb_draw
        self.pins = pins                    # breadboard: [(name, x, y)]
        self.names = [p[0] for p in pins]
        self.sch_left, self.sch_right = sch_left, sch_right
        self.sch_title = title if sch_title is None else sch_title
        self.box = box
        self.exits = exits or (lambda nm, x, y: (0, 1))   # breadboard: the way a wire leaves each pin
        self.sch_w = sch_w
        self.buses = buses
        self.sch_draw = sch_draw
        n = max(len(sch_left), len(sch_right), 1)
        self.sch_h = 300 + n * 100
        self.sch_pin = {}                   # name -> (x, y) of the pin's end (mils), 'L'/'R'
        for i, nm in enumerate(sch_left):
            if nm: self.sch_pin.setdefault(nm, []).append((0, 300 + i * 100, "L"))
        for i, nm in enumerate(sch_right):
            if nm: self.sch_pin.setdefault(nm, []).append((self.sch_w + 600, 300 + i * 100, "R"))

    def cid(self, idx):
        return "connector%d" % idx

    # --- breadboard picture
    def bb_svg(self):
        w, h = self.bb_w, self.bb_h
        out = ["<?xml version='1.0' encoding='UTF-8'?>",
               "<svg xmlns='http://www.w3.org/2000/svg' width='%gin' height='%gin' viewBox='0 0 %d %d'>" % (
                   w / 1000, h / 1000, w, h),
               "<g id='breadboard'>"]
        out += self.bb_draw(self)
        for i, (nm, x, y) in enumerate(self.pins):
            out.append("<rect id='connector%dpin' x='%g' y='%g' width='60' height='60' fill='#8c8c8c' "
                       "stroke='#5a5a5a' stroke-width='8'/>" % (i, x - 30, y - 30))
        out += ["</g>", "</svg>"]
        return "\n".join(out)

    # --- schematic symbol: pins of 300 mils every 100, the body between
    def sch_svg(self):
        bw = self.sch_w
        W, H = bw + 600, self.sch_h
        out = ["<?xml version='1.0' encoding='UTF-8'?>",
               "<svg xmlns='http://www.w3.org/2000/svg' width='%gin' height='%gin' viewBox='0 0 %d %d'>" % (
                   W / 1000, H / 1000, W, H),
               "<g id='schematic'>",
               ("<rect x='300' y='150' width='%d' height='%d' fill='#ffffff' stroke='#000000' stroke-width='10'/>" % (
                   bw, H - 200)) if self.box else "",
               "<text x='%d' y='120' %s font-size='80' text-anchor='middle' fill='#000000'>%s</text>" % (
                   W / 2, FONT, escape(self.sch_title))]
        if self.sch_draw:
            out += self.sch_draw(self, W, H)
        idx = {nm: i for i, nm in enumerate(self.names)}
        used = {}
        for side, lst in (("L", self.sch_left), ("R", self.sch_right)):
            for i, nm in enumerate(lst):
                if not nm: continue
                y = 300 + i * 100
                # (a name more than once: GND, 3V3 - the k-th one is the k-th pin of that name)
                k = used.get(nm, 0)
                used[nm] = k + 1
                ci = [j for j, n in enumerate(self.names) if n == nm][k]
                x0, x1 = (0, 300) if side == "L" else (bw + 300, bw + 600)
                tx = 330 if side == "L" else bw + 270
                anchor = "start" if side == "L" else "end"
                out.append("<line id='connector%dpin' x1='%d' y1='%d' x2='%d' y2='%d' stroke='#000000' "
                           "stroke-width='10'/>" % (ci, x0, y, x1, y))
                tx_end = x0 if side == "L" else x1
                out.append("<rect id='connector%dterminal' x='%d' y='%d' width='0.1' height='10' fill='none'/>" % (
                    ci, tx_end - (0 if side == "L" else 0), y - 5))
                if self.box:
                    out.append("<text x='%d' y='%d' %s font-size='60' text-anchor='%s' fill='#000000'>%s</text>" % (
                        tx, y + 20, FONT, anchor, escape(self.pin_label(nm))))
        out += ["</g>", "</svg>"]
        return "\n".join(out)

    def pin_label(self, nm):
        return gpio(nm) if self.key in ("devkit", "esp32") else nm

    # --- PCB: a 0.1" pad on each breadboard pin
    def pcb_svg(self):
        w, h = self.bb_w, self.bb_h
        out = ["<?xml version='1.0' encoding='UTF-8'?>",
               "<svg xmlns='http://www.w3.org/2000/svg' width='%gin' height='%gin' viewBox='0 0 %d %d'>" % (
                   w / 1000, h / 1000, w, h),
               "<g id='silkscreen'><rect x='10' y='10' width='%d' height='%d' fill='none' stroke='#ffffff' "
               "stroke-width='10'/></g>" % (w - 20, h - 20),
               "<g id='copper1'><g id='copper0'>"]
        for i, (nm, x, y) in enumerate(self.pins):
            out.append("<circle id='connector%dpin' cx='%g' cy='%g' r='30' fill='none' stroke='#f7bd13' "
                       "stroke-width='20'/>" % (i, x, y))
        out += ["</g></g>", "</svg>"]
        return "\n".join(out)

    def fzp(self):
        # (a name of its own for each view: Fritzing 1.0.1 takes, for one
        # view's image, every bundled SVG whose name contains it)
        img = self.module_id
        out = ["<?xml version='1.0' encoding='UTF-8'?>",
               "<module fritzingVersion='0.9.6' moduleId='%s'>" % self.module_id,
               " <version>1</version>",
               " <author>cMESYS (gen_fritzing.py)</author>",
               " <title>%s</title>" % escape(self.title),
               " <label>%s</label>" % self.label,
               " <date>2026-12-27</date>",
               " <tags><tag>cMESYS</tag><tag>ESP32-S3 kit</tag></tags>",
               " <properties><property name='family'>%s</property><property name='part'>%s</property></properties>" % (
                   escape(self.family), escape(self.title)),
               " <description>%s</description>" % escape(self.desc),
               " <views>",
               "  <iconView><layers image='icon/%s_icon.svg'><layer layerId='icon'/></layers></iconView>" % img,
               "  <breadboardView><layers image='breadboard/%s_bb.svg'><layer layerId='breadboard'/></layers></breadboardView>" % img,
               "  <schematicView><layers image='schematic/%s_sch.svg'><layer layerId='schematic'/></layers></schematicView>" % img,
               "  <pcbView><layers image='pcb/%s_pcb.svg'><layer layerId='copper0'/><layer layerId='silkscreen'/>"
               "<layer layerId='copper1'/></layers></pcbView>" % img,
               " </views>",
               " <connectors>"]
        for i, nm in enumerate(self.names):
            out.append("  <connector id='connector%d' name='%s' type='male'><description>%s</description><views>"
                       "<breadboardView><p layer='breadboard' svgId='connector%dpin'/></breadboardView>"
                       "<schematicView><p layer='schematic' svgId='connector%dpin' terminalId='connector%dterminal'/>"
                       "</schematicView>"
                       "<pcbView><p layer='copper0' svgId='connector%dpin'/><p layer='copper1' svgId='connector%dpin'/>"
                       "</pcbView></views></connector>" % (i, escape(self.pin_label(nm)), escape(self.pin_label(nm)),
                                                          i, i, i, i, i))
        out.append(" </connectors>")
        if self.buses:
            out.append(" <buses>")
            for b in self.buses:
                out.append("  <bus id='%s'>%s</bus>" % (b, "".join(
                    "<nodeMember connectorId='connector%d'/>" % i for i, n in enumerate(self.names) if n == b)))
            out.append(" </buses>")
        out.append("</module>")
        return "\n".join(out)

# --- the pictures
def txt(x, y, s, size=60, colour="#ffffff", anchor="middle", weight="normal", rot=None):
    t = " transform='rotate(%d %g %g)'" % (rot, x, y) if rot is not None else ""
    return "<text x='%g' y='%g' %s font-size='%g' font-weight='%s' text-anchor='%s' fill='%s'%s>%s</text>" % (
        x, y, FONT, size, weight, anchor, colour, t, escape(s))

def draw_devkit(p):
    w, h = p.bb_w, p.bb_h
    o = ["<rect x='0' y='0' width='%d' height='%d' rx='60' fill='#1d1d1f' stroke='#000' stroke-width='10'/>" % (w, h),
         # the WROOM-1 module: its can and its antenna
         "<rect x='170' y='60' width='%d' height='720' rx='20' fill='#2a7b4f'/>" % (w - 340),
         "<rect x='210' y='250' width='%d' height='500' rx='16' fill='#c9ccd1' stroke='#8d9096' stroke-width='8'/>" % (w - 420),
         "<path d='M230 90 h%d v40 h-%d v40 h%d v40' fill='none' stroke='#d4af37' stroke-width='14'/>" % (w - 460, w - 460, w - 460),
         txt(w / 2, 470, "ESP32-S3", 90, "#333"), txt(w / 2, 570, "WROOM-1", 70, "#333"), txt(w / 2, 660, "N16R8", 70, "#333"),
         # BOOT / RST buttons, the RGB LED, the two USB-C ports
         "<rect x='160' y='%d' width='150' height='110' rx='14' fill='#d9d9d9'/>" % (h - 520),
         "<rect x='%d' y='%d' width='150' height='110' rx='14' fill='#d9d9d9'/>" % (w - 310, h - 520),
         txt(235, h - 540, "BOOT", 50), txt(w - 235, h - 540, "RST", 50),
         "<circle cx='%g' cy='%d' r='34' fill='#f4f4f4'/>" % (w / 2, h - 470),
         "<rect x='170' y='%d' width='260' height='150' rx='40' fill='#bfc3c7' stroke='#7c8085' stroke-width='8'/>" % (h - 170),
         "<rect x='%d' y='%d' width='260' height='150' rx='40' fill='#bfc3c7' stroke='#7c8085' stroke-width='8'/>" % (w - 430, h - 170),
         txt(300, h - 190, "UART", 50), txt(w - 300, h - 190, "USB", 50),
         txt(w / 2, h - 300, "ESP32-S3-DevKitC-1", 58)]
    for nm, x, y in p.pins:
        lab = nm if nm in ("3V3", "RST", "5V", "GND", "TX", "RX") else nm
        if x < w / 2:
            o.append(txt(x + 60, y + 20, lab, 50, "#ffffff", "start"))
        else:
            o.append(txt(x - 60, y + 20, lab, 50, "#ffffff", "end"))
    return o

def draw_tft(p):
    w, h = p.bb_w, p.bb_h
    o = ["<rect x='0' y='0' width='%d' height='%d' rx='40' fill='#c0262d' stroke='#7d1418' stroke-width='10'/>" % (w, h),
         "<rect x='420' y='160' width='%d' height='%d' fill='#101820' stroke='#444' stroke-width='12'/>" % (w - 840, h - 320),
         txt(w / 2, h / 2 - 60, "2.8\" TFT SPI 240x320", 110, "#9fb3c8"),
         txt(w / 2, h / 2 + 80, "ILI9341 + XPT2046 touch", 80, "#9fb3c8"),
         # the microSD slot
         "<rect x='80' y='%d' width='260' height='%d' rx='12' fill='#bfc3c7' stroke='#7c8085' stroke-width='8'/>" % (h / 2 - 300, 600),
         txt(210, h / 2 + 20, "microSD", 50, "#333", rot=-90)]
    for nm, x, y in p.pins:
        if x > w / 2:
            o.append(txt(x - 60, y + 20, nm, 50, "#ffffff", "end"))
        else:
            o.append(txt(x + 60, y + 20, nm, 50, "#ffffff", "start"))
    return o

def draw_amp(p):
    w, h = p.bb_w, p.bb_h
    o = ["<rect x='0' y='0' width='%d' height='%d' rx='40' fill='#1f3f8f' stroke='#0f1f4f' stroke-width='10'/>" % (w, h),
         "<rect x='%g' y='300' width='220' height='220' fill='#222'/>" % (w / 2 - 110),
         txt(w / 2, 600, "MAX98357A", 70), txt(w / 2, 680, "I2S 3W", 55),
         # the speaker's terminal block
         "<rect x='%g' y='20' width='360' height='200' rx='10' fill='#1b8f3a' stroke='#0c4f1e' stroke-width='8'/>" % (w / 2 - 180)]
    for nm, x, y in p.pins:
        o.append(txt(x, y - 60 if y > h / 2 else y + 90, nm, 45, "#ffffff", rot=-90 if y > h / 2 else None))
    return o

def draw_speaker(p):
    w, h = p.bb_w, p.bb_h
    return ["<circle cx='%g' cy='%g' r='%g' fill='#2b2b2b' stroke='#111' stroke-width='12'/>" % (w / 2, 500, 480),
            "<circle cx='%g' cy='%g' r='%g' fill='#3d3d3d' stroke='#555' stroke-width='10'/>" % (w / 2, 500, 300),
            "<circle cx='%g' cy='%g' r='%g' fill='#555'/>" % (w / 2, 500, 110),
            txt(w / 2, 900, "4-8 Ω 3 W", 60),
            "<rect x='%g' y='980' width='%g' height='160' fill='#d9d9d9'/>" % (w / 2 - 250, 500)] + \
           [txt(x, y + 120, nm, 60, "#000") for nm, x, y in p.pins]

def draw_usb(p):
    w, h = p.bb_w, p.bb_h
    return ["<rect x='0' y='0' width='%d' height='%d' rx='30' fill='#6b2f8f' stroke='#3d1a52' stroke-width='10'/>" % (w, h),
            "<rect x='%g' y='40' width='560' height='240' rx='10' fill='#c9ccd1' stroke='#8d9096' stroke-width='10'/>" % (w / 2 - 280),
            "<rect x='%g' y='120' width='420' height='80' fill='#f4f4f4'/>" % (w / 2 - 210),
            txt(w / 2, 360, "USB-A host", 60)] + \
           [txt(x, y - 60, nm, 45, "#ffffff", rot=-90) for nm, x, y in p.pins]

def draw_button(p):
    w, h = p.bb_w, p.bb_h
    return ["<rect x='0' y='0' width='%d' height='%d' rx='30' fill='#3a3a3a' stroke='#111' stroke-width='10'/>" % (w, h),
            "<circle cx='%g' cy='%g' r='150' fill='#111' stroke='#666' stroke-width='12'/>" % (w / 2, 230)]

def sch_speaker(p, W, H):
    cx = 300 + p.sch_w / 2
    return ["<path d='M%g %g h80 v160 h-80 z M%g %g l120 -100 v360 l-120 -100' fill='none' stroke='#000' stroke-width='10'/>" % (
        cx - 80, 270, cx, 270)]

def sch_button(p, W, H):
    r = p.sch_w + 300
    return ["<circle cx='330' cy='300' r='22' fill='none' stroke='#000' stroke-width='10'/>",
            "<circle cx='%g' cy='300' r='22' fill='none' stroke='#000' stroke-width='10'/>" % (r - 30),
            "<line x1='345' y1='280' x2='%g' y2='215' stroke='#000' stroke-width='10'/>" % (r - 20),
            "<line x1='%g' y1='150' x2='%g' y2='245' stroke='#000' stroke-width='10'/>" % (W / 2, W / 2),
            "<line x1='%g' y1='150' x2='%g' y2='150' stroke='#000' stroke-width='10'/>" % (W / 2 - 80, W / 2 + 80)]

PARTS = {}

def devkit_pins():
    pins = []
    for i, n in enumerate(J1):
        pins.append((n, 50, 300 + i * 100))
    for i, n in enumerate(J3):
        pins.append((n, 1050, 300 + i * 100))
    return pins

PARTS["devkit"] = Part(
    "devkit", "ESP32-S3-DevKitC-1 N16R8", "U", "Espressif ESP32-S3-DevKitC-1 (N16R8: 16 MB flash, 8 MB octal PSRAM). "
    "J1 on the left, J3 on the right, the USB ports at the bottom.", "microcontroller board (esp32-s3)",
    1100, 2700, draw_devkit, devkit_pins(),
    list(J1), list(J3), "ESP32-S3-DevKitC-1", 1400, buses=("GND", "3V3"),
    exits=lambda nm, x, y: (-1, 0) if x < 550 else (1, 0))

TFT_L = ["VCC", "GND", "CS", "RESET", "DC/RS", "SDI(MOSI)", "SCK", "LED", "SDO(MISO)", "T_CLK", "T_CS", "T_DIN",
         "T_DO", "T_IRQ"]
TFT_SD = ["SD_CS", "SD_MOSI", "SD_MISO", "SD_SCK"]
PARTS["tft"] = Part(
    "tft", "2.8\" TFT SPI 240x320 (ILI9341, touch, microSD)", "LCD",
    "The red 2.8\" SPI module: ILI9341 display, XPT2046 touch and a microSD slot (its SD_* pins).", "display (tft)",
    3600, 2400, draw_tft,
    [(n, 3500, 500 + i * 100) for i, n in enumerate(TFT_L)] + [(n, 100, 900 + i * 100) for i, n in enumerate(TFT_SD)],
    [], TFT_L + [""] + TFT_SD, "TFT 2.8\" ILI9341 + XPT2046 + microSD", 1500,
    exits=lambda nm, x, y: (1, 0) if x > 1800 else (-1, 0))

AMP = ["LRC", "BCLK", "DIN", "GAIN", "SD", "GND", "VIN"]
PARTS["amp"] = Part(
    "amp", "MAX98357A I2S amplifier", "AMP", "MAX98357A I2S class D mono amplifier board (3 W): SD to VIN = (L+R)/2, "
    "GAIN open = 9 dB.", "audio amplifier",
    900, 1000, draw_amp, [(n, 150 + i * 100, 920) for i, n in enumerate(AMP)] + [("SPK+", 350, 120), ("SPK-", 550, 120)],
    AMP, ["SPK+", "SPK-"], "MAX98357A", 1100,
    exits=lambda nm, x, y: (0, 1) if y > 500 else (0, -1))

PARTS["spk"] = Part(
    "spk", "Speaker 4-8 ohm", "LS", "A 4 to 8 ohm speaker, 2-3 W.", "speaker",
    1000, 1150, draw_speaker, [("+", 350, 1060), ("-", 650, 1060)], ["+", "-"], [], "Speaker", 500,
    sch_draw=sch_speaker, box=False)

USB = ["VBUS", "D-", "D+", "GND"]
PARTS["usb"] = Part(
    "usb", "USB-A female breakout", "J", "USB-A female socket on a breakout board: the kit's USB host (keyboard / mouse).",
    "connector (usb)", 800, 700, draw_usb, [(n, 250 + i * 100, 620) for i, n in enumerate(USB)], USB, [],
    "USB-A (host)", 900)

PARTS["btn"] = Part(
    "btn", "Pushbutton (to GND)", "S", "A 6x6 or 12x12 mm pushbutton, between a GPIO (internal pull-up) and GND.",
    "switch (pushbutton)", 500, 500, draw_button, [("1", 100, 450), ("2", 400, 450)], ["1"], ["2"], "", 400,
    sch_draw=sch_button, box=False)

# ----------------------------------------------------------------------------
# The kit: instances and nets (pins from kit_pins.h)
# ----------------------------------------------------------------------------
def gp(name):
    return str(P[name])

# net -> [(instance, pin name, k-th pin of that name)]
NETS = {}
def link(net, *ends):
    NETS.setdefault(net, []).extend(ends)

BUTTONS = [("UP", "PIN_BTN_UP"), ("DOWN", "PIN_BTN_DOWN"), ("LEFT", "PIN_BTN_LEFT"), ("RIGHT", "PIN_BTN_RIGHT"),
           ("A", "PIN_BTN_A"), ("B", "PIN_BTN_B"), ("X", "PIN_BTN_X"), ("Y", "PIN_BTN_Y"), ("START", "PIN_BTN_START")]

link("5V", ("U1", "5V", 0), ("LCD1", "VCC", 0), ("AMP1", "VIN", 0), ("AMP1", "SD", 0), ("J1", "VBUS", 0))
link("3V3", ("U1", "3V3", 0), ("LCD1", "RESET", 0))
link("GND", ("U1", "GND", 0), ("LCD1", "GND", 0), ("AMP1", "GND", 0), ("J1", "GND", 0))
link("LCD_CS", ("U1", gp("PIN_LCD_CS"), 0), ("LCD1", "CS", 0))
link("LCD_DC", ("U1", gp("PIN_LCD_DC"), 0), ("LCD1", "DC/RS", 0))
link("LCD_MOSI", ("U1", gp("PIN_LCD_MOSI"), 0), ("LCD1", "SDI(MOSI)", 0))
link("LCD_SCK", ("U1", gp("PIN_LCD_SCLK"), 0), ("LCD1", "SCK", 0))
link("LCD_BL", ("U1", gp("PIN_LCD_BL"), 0), ("LCD1", "LED", 0))
link("T_CLK", ("U1", gp("PIN_T_CLK"), 0), ("LCD1", "T_CLK", 0))
link("T_CS", ("U1", gp("PIN_T_CS"), 0), ("LCD1", "T_CS", 0))
link("T_DIN", ("U1", gp("PIN_T_MOSI"), 0), ("LCD1", "T_DIN", 0))
link("T_DO", ("U1", gp("PIN_T_MISO"), 0), ("LCD1", "T_DO", 0))
link("SD_CS", ("U1", gp("PIN_SD_CS"), 0), ("LCD1", "SD_CS", 0))
link("SD_MOSI", ("U1", gp("PIN_SD_MOSI"), 0), ("LCD1", "SD_MOSI", 0))
link("SD_MISO", ("U1", gp("PIN_SD_MISO"), 0), ("LCD1", "SD_MISO", 0))
link("SD_SCK", ("U1", gp("PIN_SD_SCK"), 0), ("LCD1", "SD_SCK", 0))
link("I2S_BCLK", ("U1", gp("PIN_I2S_BCLK"), 0), ("AMP1", "BCLK", 0))
link("I2S_LRC", ("U1", gp("PIN_I2S_LRCK"), 0), ("AMP1", "LRC", 0))
link("I2S_DIN", ("U1", gp("PIN_I2S_DOUT"), 0), ("AMP1", "DIN", 0))
link("USB_D-", ("U1", "19", 0), ("J1", "D-", 0))
link("USB_D+", ("U1", "20", 0), ("J1", "D+", 0))
for i, (b, pin) in enumerate(BUTTONS):
    link("BTN_" + b, ("U1", gp(pin), 0), ("S%d" % (i + 1), "1", 0))
    link("GND", ("S%d" % (i + 1), "2", 0))
DIRECT = [("SPK+", ("AMP1", "SPK+", 0), ("LS1", "+", 0)), ("SPK-", ("AMP1", "SPK-", 0), ("LS1", "-", 0))]

# instance -> (part, breadboard (x, y) in inches, schematic (x, y), pcb (x, y), title)
INST = {
    "U1": ("devkit", (5.6, 0.6), (3.9, 0.0), (5.0, 0.0)),
    "LCD1": ("tft", (0.0, 0.3), (0.0, 0.0), (0.0, 0.0)),
    "AMP1": ("amp", (8.6, 0.2), (7.6, 0.0), (8.6, 0.2)),
    "LS1": ("spk", (10.2, 0.0), (10.4, 0.0), (10.2, 0.0)),
    "J1": ("usb", (8.6, 2.0), (7.6, 1.5), (8.6, 2.0)),
}
BTN_BB = {"UP": (6.2, 4.0), "LEFT": (5.6, 4.6), "RIGHT": (6.8, 4.6), "DOWN": (6.2, 5.2),
          "Y": (9.0, 4.0), "X": (8.4, 4.6), "A": (9.6, 4.6), "B": (9.0, 5.2), "START": (7.6, 5.6)}
for i, (b, pin) in enumerate(BUTTONS):
    INST["S%d" % (i + 1)] = ("btn", BTN_BB[b], (7.6 + (i % 3) * 2.3, 2.9 + (i // 3) * 0.6),
                             (5.6 + (i % 5) * 0.7, 3.4 + (i // 5) * 0.7))
BTN_TITLE = {"S%d" % (i + 1): b for i, (b, _) in enumerate(BUTTONS)}

SKETCH_TITLE = "cMESYS ESP32-S3 kit"
GND_LR = (0, 3)                             # the DevKit's GND pins (k-th of the name) for the breadboard wires: left, right
COLOURS = {"5V": "#d81111", "3V3": "#f28a00", "GND": "#404040"}
PALETTE = ["#418dd9", "#8c3b00", "#25cc35", "#ab58a2", "#bf9f00", "#00a3a3", "#e86a92", "#5555ff"]

# ----------------------------------------------------------------------------
# The sketch
# ----------------------------------------------------------------------------
class Sketch:
    def __init__(self):
        self.idx = 1000
        self.inst = {}                      # name -> modelIndex
        self.parts_xml = []                 # instance XML, by name (filled at the end: connects)
        self.conn = {}                      # (inst, connector, view) -> [(wire modelIndex, wire end, wire layer)]
        self.wires = []
        self.z = 3.5

    def new_index(self):
        self.idx += 1
        return self.idx

    def pin(self, inst, name, k=0):
        part = PARTS[INST[inst][0]]
        ids = [i for i, n in enumerate(part.names) if n == name]
        return ids[k]

    def bb_xy(self, inst, ci):
        part = PARTS[INST[inst][0]]
        x0, y0 = INST[inst][1]
        _, px, py = part.pins[ci]
        return x0 * 90 + px * PX, y0 * 90 + py * PX

    def sch_xy(self, inst, ci):
        part = PARTS[INST[inst][0]]
        x0, y0 = INST[inst][2]
        nm = part.names[ci]
        k = [i for i, n in enumerate(part.names) if n == nm].index(ci)
        x, y, side = part.sch_pin[nm][k]
        return x0 * 90 + x * PX, y0 * 90 + y * PX, side

    def exit(self, inst, ci):
        part = PARTS[INST[inst][0]]
        nm, x, y = part.pins[ci]
        return part.exits(nm, x, y)

    def bb(self, a, b, colour):
        """a breadboard wire between two (instance, connector index), curved
        out of each pin the way its part says"""
        pa, pb = self.bb_xy(*a), self.bb_xy(*b)
        da, db = self.exit(*a), self.exit(*b)
        dx, dy = pb[0] - pa[0], pb[1] - pa[1]
        if (da[0] < 0 and db[0] > 0 and pa[0] < pb[0]) or (da[0] > 0 and db[0] < 0 and pa[0] > pb[0]):
            # (pins facing away from each other, as the TFT's SD_* and J3: over the top)
            top = min(pa[1], pb[1]) - 240
            c0, c1 = (da[0] * 200, top - pa[1]), (dx + db[0] * 200, top - pa[1])
        else:
            k = max(40.0, min(220.0, 0.35 * (dx * dx + dy * dy) ** 0.5))
            c0, c1 = (da[0] * k, da[1] * k), (dx + db[0] * k, dy + db[1] * k)
        return self.wire("bb", pa, pb, colour,
                         [(self.inst[a[0]], "connector%d" % a[1], "breadboard"),
                          (self.inst[b[0]], "connector%d" % b[1], "breadboard")], (c0, c1))

    def wire(self, view, a, b, colour, ends, bezier=None):
        """ends: [(modelIndex, connector id, its layer)] for the two ends"""
        mi = self.new_index()
        layer = "breadboardWire" if view == "bb" else "schematicTrace"
        vtag = "breadboardView" if view == "bb" else "schematicView"
        flags = 64 if view == "bb" else 128
        mils = 22.2222 if view == "bb" else 9.7222
        self.z += 0.0001
        x, y = a
        cx = []
        for e, (target, cidx, tlayer) in enumerate(ends):
            cx.append("<connector connectorId='connector%d' layer='%s'><geometry x='0' y='0'/><connects>"
                      "<connect connectorId='%s' modelIndex='%d' layer='%s'/></connects></connector>" % (
                          e, layer, cidx, target, tlayer))
            self.conn.setdefault((target, cidx, vtag), []).append((mi, "connector%d" % e, layer))
        self.wires.append(
            "<instance moduleIdRef='WireModuleID' modelIndex='%d' path=':/resources/parts/core/wire.fzp'>"
            "<title>Wire%d</title><views><%s layer='%s'>"
            "<geometry z='%.4f' x='%.3f' y='%.3f' x1='0' y1='0' x2='%.3f' y2='%.3f' wireFlags='%d'/>"
            "<wireExtras mils='%g' color='%s' opacity='1' banded='0'>%s</wireExtras><connectors>%s</connectors></%s></views></instance>" % (
                mi, mi, vtag, layer, self.z, x, y, b[0] - x, b[1] - y, flags, mils, colour,
                "<bezier><cp0 x='%.3f' y='%.3f'/><cp1 x='%.3f' y='%.3f'/></bezier>" % (
                    bezier[0][0], bezier[0][1], bezier[1][0], bezier[1][1]) if bezier else "",
                "".join(cx), vtag))
        return mi

def label_width(text):
    # (Fritzing's net label: Noto Sans at 66.7 mils, padding 16.7 + arrow 50; about 37 mils a character)
    tw = len(text) * 37
    import math
    return (math.ceil((tw - 16.7) / 50) * 50 + 50 + 33.3) * PX

def build():
    sk = Sketch()
    for name in INST:
        sk.inst[name] = sk.new_index()
    labels = []                             # (modelIndex, text, x, y, left)

    # breadboard wires: each net as a chain from its first end, nearest first
    ci_net = 0
    for net, ends in list(NETS.items()):
        colour = COLOURS.get(net, PALETTE[ci_net % len(PALETTE)])
        if net not in COLOURS: ci_net += 1
        pts = [(inst, sk.pin(inst, nm, k)) for inst, nm, k in ends]
        if net == "GND":
            # the DevKit's GND for the TFT / amp / USB (J1's bottom one), the buttons chained, to J3's bottom one
            gnd_l = (("U1", sk.pin("U1", "GND", GND_LR[0])))
            gnd_r = (("U1", sk.pin("U1", "GND", GND_LR[1])))
            for inst, ci in pts:
                if inst == "U1": continue
                src = gnd_r if INST[inst][1][0] > INST["U1"][1][0] else gnd_l
                if inst in BTN_TITLE:
                    continue
                sk.bb(src, (inst, ci), colour)
            btns = [p for p in pts if p[0] in BTN_TITLE]
            prev = gnd_r
            for inst, ci in sorted(btns, key=lambda p: (INST[p[0]][1][1], INST[p[0]][1][0])):
                sk.bb(prev, (inst, ci), colour)
                prev = (inst, ci)
            continue
        first = pts[0]
        for p in pts[1:]:
            sk.bb(first, p, colour)
    for net, a, b in DIRECT:
        pa, pb = (a[0], sk.pin(*a)), (b[0], sk.pin(*b))
        sk.bb(pa, pb, "#202020")

    # schematic: a 0.2" wire and a net label on each pin of a net; the speaker wired straight
    STUB = 200 * PX
    for net, ends in NETS.items():
        for inst, nm, k in ends:
            ci = sk.pin(inst, nm, k)
            x, y, side = sk.sch_xy(inst, ci)
            x2 = x + STUB if side == "R" else x - STUB
            lm = sk.new_index()
            w = label_width(net)
            left = side == "L"
            lx = x2 - w if left else x2
            labels.append((lm, net, lx, y - 4.5, left))
            sk.wire("sch", (x, y), (x2, y), "#404040",
                    [(sk.inst[inst], "connector%d" % ci, "schematic"), (lm, "connector0", "schematic")])
    for net, a, b in DIRECT:
        pa, pb = (a[0], sk.pin(*a)), (b[0], sk.pin(*b))
        xa, ya, _ = sk.sch_xy(*pa)
        xb, yb, _ = sk.sch_xy(*pb)
        sk.wire("sch", (xa, ya), (xb, yb), "#404040",
                [(sk.inst[pa[0]], "connector%d" % pa[1], "schematic"), (sk.inst[pb[0]], "connector%d" % pb[1], "schematic")])

    # the instances, with their connections
    out = []
    z = 2.5
    for name, (pk, bb, sch, pcb) in INST.items():
        part = PARTS[pk]
        mi = sk.inst[name]
        z += 0.001
        views = []
        for vtag, layer, (x, y) in (("breadboardView", "breadboard", bb), ("schematicView", "schematic", sch),
                                    ("pcbView", "copper0", pcb)):
            cons = []
            for ci in range(len(part.names)):
                ws = sk.conn.get((mi, "connector%d" % ci, vtag), [])
                if not ws: continue
                cons.append("<connector connectorId='connector%d' layer='%s'><geometry x='0' y='0'/><connects>%s"
                            "</connects></connector>" % (ci, layer, "".join(
                                "<connect connectorId='%s' modelIndex='%d' layer='%s'/>" % (we, wm, wl) for wm, we, wl in ws)))
            views.append("<%s layer='%s'><geometry z='%.3f' x='%.3f' y='%.3f'/>%s</%s>" % (
                vtag, layer, z, x * 90, y * 90, "<connectors>%s</connectors>" % "".join(cons) if cons else "", vtag))
        title = name if name not in BTN_TITLE else "S%s %s" % (name[1:], BTN_TITLE[name])
        out.append("<instance moduleIdRef='%s' modelIndex='%d' path='%s.fzp'><title>%s</title><views>%s</views></instance>" % (
            part.module_id, mi, part.module_id, escape(title), "".join(views)))
    for lm, text, x, y, left in labels:
        ws = sk.conn.get((lm, "connector0", "schematicView"), [])
        cons = "".join("<connect connectorId='%s' modelIndex='%d' layer='%s'/>" % (we, wm, wl) for wm, we, wl in ws)
        mod = "LeftNetLabelModuleID" if left else "NetLabelModuleID"
        path = ":/resources/parts/core/netlabel_left.fzp" if left else ":/resources/parts/core/netlabel.fzp"
        out.append("<instance moduleIdRef='%s' modelIndex='%d' path='%s'><property name='label' value='%s'/>"
                   "<title>%s</title><views><schematicView layer='schematic'><geometry z='%.3f' x='%.3f' y='%.3f'/>"
                   "<connectors><connector connectorId='connector0' layer='schematic'><geometry x='0' y='0'/>"
                   "<connects>%s</connects></connector></connectors></schematicView></views></instance>" % (
                       mod, lm, path, escape(text), escape(text), 2.6, x, y, cons))
    fz = ["<?xml version='1.0' encoding='UTF-8'?>",
          "<module fritzingVersion='1.0.1' icon=''>",
          "<title>%s</title>" % escape(SKETCH_TITLE),
          "<views>",
          "<view name='breadboardView' backgroundColor='#ffffff' gridSize='0.1in' showGrid='1' alignToGrid='1' viewFromBelow='0'/>",
          "<view name='schematicView' backgroundColor='#ffffff' gridSize='0.1in' showGrid='1' alignToGrid='1' viewFromBelow='0'/>",
          "<view name='pcbView' backgroundColor='#333333' gridSize='0.05in' showGrid='1' alignToGrid='1' viewFromBelow='0'/>",
          "</views>",
          "<instances>"] + out + sk.wires + ["</instances>", "</module>"]
    return "\n".join(fz)

def write(dst, title="cmesys_s3kit"):
    """the .fzz: the sketch and every part of PARTS (used by
    ports/esp32-galagino/gen_fritzing.py too, with its own PARTS / INST / NETS)"""
    with zipfile.ZipFile(dst, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr(title + ".fz", build())
        for p in PARTS.values():
            z.writestr("part.%s.fzp" % p.module_id, p.fzp())
            z.writestr("svg.icon.%s_icon.svg" % p.module_id, p.bb_svg().replace("id='breadboard'", "id='icon'"))
            z.writestr("svg.breadboard.%s_bb.svg" % p.module_id, p.bb_svg())
            z.writestr("svg.schematic.%s_sch.svg" % p.module_id, p.sch_svg())
            z.writestr("svg.pcb.%s_pcb.svg" % p.module_id, p.pcb_svg())
    print("wrote", dst, "-", sum(len(v) for v in NETS.values()), "net ends")

if __name__ == "__main__":
    write(os.path.join(HERE, "cmesys_s3kit.fzz"))
