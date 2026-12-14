# 1958 Edsel Teletouch Shifter — Stepper Conversion

Replacement for the original Teletouch shift motor: an analog servo with a
metal PCB disc and copper fingers inside the worm gear that sensed gear
position. The new system uses a closed-loop integrated servo-stepper with an
absolute encoder, a modern worm gearbox, and an Arduino Uno. The Uno reads the
original steering-column push buttons and commands the motor over CAN.

The whole system runs from the car's 12 V supply. Torque is slightly better
than the original, in a slightly smaller footprint.

Sketch: [`UIM5756CA_w_gearbox_5-gear-stops/UIM5756CA_w_gearbox_5-gear-stops.ino`](UIM5756CA_w_gearbox_5-gear-stops/UIM5756CA_w_gearbox_5-gear-stops.ino).
Open that `.ino` in the Arduino IDE. The IDE requires the sketch to sit in a
folder of the same name.

---

## Parts list

| # | Part | Purpose |
|---|---|---|
| 1 | **UIROBOT UIM5756CAB** NEMA23 integrated servo-stepper: closed loop, absolute encoder, built-in controller, brake, CAN bus, 2000 RPM, 1.26 Nm max, 3.5 A, 24–48 VDC | Shift motor and motion controller |
| 2 | **CNCTOPBAOS NMRV030 worm gear reducer, 20:1**, NEMA23 input | Torque multiplication; worm drive holds position when unpowered |
| 3 | **Arduino Uno** | Gear logic: reads switches, commands the motor over CAN, stores gear positions in EEPROM |
| 4 | **keyestudio Screw Shield 1.0** | Screw terminals on top of the Uno for every field wire |
| 5 | **UIROBOT Universal SPI-CAN Converter/Adapter** (MCP2515 controller + TJA1050 transceiver), 8 MHz crystal | SPI-to-CAN interface between the Uno and the motor |
| 6 | **8-channel optocoupler module, 12 V → 3 V** | Isolates the 12 V steering-column button signals from the Uno inputs |
| 7 | **DC-DC converter, 12 V → 5 V, 2× USB outputs** | Powers the Uno over USB; second port spare |
| 8 | **DC-DC boost converter, 12 V → 24 V** | Motor supply (the motor needs 24–48 VDC) |
| 9 | **Ground bus bar** (inside the controller case) | Common ground for the devices in the case; grounded to the car body near the fuse panel |
| 10 | **Relay** (ignition-switched) | Switches system 12 V on with ACC or ON |
| 11 | **Single-wire pressure sender** (brake-pressure type) | Transmission pressure for the P/R shift inhibitor |
| 12 | Custom welded motor arm | Couples the gearbox output shaft to the original shift linkage |
| 13 | Crimp-on wire splices (tap splices), hookup wire | Taps into the steering-column button wires without cutting them |

---

## Wiring diagram

[![Wiring diagram](docs/wiring-diagram.svg)](docs/wiring-diagram.svg)

The diagram shows every connection, terminal to terminal. Click it to open the
full-size version. ⏚ marks a ground; "GND bus" means the bus bar in the
controller case. Other grounds are labelled with where they go.

To change it, edit `docs/gen_wiring_diagram.py`, then regenerate the SVG:

```
python3 docs/gen_wiring_diagram.py docs/wiring-diagram.svg
```

---

## Power

```mermaid
flowchart LR
    BAT[Battery +12V] --> RLYC[Relay contact]
    IGN[Radio feed wire<br/>live at ACC and ON] --> RLYCOIL[Relay coil]
    RLYCOIL --> GND1[Ground bus]
    RLYC --> CB[Original 12V<br/>circuit breaker]
    CB --> P12[Switched +12V]
    P12 --> BOOST[Boost 12V→24V]
    P12 --> BUCK[DC-DC 12V→5V USB]
    BOOST -->|+24V| MOTOR[UIM5756CAB<br/>motor power]
    BUCK -->|USB cable| UNO[Arduino Uno]
```

