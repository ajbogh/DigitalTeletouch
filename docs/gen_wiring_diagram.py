#!/usr/bin/env python3
"""Generate the Digital Teletouch wiring diagram as SVG.

Usage: python3 docs/gen_wiring_diagram.py docs/wiring-diagram.svg
"""
import sys

W, H = 1720, 1330
out = []

C = {
    "p12":  "#d62728",   # +12V switched / battery
    "sig12": "#b5651d",  # 12V gear signal (when pressed)
    "p24":  "#ff7f0e",   # +24V
    "p5":   "#9467bd",   # 5V / USB
    "p33":  "#e377c2",   # 3.3V
    "logic": "#1f77b4",  # logic signals
    "spi":  "#17a2b8",   # SPI
    "canl": "#2ca02c",   # CAN L green
    "gnd":  "#222222",
    "mech": "#9a9a9a",
    "box":  "#f7f7f7",
    "stroke": "#444",
}


def esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def text(x, y, s, size=13, anchor="start", weight="normal", fill="#111", italic=False):
    st = ' font-style="italic"' if italic else ""
    out.append(f'<text x="{x}" y="{y}" font-size="{size}" text-anchor="{anchor}" '
               f'font-weight="{weight}" fill="{fill}"{st}>{esc(s)}</text>')


def box(x, y, w, h, title, sub=None, fill=None):
    out.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="6" '
               f'fill="{fill or C["box"]}" stroke="{C["stroke"]}" stroke-width="2"/>')
    text(x + w / 2, y + 20, title, 14, "middle", "bold")
    if sub:
        for i, line in enumerate(sub if isinstance(sub, list) else [sub]):
            text(x + w / 2, y + 37 + i * 15, line, 11.5, "middle", fill="#555")


def pin(x, y, label, side):
    """Pin dot on a box edge; label drawn inside the box."""
    out.append(f'<circle cx="{x}" cy="{y}" r="4" fill="#fff" stroke="#222" stroke-width="1.5"/>')
    if side == "left":
        text(x + 9, y + 4, label, 12)
    elif side == "right":
        text(x - 9, y + 4, label, 12, "end")
    elif side == "top":
        text(x, y + 18, label, 12, "middle")
    elif side == "bottom":
        text(x, y - 9, label, 12, "middle")


def wire(points, color, width=2.5, dash=None):
    d = " ".join(f"{x},{y}" for x, y in points)
    da = f' stroke-dasharray="{dash}"' if dash else ""
    out.append(f'<polyline points="{d}" fill="none" stroke="{color}" stroke-width="{width}" '
               f'stroke-linejoin="round" stroke-linecap="round"{da}/>')


def canh(points):
    """White/green striped wire."""
    wire(points, C["canl"], 4)
    wire(points, "#ffffff", 2.2, "7,7")


def dot(x, y, color):
    out.append(f'<circle cx="{x}" cy="{y}" r="4.5" fill="{color}"/>')


def ground(x, y, label="GND bus"):
    """Ground symbol whose top is at (x, y)."""
    wire([(x, y), (x, y + 14)], C["gnd"], 2.5)
    for i, half in enumerate((11, 7, 3)):
        yy = y + 14 + i * 4
        out.append(f'<line x1="{x-half}" y1="{yy}" x2="{x+half}" y2="{yy}" stroke="{C["gnd"]}" stroke-width="2"/>')
    if label:
        text(x + 15, y + 24, label, 10.5, fill="#333")


def wlabel(x, y, s, anchor="middle", fill="#333"):
    text(x, y, s, 11, anchor, fill=fill, italic=True)


# ---------------------------------------------------------------- background
out.append(f'<rect x="0" y="0" width="{W}" height="{H}" fill="#ffffff"/>')
text(40, 34, "Digital Teletouch — Wiring Diagram", 20, weight="bold")
text(40, 52, "⏚ = ground.  GND bus = bus bar in the controller case, grounded to the car body.",
     12, fill="#555")

