#!/usr/bin/env python3
"""Writes the cMESYS ESP32-S3 kit as a Cirkit Designer project (cmesys_s3kit.ckt
next to this file): every part and every wire of the kit, pins from kit_pins.h.

A .ckt is a zip: cirkitFile.json (the parts placed, their pins, the wires and
the nets), jsons/user_defined.json (the parts themselves: picture, size and
pins) and images/. The kit's parts are defined here, as "user defined" parts
with their own drawings, so the file needs nothing from Cirkit's library.
Units: a part's size and pins in mils (y up from its bottom edge); on the
canvas 0.15 px a mil, a part placed by its centre."""
import io
import json
import os
import re
import uuid
import zipfile

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
P = {}
for line in open(os.path.join(HERE, "kit_pins.h")):
    m = re.match(r"#define (PIN_\w+)\s+(-?\d+)", line)
    if m:
        P[m.group(1)] = int(m.group(2))

PX = 0.15                                   # canvas px per mil
IMG = 0.5                                   # picture px per mil
NS = uuid.UUID("6f1c2f9e-5d3b-4c8e-9a61-2b7d0e4c8a10")      # (stable ids: the same file each run)

def uid(name):
    return str(uuid.uuid5(NS, name))

def font(px):
    for f in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"):
        if os.path.exists(f):
            return ImageFont.truetype(f, px)
    return ImageFont.load_default()

# ----------------------------------------------------------------------------
# The parts: size (mils), pins [(label, x, y)] (mils, y up), how to draw it
# ----------------------------------------------------------------------------
J1 = ["3V3", "3V3", "RST", "4", "5", "6", "7", "15", "16", "17", "18", "8", "3", "46", "9", "10", "11", "12",
      "13", "14", "5V", "G"]
J3 = ["G", "TX", "RX", "1", "2", "42", "41", "40", "39", "38", "37", "36", "35", "0", "45", "48", "47", "21",
      "20", "19", "G", "G"]

def name_of(p):
    return p if not p.isdigit() else "GPIO" + p

parts = {}

def part(key, title, desc, w, h, pins, draw):
    parts[key] = {"title": title, "desc": desc, "w": w, "h": h, "pins": pins, "draw": draw, "id": uid("part-" + key)}