1. **Relay coil:** fed from the same switched wire that powers the radio,
   which is live with the key at ACC or ON. The other side of the coil is
   grounded to the car body.
2. **Relay contact:** switches battery +12 V to the **original 12 V circuit
   breaker**. Everything downstream of the breaker is "switched +12 V".
3. **Switched +12 V** feeds:
   - the **12 V → 24 V boost converter**, which powers the motor;
   - the **12 V → 5 V USB converter**, which powers the Uno through its USB
     port. The second USB port is free (for example, for a phone or the
     laptop's serial cable power).
4. **Grounds:** every ground in the car ends up at the same place, so where a
   device picks up ground doesn't matter. In practice:
   - **Controller case:** the boost converter, USB converter, motor, Uno,
     optocoupler input common and programming switches all go to the
     **ground bus bar** inside the case. The bus bar is grounded to the car
     body near the fuse panel.
   - **Relay coil (86):** grounded to the car body.
   - **Transmission (pressure sender):** grounded through the engine ground.

### Power-up behaviour

The Uno may boot before the boost converter and motor are ready, especially
during cranking. The sketch retries the motor connection every 0.5 s until the
motor answers, so no power cycle is needed. If the motor drops out while
running, the sketch reconnects automatically.

---

## Arduino Uno pin map (through the Screw Shield)

| Uno pin | Connected to | Notes |
|---|---|---|
| **D3** | Optocoupler out: **PARK** | Active LOW (internal pull-up) |
| **D4** | Optocoupler out: **REVERSE** | Active LOW |
| **D5** | Optocoupler out: **NEUTRAL** | Active LOW |
| **D6** | Optocoupler out: **DRIVE** | Active LOW |
| **D7** | Optocoupler out: **LOW** | Active LOW |
| **D10** | MCP2515 **CS** | SPI chip select |
| **D11** | MCP2515 **SI** (MOSI) | SPI |
| **D12** | MCP2515 **SO** (MISO) | SPI |
| **D13** | MCP2515 **SCK** | SPI |
| 5V / GND | MCP2515 VCC / GND | |
| **A0** | Transmission pressure sender | Internal pull-up; see Pressure inhibitor below |
| **A1** | Programming-mode switch | Active LOW, switch to GND |
| **A2** | Jog forward switch | Active LOW, switch to GND |
| **A3** | Jog reverse switch | Active LOW, switch to GND |
| D2 | **Keep free** | Reserved for a future speed sender (interrupt pin). If the SPI-CAN adapter's INT pin is wired to D2, disconnect it; the sketch doesn't use INT. |
| D8, D9, A4, A5 | Free | D8/D9 are candidates for a future warning light or buzzer |
| D0, D1 | Not used | Serial/USB, for the debug log |

---

## Gear button wiring (steering column → optocoupler → Uno)

Each Teletouch button wire in the steering column carries **+12 V while that
button is depressed**. A crimp-on tap splice on each wire adds a branch to the
optocoupler. The original wiring stays intact.

```
Steering column button wire (+12V when pressed)
        │
   [tap splice]──────────► Optocoupler IN+ (channel n)
        │                  Optocoupler IN- ──► Ground bus
        ▼
  (original circuit, unchanged)

Optocoupler OUT (channel n) ──► Uno pin (D3–D7)
Optocoupler output-side VCC ──► Uno 3.3V
Optocoupler output-side GND ──► Uno GND
```

**Finding the wires:** wire colours don't matter. Where the wires enter the
steering column, on the right side near the accelerator pedal, a black plastic
piece is labelled with the gear for each wire. Trace each labelled wire and
install a tap splice on it.

| Gear | Opto channel | Uno pin |
|---|---|---|
| P | 1 | D3 |
| R | 2 | D4 |
| N | 3 | D5 |
| D | 4 | D6 |
| L | 5 | D7 |
| — | 6–8 (spare) | — |

**Logic:**
- Button pressed (12 V on the opto input): the opto output pulls the Uno pin
  **LOW**, so that gear is selected.
- Button released: the pin reads **HIGH**.

**Rules applied by the sketch:**
- **Exactly 1 button:** valid gear selection.
- **0 buttons:** idle. If a move is in progress, it **stops**. This is
  deliberate: it's what happens between buttons, or after a mis-press.
- **2+ buttons:** ignored. A move in progress continues toward its target.

> **Output-side supply:** the optocoupler's output side is powered from the
> Uno's **3.3 V** pin, and its output GND goes to the Uno's GND. The Uno's
> internal pull-ups (to 5 V) are also enabled on D3–D7. Together they hold an
> idle pin high enough to read HIGH, and a pressed button pulls it LOW.
> Verified working.

---

## CAN bus (Uno ↔ motor)

Adapter: **UIROBOT Universal SPI-CAN Converter** (MCP2515 + TJA1050). It
connects to the Uno over SPI (see the pin map above) and is powered from the
Uno's **5 V**, which the TJA1050 transceiver requires.

The CAN link uses one twisted pair (green / white-green) from an Ethernet
cable:

| Signal | Ethernet wire | Motor wire | Adapter terminal |
|---|---|---|---|
| **CAN H** | White/green | White | CAN H |
| **CAN L** | Green | Green | CAN L |

- 250 kbps, 29-bit extended IDs, motor node ID **5** (UIROBOT SimpleCAN
  protocol).
- The adapter's crystal is **8 MHz**, which matches `CLOCK_FREQ = MCP_8MHZ` in
  the sketch. If the adapter is ever replaced with one that has a 16 MHz
  crystal, change that setting to `MCP_16MHZ`.
- This is a single point-to-point link, **terminated with 120 Ω at both
  ends**: there's a resistor at the adapter's CAN port and another at the
  motor's CAN port. With both fitted, CAN H to CAN L should measure about
  60 Ω with the power off.
- The Ethernet pair is already twisted. Route it away from the ignition
  wiring.

## Motor (UIM5756CAB)

| Motor connection | Goes to |
|---|---|
| +24 V power | Boost converter + |
| Power negative | Case ground bus bar |
| CAN (green / white) | SPI-CAN adapter, via the Ethernet pair (above) |
| Brake | **Not connected.** The worm gearbox holds position on its own, so the motor's brake isn't needed. |

Commands used by the sketch:
- **MO** (enable)
- **PR** (relative move)
- **SP** (speed)
- **BG** (begin)
- **ST** (stop)
- **PA** (read absolute position)

The motor sends a **move-complete notification** (CAN control word 0x5A)
carrying the final position, and the sketch uses it to confirm arrival.

---

## Transmission pressure inhibitor

A single-wire pressure sender (brake-pressure type) is threaded into the
**original transmission inhibitor-switch hole**. Its body grounds through the
transmission case and the engine ground. That's the same ground the Uno
uses, through the car body.

```
Pressure sender terminal ──► Uno A0 (internal pull-up)
Sender body ── trans case ── engine ground
```

| A0 reading | Meaning |
|---|---|
| ~15–19 | Stopped, or in N / P (no pressure) |
| ~300 | About 5 mph |
| 1023 | Driving (sender saturates above ~10–15 mph); also what a **broken wire** reads |

**Behaviour:**
- Above `INHIBITOR_LIMIT` (100), shifts into **P or R** are blocked and the
  motor holds its current gear.
- The button selection stays latched, so the shift happens on its own once
  pressure drops.
- **N, D and L are never blocked.** Neutral must always be available.
- **Known limitation (same as the 1958 original):** in N the pressure drops
  to zero even at speed, so selecting N first and then P/R is **not** blocked.
  The future fix is a speed sender on the speedometer cable (e.g. AutoMeter
  5292 on D2). That needs a 5/8-18 ↔ 7/8-18 adapter, so it's deferred to a
  later iteration.

---

## Programming switches (A1–A3)

Each switch connects its pin to GND when on.

| Switch | Pin | Function |
|---|---|---|
| Program | A1 | Enables gear-position programming |
| Jog + | A2 | Slowly turns the motor forward (toward L) |
| Jog − | A3 | Slowly turns the motor in reverse (toward P) |

**Procedure:**
1. Select a gear with the car **stopped**. Programming is blocked while the
   inhibitor is active.
2. Turn **Program ON**.
3. Jog with A2 / A3 until the linkage sits exactly in the detent.
4. Turn **Program OFF** with the gear button still selected. This **saves**
   the position to EEPROM.
5. To **cancel**, turn off all gear buttons (or switch off the car) before
   turning Program off. Nothing is saved.

Each session can move at most ±6000 encoder counts from the stored position.

---

## Mechanical

```
UIM5756CAB motor ──► NMRV030 20:1 worm gearbox ──► custom welded arm ──► original shift linkage
```

- The worm gearbox holds position when the motor is unpowered.
- **Default gear positions** (encoder counts) are below. Final values are set
  with programming mode after installation and stored in EEPROM.

| P | R | N | D | L |
|---|---|---|---|---|
| 96014 | 104014 | 112014 | 120014 | 128014 |

---

## Build photos

| | |
|---|---|
| [![Motor and worm gearboxes](docs/photos/2026-09-17_motor-and-worm-gearboxes.jpg)](docs/photos/2026-09-17_motor-and-worm-gearboxes.jpg)<br>**2026-09-17:** motor and NMRV030 worm gearbox options | [![Bench test wiring](docs/photos/2026-11-11_bench-test-wiring.jpg)](docs/photos/2026-11-11_bench-test-wiring.jpg)<br>**2026-11-11:** bench testing the controller and wiring |
| [![Welded arm on gearbox](docs/photos/2026-11-29_welded-arm-on-gearbox-1.jpg)](docs/photos/2026-11-29_welded-arm-on-gearbox-1.jpg)<br>**2026-11-29:** custom welded arm on the gearbox output | [![Welded arm, side view](docs/photos/2026-11-29_welded-arm-on-gearbox-2.jpg)](docs/photos/2026-11-29_welded-arm-on-gearbox-2.jpg)<br>**2026-11-29:** welded arm, side view |
| [![Motor, gearbox and arm assembly](docs/photos/2026-11-29_motor-gearbox-arm-assembly.jpg)](docs/photos/2026-11-29_motor-gearbox-arm-assembly.jpg)<br>**2026-11-29:** motor, gearbox and arm assembled | [![Controller case](docs/photos/2026-11-30_controller-case.jpg)](docs/photos/2026-11-30_controller-case.jpg)<br>**2026-11-30:** controller case: Uno + Screw Shield, converters, optocoupler, ground bus bar |
| [![Linkage test fit](docs/photos/2026-12-02_linkage-test-fit.jpg)](docs/photos/2026-12-02_linkage-test-fit.jpg)<br>**2026-12-02:** test-fitting the original shift linkage | |

Photos are resized to 2400 px. Location (GPS) and other camera metadata were
removed.

### Video

[![Shift linkage demo, click to play](docs/video/2026-12-08_shift-demo-poster.jpg)](https://cdn.jsdelivr.net/gh/ajbogh/DigitalTeletouch@829eb1b0260bfc6485abf46b9f614091c6782115/docs/video/2026-12-08_shift-demo.mp4)

**2026-12-08: shift linkage under the car.** An 18-second clip of the
transmission shift linkage moving, driven by the new motor. Click the image to
play it in the browser
([file in repo](docs/video/2026-12-08_shift-demo.mp4)).

---

## Debugging

- Connect a laptop to the Uno's USB port and open the serial monitor at
  **115200 baud**. The log shows:
  - gear requests, moves, and arrival error;
  - inhibitor ON/OFF with the pressure reading;
  - reconnect attempts;
  - position-check corrections.
- If an upload fails with `/dev/ttyACM0: Device or resource busy`, another
  Arduino IDE window or serial monitor has the port open. That includes an
  old IDE instance left running after a snap update. Close it and retry.