# ---------------------------------------------------------------- power chain
# Battery
box(40, 70, 180, 95, "BATTERY", "12 V")
pin(220, 105, "+12V", "right")
pin(220, 145, "−", "right")
wire([(220, 145), (240, 145)], C["gnd"])
ground(240, 145, None)
text(255, 172, "chassis", 10.5, fill="#333")

# Radio feed
box(40, 190, 180, 75, "RADIO FEED WIRE", ["switched: live in", "ACC and ON"])
pin(220, 240, "+12V", "right")

# Relay
box(300, 70, 180, 195, "RELAY", ["ignition-switched"])
pin(300, 105, "30", "left")
pin(300, 240, "85 (coil +)", "left")
pin(480, 105, "87", "right")
pin(480, 240, "86 (coil −)", "right")
# coil / contact symbols
out.append('<rect x="360" y="150" width="60" height="30" fill="none" stroke="#666" stroke-width="1.5"/>')
text(390, 170, "coil", 11, "middle", fill="#666")
wire([(220, 105), (300, 105)], C["p12"], 3.5)
wlabel(260, 98, "+12V")
wire([(220, 240), (300, 240)], C["p12"], 2)
wire([(480, 240), (505, 240)], C["gnd"])
ground(505, 240, "car body")

# Circuit breaker
box(560, 45, 170, 100, "CIRCUIT BREAKER", ["original 12 V"])
pin(560, 105, "IN", "left")
pin(730, 105, "OUT", "right")
wire([(480, 105), (560, 105)], C["p12"], 3.5)

# Switched +12V rail
wire([(730, 105), (1030, 105), (1030, 180), (1060, 180)], C["p12"], 3.5)
wire([(1030, 105), (1350, 105), (1350, 180), (1380, 180)], C["p12"], 3.5)
dot(1030, 105, C["p12"])
wlabel(880, 98, "SWITCHED +12V")

# DC-DC 12->5 USB
box(1060, 140, 220, 120, "DC-DC 12V → 5V", ["2× USB outputs"])
pin(1060, 180, "IN +12V", "left")
pin(1060, 225, "IN −", "left")
pin(1120, 260, "USB 1", "bottom")
pin(1220, 260, "USB 2", "bottom")
text(1220, 285, "spare", 10.5, "middle", fill="#777", italic=True)
wire([(1060, 225), (1040, 225)], C["gnd"])
ground(1040, 225, None)
text(985, 262, "GND bus", 10.5, fill="#333")

# Boost 12->24
box(1380, 140, 240, 120, "BOOST 12V → 24V")
pin(1380, 180, "IN +12V", "left")
pin(1380, 225, "IN −", "left")
pin(1500, 260, "OUT +24V", "bottom")
wire([(1380, 225), (1360, 225)], C["gnd"])
ground(1360, 225, None)
text(1300, 262, "GND bus", 10.5, fill="#333")

# USB cable DC-DC -> Arduino
wire([(1120, 260), (1120, 335), (920, 335), (920, 390)], C["p5"], 4)
wlabel(1020, 328, "USB cable (5 V power + serial log)")

# ---------------------------------------------------------------- Arduino
AX, AY, AW, AH = 640, 390, 320, 640
box(AX, AY, AW, AH, "ARDUINO UNO", ["+ keyestudio Screw Shield 1.0", "(all wires on screw terminals)"],
    fill="#eef5fb")
pin(920, AY, "USB", "top")

gear_rows = [("P", 3, 470), ("R", 4, 510), ("N", 5, 550), ("D", 6, 590), ("L", 7, 630)]
for g, d, y in gear_rows:
    pin(AX, y, f"D{d}  ← {g}", "left")
pin(AX, 700, "3.3V", "left")
pin(AX, 740, "GND", "left")
prog_rows = [("A1", "PROGRAM", 855), ("A2", "JOG +", 895), ("A3", "JOG −", 935)]
for p, name, y in prog_rows:
    pin(AX, y, f"{p}  ← {name}", "left")