def canvas(w, h, colour):
    im = Image.new("RGBA", (int(w * IMG), int(h * IMG)), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([1, 1, im.width - 2, im.height - 2], radius=int(40 * IMG), fill=colour, outline=(20, 20, 20, 255),
                        width=3)
    return im, d

def at(x, y, h):                            # mils (y up) -> picture px
    return x * IMG, (h - y) * IMG

def header(d, pins, h, label_side, size=26):
    f = font(size)
    for lab, x, y in pins:
        cx, cy = at(x, y, h)
        r = 28 * IMG
        d.rectangle([cx - r, cy - r, cx + r, cy + r], fill=(40, 40, 40, 255))
        d.ellipse([cx - r * 0.55, cy - r * 0.55, cx + r * 0.55, cy + r * 0.55], fill=(212, 175, 55, 255))
        tw = d.textlength(lab, font=f)
        if label_side == "r":
            d.text((cx + 40 * IMG, cy - size / 2), lab, font=f, fill=(255, 255, 255, 255))
        elif label_side == "l":
            d.text((cx - 40 * IMG - tw, cy - size / 2), lab, font=f, fill=(255, 255, 255, 255))
        elif label_side == "d":
            d.text((cx - tw / 2, cy + 36 * IMG), lab, font=f, fill=(255, 255, 255, 255))
        else:
            d.text((cx - tw / 2, cy - 36 * IMG - size), lab, font=f, fill=(255, 255, 255, 255))

# ESP32-S3-DevKitC-1: J1 on the left, J3 on the right, 100 mil apart, USB at the bottom
DW, DH = 1100, 2800
dk_pins = [(name_of(n), 50, 2550 - i * 100) for i, n in enumerate(J1)] + \
          [(name_of(n) if n not in ("TX", "RX") else {"TX": "TX/GPIO43", "RX": "RX/GPIO44"}[n], DW - 50, 2550 - i * 100)
           for i, n in enumerate(J3)]

def draw_devkit(p):
    im, d = canvas(DW, DH, (20, 20, 22, 255))
    w, h = im.size
    # the module (its shield and antenna) at the top
    d.rectangle([w * 0.18, 40 * IMG, w * 0.82, 1050 * IMG], fill=(190, 190, 195, 255), outline=(90, 90, 90, 255), width=3)
    d.rectangle([w * 0.18, 40 * IMG, w * 0.82, 260 * IMG], fill=(30, 60, 30, 255))
    f = font(30)
    for i, t in enumerate(["ESP32-S3", "WROOM-1", "N16R8"]):
        tw = d.textlength(t, font=f)
        d.text(((w - tw) / 2, 420 * IMG + i * 44), t, font=f, fill=(30, 30, 30, 255))
    # the two USB-C ports and the buttons at the bottom
    for x, t in ((0.30, "UART"), (0.70, "USB")):
        d.rounded_rectangle([w * x - 90 * IMG, h - 150 * IMG, w * x + 90 * IMG, h - 20 * IMG], radius=10,
                            fill=(170, 170, 175, 255), outline=(60, 60, 60, 255), width=2)
        tw = d.textlength(t, font=font(22))
        d.text((w * x - tw / 2, h - 205 * IMG), t, font=font(22), fill=(255, 255, 255, 255))
    for x, t in ((0.28, "BOOT"), (0.72, "RST")):
        d.rectangle([w * x - 60 * IMG, h - 360 * IMG, w * x + 60 * IMG, h - 260 * IMG], fill=(230, 230, 230, 255))
        tw = d.textlength(t, font=font(20))
        d.text((w * x - tw / 2, h - 420 * IMG), t, font=font(20), fill=(255, 255, 255, 255))
    header(d, [q for q in p if q[1] < DW / 2], DH, "r", 24)
    header(d, [q for q in p if q[1] > DW / 2], DH, "l", 24)
    return im

part("devkit", "ESP32-S3-DevKitC-1 N16R8", "Espressif ESP32-S3-DevKitC-1 with ESP32-S3-WROOM-1-N16R8 (16 MB quad flash, "
     "8 MB octal PSRAM). Headers J1 (left) and J3 (right) as on the board, USB-C UART and USB at the bottom.",
     DW, DH, dk_pins, draw_devkit)

# The 2.8" SPI TFT (ILI9341 + XPT2046 + microSD): the 14-pin header on the right
# edge (towards the DevKit), the 4 SD pins on the left edge
TW, TH = 3400, 2000
tft_hdr = ["VCC", "GND", "CS", "RESET", "DC", "SDI(MOSI)", "SCK", "LED", "SDO(MISO)", "T_CLK", "T_CS", "T_DIN", "T_DO",
           "T_IRQ"]
tft_pins = [(n, TW - 60, 1650 - i * 100) for i, n in enumerate(tft_hdr)] + \
           [(n, 60, 1150 - i * 100) for i, n in enumerate(["SD_CS", "SD_MOSI", "SD_MISO", "SD_SCK"])]

def draw_tft(p):
    im, d = canvas(TW, TH, (180, 30, 30, 255))
    w, h = im.size
    d.rectangle([260 * IMG, 160 * IMG, w - 330 * IMG, h - 160 * IMG], fill=(15, 15, 18, 255), outline=(80, 80, 80, 255),
                width=4)
    d.rectangle([330 * IMG, 230 * IMG, w - 400 * IMG, h - 230 * IMG], fill=(30, 60, 110, 255))
    f = font(54)
    for i, t in enumerate(["2.8\" TFT SPI 320x240", "ILI9341 + touch XPT2046"]):
        tw = d.textlength(t, font=f)
        d.text(((w - tw) / 2 - 30, h / 2 - 70 + i * 80), t, font=f, fill=(220, 230, 255, 255))
    d.rectangle([20 * IMG, 650 * IMG, 230 * IMG, 1350 * IMG], fill=(150, 150, 150, 255))     # the SD slot
    header(d, [q for q in p if q[1] > TW / 2], TH, "l", 24)
    header(d, [q for q in p if q[1] < TW / 2], TH, "r", 22)
    return im

part("tft", "TFT 2.8\" SPI 320x240 ILI9341 + XPT2046 + microSD", "The usual red 2.8\" SPI TFT module (240x320, "
     "ILI9341) with XPT2046 resistive touch and a microSD slot (SD_ pins). VCC 5 V (on-board 3.3 V regulator).",
     TW, TH, tft_pins, draw_tft)

# MAX98357A: 7 pins along the top, the speaker terminal (+ -) at the bottom
AW, AH = 800, 900
amp_pins = [(n, 100 + i * 100, AH - 60) for i, n in enumerate(["LRC", "BCLK", "DIN", "GAIN", "SD", "GND", "VIN"])] + \
           [("SPK+", 300, 80), ("SPK-", 500, 80)]

def draw_amp(p):
    im, d = canvas(AW, AH, (120, 40, 130, 255))
    w, h = im.size
    d.rectangle([w * 0.3, h * 0.35, w * 0.7, h * 0.6], fill=(25, 25, 25, 255))
    tw = d.textlength("MAX98357A", font=font(28))
    d.text(((w - tw) / 2, h * 0.65), "MAX98357A", font=font(28), fill=(255, 255, 255, 255))
    d.rectangle([180 * IMG, h - 200 * IMG, 620 * IMG, h - 10 * IMG], fill=(40, 120, 60, 255))  # the terminal
    header(d, p[:7], AH, "d", 20)
    header(d, p[7:], AH, "u", 20)
    return im

part("amp", "MAX98357A I2S amplifier", "MAX98357A I2S class-D mono amplifier breakout, 3 W. SD to VIN: (L+R)/2; "
     "GAIN open: 9 dB.", AW, AH, amp_pins, draw_amp)

# speaker
SW, SH = 900, 900
spk_pins = [("+", 350, 60), ("-", 550, 60)]

def draw_spk(p):
    im = Image.new("RGBA", (int(SW * IMG), int(SH * IMG)), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    w, h = im.size
    d.ellipse([10, 10, w - 10, h - 60], fill=(40, 40, 40, 255), outline=(10, 10, 10, 255), width=4)
    d.ellipse([w * 0.3, h * 0.25, w * 0.7, h * 0.65], fill=(90, 90, 90, 255))
    tw = d.textlength("4-8 ohm", font=font(26))
    d.text(((w - tw) / 2, h * 0.75), "4-8 ohm", font=font(26), fill=(255, 255, 255, 255))
    header(d, p, SH, "u", 22)
    return im

part("spk", "Speaker 4-8 ohm", "Speaker, 4 to 8 ohm, 2-3 W, 28-40 mm.", SW, SH, spk_pins, draw_spk)

# pushbutton: 2 pins (the two sides of the switch)
BW, BH = 500, 400
btn_pins = [("1", 50, 200), ("2", BW - 50, 200)]

def draw_btn(p):
    im, d = canvas(BW, BH, (40, 40, 40, 255))
    w, h = im.size
    d.ellipse([w * 0.28, h * 0.2, w * 0.72, h * 0.8], fill=(20, 20, 20, 255), outline=(150, 150, 150, 255), width=3)
    header(d, p, BH, "x", 1)
    return im

part("btn", "Pushbutton 6x6 mm", "Momentary tactile pushbutton, normally open, between a GPIO and GND.", BW, BH,
     btn_pins, draw_btn)

# USB-A socket breakout
UW, UH = 900, 800
usb_pins = [(n, 150 + i * 200, 60) for i, n in enumerate(["VBUS", "D-", "D+", "GND"])]

def draw_usb(p):
    im, d = canvas(UW, UH, (30, 90, 160, 255))
    w, h = im.size
    d.rectangle([w * 0.18, 40 * IMG, w * 0.82, h * 0.55], fill=(200, 200, 205, 255), outline=(80, 80, 80, 255), width=3)
    d.rectangle([w * 0.26, h * 0.18, w * 0.74, h * 0.3], fill=(250, 250, 250, 255))
    tw = d.textlength("USB-A", font=font(28))
    d.text(((w - tw) / 2, h * 0.6), "USB-A", font=font(28), fill=(255, 255, 255, 255))
    header(d, p, UH, "u", 20)
    return im

part("usb", "USB-A female breakout", "USB-A socket on a breakout board (VBUS, D-, D+, GND), for a USB keyboard and/or "
     "mouse.", UW, UH, usb_pins, draw_usb)

# ----------------------------------------------------------------------------
# The kit: the parts placed (centre, px) and the wires
# ----------------------------------------------------------------------------
inst = []                                   # (key, instance id, x, y)

def place(key, name, x, y):
    i = uid("inst-" + name)
    inst.append((key, i, x, y))
    return i

dev = place("devkit", "devkit", 760, 360)
tft = place("tft", "tft", 330, 300)
amp = place("amp", "amp", 420, 640)
spk = place("spk", "spk", 250, 700)
usb = place("usb", "usb", 1110, 830)
BTNS = [("UP", "PIN_BTN_UP"), ("DOWN", "PIN_BTN_DOWN"), ("LEFT", "PIN_BTN_LEFT"), ("RIGHT", "PIN_BTN_RIGHT"),
        ("A", "PIN_BTN_A"), ("B", "PIN_BTN_B"), ("X", "PIN_BTN_X"), ("Y", "PIN_BTN_Y"), ("START", "PIN_BTN_START")]
btn_inst = {}
for i, (lab, p) in enumerate(BTNS):
    btn_inst[lab] = place("btn", "btn-" + lab, 1110, 120 + i * 72)

def pin_index(key, label, nth=0):
    hits = [k for k, (lab, x, y) in enumerate(parts[key]["pins"]) if lab == label]
    return hits[nth]

def pid(i, idx):
    return f"pin-type-component_{i}_{idx}"

def dpin(label, nth=0):
    return pid(dev, pin_index("devkit", label, nth))

def gpin(name):
    return dpin("GPIO%d" % P[name])

COL = {"lcd": "#1F6FB2", "touch": "#2A8C4A", "sd": "#B07800", "i2s": "#A8327A", "btn": "#5B4BB7", "usb": "#0A8A8A",
       "5v": "#CC0000", "3v3": "#FF7700", "gnd": "#000000", "spk": "#444444"}
wires = []                                  # (pin a, pin b, colour key, net label)

def wire(a, b, kind, label):
    wires.append((a, b, kind, label))

T = lambda lab: pid(tft, pin_index("tft", lab))
A = lambda lab: pid(amp, pin_index("amp", lab))
U = lambda lab: pid(usb, pin_index("usb", lab))
for lab, g, k in [("CS", "PIN_LCD_CS", "lcd"), ("DC", "PIN_LCD_DC", "lcd"), ("SDI(MOSI)", "PIN_LCD_MOSI", "lcd"),
                  ("SCK", "PIN_LCD_SCLK", "lcd"), ("LED", "PIN_LCD_BL", "lcd"), ("T_CLK", "PIN_T_CLK", "touch"),
                  ("T_CS", "PIN_T_CS", "touch"), ("T_DIN", "PIN_T_MOSI", "touch"), ("T_DO", "PIN_T_MISO", "touch"),
                  ("SD_CS", "PIN_SD_CS", "sd"), ("SD_MOSI", "PIN_SD_MOSI", "sd"), ("SD_MISO", "PIN_SD_MISO", "sd"),
                  ("SD_SCK", "PIN_SD_SCK", "sd")]:
    wire(gpin(g), T(lab), k, "TFT_" + lab.split("(")[0])
for lab, g in [("DIN", "PIN_I2S_DOUT"), ("BCLK", "PIN_I2S_BCLK"), ("LRC", "PIN_I2S_LRCK")]:
    wire(gpin(g), A(lab), "i2s", "I2S_" + lab)
wire(A("SPK+"), pid(spk, 0), "spk", "SPK+")
wire(A("SPK-"), pid(spk, 1), "spk", "SPK-")
wire(dpin("GPIO19"), U("D-"), "usb", "USB_D-")
wire(dpin("GPIO20"), U("D+"), "usb", "USB_D+")
for lab, p in BTNS:
    wire(gpin(p), pid(btn_inst[lab], 0), "btn", "BTN_" + lab)
# power: 5V from the DevKit's 5V pin, 3V3 to the TFT's RESET, GND everywhere
wire(dpin("5V"), T("VCC"), "5v", "5V")
wire(dpin("5V"), A("VIN"), "5v", "5V")
wire(A("VIN"), A("SD"), "5v", "5V")
wire(dpin("5V"), U("VBUS"), "5v", "5V")
wire(dpin("3V3"), T("RESET"), "3v3", "3V3")
wire(dpin("G"), T("GND"), "gnd", "GND")
wire(dpin("G"), A("GND"), "gnd", "GND")
wire(dpin("G", 1), U("GND"), "gnd", "GND")
prev = dpin("G", 2)
for lab, p in BTNS:                         # (the buttons' other side: a GND chain)
    wire(prev, pid(btn_inst[lab], 1), "gnd", "GND")
    prev = pid(btn_inst[lab], 1)

# ----------------------------------------------------------------------------
# cirkitFile.json
# ----------------------------------------------------------------------------
def pin_xy(key, x, y, idx):
    pt = parts[key]
    lab, mx, my = pt["pins"][idx]
    return (x - pt["w"] * PX / 2 + mx * PX, y + pt["h"] * PX / 2 - my * PX)

xy = {}
comp_to_pins = {}
components = []
for key, i, x, y in inst:
    pt = parts[key]
    pins = [pid(i, k) for k in range(len(pt["pins"]))]
    comp_to_pins[i] = pins
    circles = []
    for k in range(len(pt["pins"])):
        px, py = pin_xy(key, x, y, k)
        xy[pid(i, k)] = (px, py)
        circles.append([round(px, 7), round(py, 7)])
    components.append({"compProperties": {}, "position": [float(x), float(y)], "typeId": pt["id"],
                       "componentVersion": 1, "instanceId": i, "orientation": "up", "circleData": circles})

all_pins = [p for ps in comp_to_pins.values() for p in ps]
graph = {p: [] for p in all_pins}
for a, b, k, lab in wires:
    graph[a].append(b)
    graph[b].append(a)
# the nets (connected pins), each with its uid and label
net_of = {}
nets = []
for p in all_pins:
    if p in net_of or not graph[p]:
        continue
    stack, members = [p], []
    net_of[p] = len(nets)
    while stack:
        q = stack.pop()
        members.append(q)
        for r in graph[q]:
            if r not in net_of:
                net_of[r] = len(nets)
                stack.append(r)
    nets.append(members)
net_label = {}
net_colour = {}
for a, b, k, lab in wires:
    net_label[net_of[a]] = lab
    net_colour[net_of[a]] = COL[k]
uid_of = lambda n: "%016d" % (n + 1)
pin_to_uid = {p: (uid_of(net_of[p]) if p in net_of else "_") for p in all_pins}
uid_to_net = {"_": []}
uid_to_label = {}
for n, members in enumerate(nets):
    uid_to_net[uid_of(n)] = members
    uid_to_label[uid_of(n)] = net_label.get(n, "")
pin_to_color = {p: (net_colour[net_of[p]] if p in net_of else "#000000") for p in all_pins}

pretty = []
for a, b, k, lab in wires:
    (x0, y0), (x1, y1) = xy[a], xy[b]
    mx = (x0 + x1) / 2
    pts = [(x0, y0), (mx, y0), (mx, y1), (x1, y1)]
    pretty.append(json.dumps({"color": COL[k], "startPinId": a, "endPinId": b, "rawStartPinId": a, "rawEndPinId": b,
                              "pointPath": json.dumps({"listOfPointStrings": ["%.10f_%.10f" % q for q in pts]})}))

cirkit = {
    "raven_core_version": 15, "hardware_version": 0,
    "pin_to_graph": graph, "pin_to_color": pin_to_color, "pin_to_state": {p: 0 for p in all_pins},
    "next_color_idx": len(wires) % 64,
    "wires_placed_in_order": [[a, b] for a, b, k, lab in wires],
    "wires_removed_and_placed_in_order": [[[], [[a, b]]] for a, b, k, lab in wires],
    "arduino_state": "arduino_off",
    "pin_to_uid": pin_to_uid, "component_id_to_pins": comp_to_pins, "uid_to_net": uid_to_net,
    "uid_to_text_label": uid_to_label,
    "all_breadboard_info_list": [], "breadboard_info_list": [],
    "componentsData": components, "cachedBreadboardPrettyViewWires": pretty, "holeBoards": [],
    "projectDescription": "cMESYS ESP32-S3 kit: ESP32-S3-DevKitC-1 N16R8, 2.8\" SPI TFT (ILI9341, XPT2046, microSD), "
                          "MAX98357A + speaker, 9 buttons + BOOT, USB-A host for a keyboard / mouse. "
                          "github.com/Chusogar/cMESYS main/ports/esp32s3-kit",
}

# ----------------------------------------------------------------------------
# user_defined.json, the pictures, the zip
# ----------------------------------------------------------------------------
subtypes = []
images = {}
for key, pt in parts.items():
    pic = pt["draw"](pt["pins"])
    icon = pic.copy()
    icon.thumbnail((128, 128))
    buf, ibuf = io.BytesIO(), io.BytesIO()
    pic.save(buf, "PNG")
    icon.save(ibuf, "PNG")
    images[pt["id"] + ".png"] = buf.getvalue()
    images[pt["id"] + "-icon.png"] = ibuf.getvalue()
    subtypes.append({
        "subtypeName": pt["title"], "category": ["User Defined"], "userDefined": True, "id": pt["id"],
        "subtypeDescription": pt["desc"], "subtypePic": pt["id"] + ".png", "iconPic": pt["id"] + "-icon.png",
        "imageLocation": "local_cache", "componentVersion": 1,
        "pinInfo": {"numDisplayCols": "%.5f" % (pt["w"] / 100), "numDisplayRows": "%.5f" % (pt["h"] / 100),
                    "pins": [{"uniquePinIdString": str(k), "positionMil": "%.5f,%.5f" % (x, y), "isAnchorPin": k == 0,
                              "label": lab} for k, (lab, x, y) in enumerate(pt["pins"])],
                    "pinType": "wired"},
        "properties": [{"type": "string", "name": "mpn", "value": "Not specified (generic)", "unit": "",
                        "showOnComp": False, "userVisible": False, "required": True},
                       {"type": "string", "name": "manufacturer", "value": "Generic", "unit": "", "showOnComp": False,
                        "userVisible": False, "required": True}],
        "propertiesV2": [], "hasComponentImageSvg": False, "componentImageSvgUrl": "",
    })

out = os.path.join(HERE, "cmesys_s3kit.ckt")
with zipfile.ZipFile(out, "w", zipfile.ZIP_STORED) as z:
    z.writestr("cirkitFile.json", json.dumps(cirkit))
    z.writestr("project.json", json.dumps({"aiWorkspace": None, "physicalBuild": None}))
    z.writestr("jsons/user_defined.json", json.dumps({"type": "user_defined", "version": "0.0.1", "subtypes": subtypes}))
    for name, data in images.items():
        z.writestr("images/" + name, data)
print("%s: %d parts, %d wires, %d nets" % (os.path.basename(out), len(inst), len(wires), len(nets)))