spi_rows = [("5V", 470, C["p5"]), ("GND", 510, C["gnd"]), ("D10  CS", 550, C["spi"]),
            ("D11  MOSI", 590, C["spi"]), ("D12  MISO", 630, C["spi"]), ("D13  SCK", 670, C["spi"])]
for name, y, _ in spi_rows:
    pin(AX + AW, y, name, "right")
pin(AX + AW, 750, "D2  (reserved)", "right")
text(AX + AW - 9, 768, "keep free: future speed sender", 10.5, "end", fill="#777", italic=True)
text(AX + AW - 9, 782, "D8, D9, A4, A5 free", 10.5, "end", fill="#777", italic=True)

pin(720, AY + AH, "A0", "bottom")
pin(890, AY + AH, "GND", "bottom")
wire([(890, AY + AH), (890, AY + AH + 20)], C["gnd"])
ground(890, AY + AH + 20)

text(AX + AW / 2, 960, "Inputs D3–D7, A1–A3: INPUT_PULLUP,", 11, "middle", fill="#555")
text(AX + AW / 2, 975, "active LOW (pulled to GND = ON)", 11, "middle", fill="#555")
text(AX + AW / 2, 995, "Serial debug log: 115200 baud", 11, "middle", fill="#555")

# ---------------------------------------------------------------- SPI-CAN adapter
BX, BY, BW, BH = 1060, 395, 220, 365
box(BX, BY, BW, BH, "SPI-CAN ADAPTER", ["UIROBOT, MCP2515 + TJA1050", "8 MHz crystal"])
adapter_pins = ["VCC", "GND", "CS", "SI", "SO", "SCK"]
for (name, y, color), apin in zip(spi_rows, adapter_pins):
    pin(BX, y, apin, "left")
    wire([(AX + AW, y), (BX, y)], color, 2.5)
pin(BX, 720, "INT", "left")
text(BX + 45, 724, "not connected", 10.5, fill="#777", italic=True)
pin(BX + BW, 540, "CAN H", "right")
pin(BX + BW, 620, "CAN L", "right")
out.append(f'<rect x="{BX+110}" y="660" width="90" height="24" fill="#fff" stroke="#888"/>')
text(BX + 155, 676, "120 Ω fitted", 11, "middle", fill="#555")

# ---------------------------------------------------------------- Motor
MX, MY, MW, MH = 1380, 430, 260, 300
box(MX, MY, MW, MH, "MOTOR  UIM5756CAB",
    ["NEMA23 integrated servo-stepper", "closed loop, absolute encoder", "CAN node 5 · 250 kbps · 24–48 V"],
    fill="#fdf3e7")
pin(1500, MY, "", "top")
pin(MX, 540, "CAN H (white)", "left")
pin(MX, 620, "CAN L (green)", "left")
out.append(f'<rect x="{MX+150}" y="660" width="90" height="24" fill="#fff" stroke="#888"/>')
text(MX + 195, 676, "120 Ω fitted", 11, "middle", fill="#555")
pin(1420, MY + MH, "GND", "bottom")
pin(1590, MY + MH, "BRAKE", "bottom")
text(1590, MY + MH + 18, "not connected", 10.5, "middle", fill="#777", italic=True)
text(1590, MY + MH + 31, "(worm gear holds)", 10.5, "middle", fill="#777", italic=True)
wire([(1420, MY + MH), (1420, MY + MH + 12)], C["gnd"])
ground(1420, MY + MH + 12)

wire([(1500, 260), (1500, MY)], C["p24"], 3.5)
wlabel(1508, 345, "+24V", "start", fill=C["p24"])

canh([(BX + BW, 540), (MX, 540)])
wire([(BX + BW, 620), (MX, 620)], C["canl"], 4)
wlabel(1330, 532, "CAN H")
wlabel(1330, 612, "CAN L")
text(1330, 648, "Ethernet pair:", 11, "middle", fill="#333")
text(1330, 662, "white/green = H", 11, "middle", fill="#333")
text(1330, 676, "green = L", 11, "middle", fill="#333")

# Mechanical chain
GX, GY = 1380, 800
box(GX, GY, 260, 70, "NMRV030 WORM GEARBOX", ["20:1, NEMA23 input"], fill="#f0f0f0")
box(GX, GY + 120, 260, 70, "CUSTOM WELDED ARM", ["→ original shift linkage"], fill="#f0f0f0")
for x in (1510, 1520):
    wire([(x, MY + MH), (x, GY)], C["mech"], 2.5)
    wire([(x, GY + 70), (x, GY + 120)], C["mech"], 2.5)
text(1530, 785, "shaft", 10.5, fill="#777", italic=True)

# ---------------------------------------------------------------- Optocoupler
OX, OY, OW, OH = 300, 430, 220, 360
box(OX, OY, OW, OH, "OPTOCOUPLER", ["8-channel, 12 V → 3 V"])
for i, (g, d, y) in enumerate(gear_rows, start=1):
    pin(OX, y, f"IN{i}", "left")
    pin(OX + OW, y, f"OUT{i}", "right")
    wire([(OX + OW, y), (AX, y)], C["logic"], 2.5)
text(OX + 9, 674, "IN6–8, OUT6–8 spare", 11, fill="#777", italic=True)
pin(OX, 740, "IN − (common)", "left")
wire([(OX, 740), (275, 740)], C["gnd"])
ground(275, 740, None)
text(230, 784, "GND bus", 10.5, fill="#333")
pin(OX + OW, 700, "VCC", "right")
pin(OX + OW, 740, "GND", "right")
wire([(OX + OW, 700), (AX, 700)], C["p33"], 2.5)
wire([(OX + OW, 740), (AX, 740)], C["gnd"], 2.5)
text(OX + OW / 2, 770, "Input side 12 V · Output side 3.3 V", 11, "middle", fill="#555")

# ---------------------------------------------------------------- Steering column
SX, SY, SW, SH = 40, 400, 190, 330
box(SX, SY, SW, SH, "STEERING COLUMN", ["Teletouch button wires", "+12 V while pressed"], fill="#fbf1ea")
for g, d, y in gear_rows:
    pin(SX + SW, y, g, "right")
    wire([(SX + SW, y), (OX, y)], C["sig12"], 2.5)
    dot(258, y, C["sig12"])
    wire([(258, y), (268, y - 12), (282, y - 12)], C["sig12"], 1.5, "3,3")
text(SX + SW / 2, 662, "Wires labelled by gear on the", 10.5, "middle", fill="#555")
text(SX + SW / 2, 676, "black plastic block, right side", 10.5, "middle", fill="#555")
text(SX + SW / 2, 690, "near the accelerator pedal", 10.5, "middle", fill="#555")
text(SX + SW / 2, 710, "Dashed = original wiring,", 10.5, "middle", fill="#777", italic=True)
text(SX + SW / 2, 723, "stays connected", 10.5, "middle", fill="#777", italic=True)
text(240, 452, "● tap splice", 10.5, fill=C["sig12"])

# ---------------------------------------------------------------- Programming switches
PX, PY, PW, PH = 300, 805, 220, 155
box(PX, PY, PW, PH, "PROGRAMMING SWITCHES")
for p, name, y in prog_rows:
    sy = y
    # switch symbol: ground on left, contact to right pin
    out.append(f'<circle cx="{PX+70}" cy="{sy}" r="3" fill="#222"/>')
    out.append(f'<circle cx="{PX+120}" cy="{sy}" r="3" fill="#222"/>')
    out.append(f'<line x1="{PX+70}" y1="{sy}" x2="{PX+115}" y2="{sy-12}" stroke="#222" stroke-width="2"/>')
    text(PX + 128, sy - 7, name, 11.5)
    pin(PX + PW, sy, "", "right")
    wire([(PX + 120, sy), (PX + PW, sy)], "#222", 1.5)
    wire([(PX + PW, sy), (AX, sy)], C["logic"], 2.5)
    wire([(PX + 70, sy), (PX + 30, sy)], C["gnd"], 1.5)
wire([(PX + 30, 855), (PX + 30, 960)], C["gnd"], 1.5)
wire([(PX + 30, 960), (PX + 30, 975)], C["gnd"], 2.5)
ground(PX + 30, 975, None)
text(PX + 47, 1000, "GND bus", 10.5, fill="#333")

# ---------------------------------------------------------------- Pressure sender
QX, QY, QW, QH = 560, 1095, 320, 85
box(QX, QY, QW, QH, "TRANSMISSION PRESSURE SENDER",
    ["1-wire, brake-pressure type, in original", "inhibitor-switch hole on the trans case"], fill="#fbf1ea")
pin(720, QY, "", "top")
wire([(720, AY + AH), (720, QY)], C["logic"], 2.5)
wlabel(728, 1065, "A0 (internal pull-up)", "start")
wire([(QX + QW, 1150), (QX + QW + 25, 1150)], C["gnd"])
ground(QX + QW + 25, 1150, None)
text(QX + QW + 40, 1170, "body → trans case", 10.5, fill="#333")
text(QX + QW + 40, 1184, "→ engine ground", 10.5, fill="#333")

# ---------------------------------------------------------------- Ground bus bar
GBX, GBY = 40, 1215
out.append(f'<rect x="{GBX}" y="{GBY}" width="1000" height="34" rx="4" fill="#d9d9d9" stroke="#444" stroke-width="2"/>')
text(GBX + 12, GBY + 22, "CASE GROUND BUS BAR", 13, weight="bold")
leads = ["DC-DC IN −", "Boost IN −", "Motor GND", "Arduino GND",
         "Opto IN −", "Prog. switches", "→ car body", ""]
for i, name in enumerate(leads):
    x = GBX + 210 + i * 88
    if not name:
        continue
    out.append(f'<circle cx="{x}" cy="{GBY+17}" r="5" fill="#888" stroke="#222"/>')
    text(x, GBY + 50, name, 10.5, "middle", fill="#333")
    if name == "→ car body":
        text(x, GBY + 63, "(near fuse panel)", 10.5, "middle", fill="#777", italic=True)

# ---------------------------------------------------------------- Legend
LX, LY = 1080, 1020
out.append(f'<rect x="{LX}" y="{LY}" width="620" height="250" rx="6" fill="#fff" stroke="#bbb"/>')
text(LX + 14, LY + 24, "LEGEND", 13, weight="bold")
legend = [
    (C["p12"], 3.5, None, "+12 V (battery / switched)"),
    (C["sig12"], 2.5, None, "12 V gear button signal (on when pressed)"),
    (C["p24"], 3.5, None, "+24 V motor supply"),
    (C["p5"], 4, None, "5 V (USB / adapter VCC)"),
    (C["p33"], 2.5, None, "3.3 V (opto output side)"),
    (C["logic"], 2.5, None, "Logic signal to Arduino (active LOW)"),
    (C["spi"], 2.5, None, "SPI"),
    ("canh", 4, None, "CAN H (Ethernet white/green → motor white)"),
    (C["canl"], 4, None, "CAN L (Ethernet green → motor green)"),
    (C["gnd"], 2.5, None, "Ground"),
    (C["mech"], 2.5, None, "Mechanical coupling"),
]
for i, (color, w, dash, label) in enumerate(legend):
    col, row = divmod(i, 6)
    x = LX + 14 + col * 300
    y = LY + 50 + row * 32
    if color == "canh":
        canh([(x, y), (x + 40, y)])
    else:
        wire([(x, y), (x + 40, y)], color, w, dash)
    text(x + 50, y + 4, label, 11)
ground(LX + 334, LY + 50 + 5 * 32 - 10, None)
text(LX + 364, LY + 50 + 5 * 32 + 8, "ground (label says where)", 11)

svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" '
       f'font-family="Helvetica, Arial, sans-serif">\n' + "\n".join(out) + "\n</svg>\n")
open(sys.argv[1], "w").write(svg)
print("wrote", sys.argv[1])
