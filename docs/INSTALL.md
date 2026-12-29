# Installation

This guide covers the parts, wiring, flashing, bench checks, fitting and commissioning. Firmware behaviour is in [FIRMWARE.md](FIRMWARE.md).

**Status:** the firmware and the power design are being finalised. Values marked **(to confirm)** must be checked before fitting.

---

## 1. Safety

- The door nodes are powered from the car's blue and amber PWM lines. Treat them as live whenever the ambient lighting is on.
- The master is powered from a switched 12 V (ignition) fuse tap. Fuse it at 3 A–5 A.
- The CAN receiver is listen-only. Leave the 120 Ω termination jumper open. The car's CAN B is already terminated in the loom.
- Set every buck converter to 5.00 V before connecting it to an ESP32 or an LED. Do this on the bench at 12 V.

---

## 2. Parts

Quantities are for the five-node build (one master, four door nodes), plus a spare ESP32.

| Qty | Part | Specification | Notes |
| ---: | :--- | :--- | :--- |
| 6 | ESP32-C3 SuperMini | USB-C, 4 MB flash | 1 master, 4 door nodes, 1 spare. |
| 1 | SK6812-NW strip (or individual LEDs) | Natural white, GRBW, 800 kHz, IP30 | Cut into individual LEDs. |
| 5 | Buck converter | **MP1584EN** (3 A), set to 5.00 V | 1 for the master, 4 for the doors. The Mini-360 is not used. |
| 1 | Fuse holder and fuse | 3 A slow-blow, inline | Master supply, from the switched 12 V (ignition) tap. |
| 8 | Schottky diode | 1N5819 | Two per door node, for the OR-power. |
| 4 | Inrush limiter (NTC thermistor) | 10 Ω at 25 °C, rated at least 1 A | One per door node, between the junction and the 1000 µF. |
| 4 | Junction capacitor | 100 µF, 25 V, low-ESR | One per door node, at the diode junction. |
| 4 | Reservoir capacitor | 1000 µF, 25 V, radial electrolytic | One per door node, after the NTC. |
| 5 | Buck input ceramic | 10 µF, 25 V, X7R | At each buck's input pins, as the MP1584EN datasheet recommends. |
| 1 | Master input capacitor | 220 µF, 25 V, electrolytic | Master buck, before the converter. |
| 5 | Buck output capacitor | 470 µF, 16 V, electrolytic | One on each buck output. |
| 5 | Buck output ceramic | 100 nF, ceramic disc | One on each buck output. |
| 2 | Rear footwell decoupling | 100 nF, ceramic disc | One across each rear footwell LED's supply. |
| 10 | PWM divider, upper | 15 kΩ, ¼ W | Blue and amber, on each of the five nodes. |
| 10 | PWM divider, lower | 3.3 kΩ, ¼ W | Blue and amber, on each of the five nodes. |
| 2 | Ground-sense divider | 10 kΩ, ¼ W | Master only: the brown wire to the ADC, and the ADC to ground. |
| 8 | Data resistor | 330 Ω, ¼ W | One at each data input, plus the hops in the master chain. |
| 0–5 | Level shifter | 74AHCT125 or SN74AHCT125 | Only if 3.3 V data proves unreliable. Section 4.1. |
| 1 | Wire, power | 20 AWG silicone | Star +5 V and GND feed to the rear footwells. |
| 1 | Wire, signal | 30 AWG silicone, Tesa 51608 fleece tape | Signals and loom. |
| 1 | Perf-board | 5 × 5 × 7 cm, double-sided | Carrier boards. |
| 1 | Headers and connectors | 2.54 mm headers, 3-pin JST-XH sets | Socketed ESP32s, detachable LEDs. |
| 1 | CAN transceiver (optional) | SN65HVD230 3.3 V breakout, 120 Ω jumper open | Read-only CAN B on the master. |
| 1 | Filament and foil | Black PETG or ASA, 1.75 mm; aluminium foil tape | Enclosures and light-pipe reflectors. |

---

## 3. Power

### 3.1 Common Ground

The LEDs and the ESP32 of each node share one ground rail: the buck output ground. There are two grounds:

- **Master:** the buck input ground goes to the chassis grounding point.
- **Door nodes:** the buck input ground is the brown wire from the door control module (DCM).

Each node's ground is its buck output ground. Nothing else is connected to it. The master's ground sense is the only exception, and it reads the brown wire without changing the shared ground.

### 3.2 Master

The master runs from the 12 V (ignition) supply, through a 3 A fuse. It stays on whenever the ignition is on, whatever the lights are doing.

```
Switched 12 V ─[3 A fuse]─┬─[220 µF 25 V]─┬─[10 µF ceramic]─> buck IN+ ─> buck OUT 5.00 V ─┬─[470 µF 16 V]─┬─> ESP32 5 V
                          │               │                                              └─[100 nF]──────┴─> LED +5 V
Chassis ground ───────────┴───────────────┴──────────────────> buck IN− ─> buck OUT− (rail ground) ─> ESP32 GND, LED GND
```

Master PWM and ground sense. The master reads three wires from the original plug. The master's ground is the chassis point, but the car's lighting is referenced to the brown wire at the cabin DCM. Those two grounds can differ, so the master measures the brown wire as well. Each wire goes through its own divider, before any diode:

```
Blue   (+12 V PWM) ─[15 kΩ]─┬─> GPIO 2 (blue)
                            └─[3.3 kΩ]─ rail ground
Yellow (+12 V PWM) ─[15 kΩ]─┬─> GPIO 3 (amber)
                            └─[3.3 kΩ]─ rail ground
Brown  (car ground) ─[10 kΩ]─┬─> GPIO 0 (ground sense)
                             └─[10 kΩ]─ rail ground
```

### 3.3 Door Nodes

Each door node is powered from the car's PWM lines. When the car's lights are at level 0, there is no PWM, so the door node is dead. This is intended.

```
Blue   (+12 V PWM) ─|>|─ 1N5819 ─┐
Yellow (+12 V PWM) ─|>|─ 1N5819 ─┴─ junction ─┬─[100 µF 25 V low-ESR]─ brown (GND)
                                              │
                                              └─[NTC 10 Ω]─┬─[1000 µF 25 V]─ brown (GND)
                                                           │
                                                           └─[10 µF ceramic]─> buck IN+
brown (GND) ─> buck IN−, buck OUT−, ESP32 GND, LED GND
buck OUT 5.00 V ─┬─[470 µF 16 V]─┬─[100 nF]─> ESP32 5 V and LED +5 V
                 └───────────────┘
Blue   ─[15 kΩ]─┬─> GPIO 2   (divider from the line, before the diode)
                └─[3.3 kΩ]─ GND
Yellow ─[15 kΩ]─┬─> GPIO 3
                └─[3.3 kΩ]─ GND
```

### 3.4 Values to Confirm
- The DCM's overcurrent threshold, against the 1.2 A inrush.
- The NTC's warm resistance and energy rating.
- The car's PWM frequency, reported by /api/oem as blueHz and amberHz.
- Divider ADC headroom at 14.4 V (the 15 kΩ / 3.3 kΩ divider sits near the top of the ADC range).

## 4. Data Wiring

### 4.1 Start at 3.3 V

Test 3.3 V data with a 330 Ω series resistor first. Add a 74AHCT125 / SN74AHCT125 level shifter powered from the 5 V rail only on chains that show colour errors, flicker, or LEDs that stay off.

### 4.2 Master Chain (8 LEDs, GPIO 4)

Index 0 is FL footwell, indices 1–4 are the console frame (TL, TR, BL, BR), index 5 is FR footwell, index 6 is RR footwell, and index 7 is RL footwell. Use a dedicated 20 AWG star +5 V / GND feed and 100 nF decoupling across rear footwells.

### 4.3 Door Chains

Front doors use 3 LEDs (strip, handle, pocket); rear doors use 2 LEDs (strip, handle).

## 5. Antenna and Radio Placement

Keep PCB antennas clear of metal enclosures, wiring, and door skins.

## 6. Software

### 6.1 Arduino IDE

Install ESP32 board package (2.x or 3.x), Adafruit NeoPixel, and ArduinoJson v7. Board: ESP32C3 Dev Module, 4 MB flash, filesystem-capable partition scheme.

### 6.2 Folders

```
firmware/master/master.ino
firmware/master/data/index.html
firmware/slaves/slaves.ino
firmware/library/MBAmbient/              install once into Arduino libraries
```

### 6.3 Flashing the Master

Change `AP_PASSWORD` (at least 8 characters, UPPER CASE, lower case, numbers) before sharing the repository, then flash `master.ino`.

### 6.4 Flashing the Door Nodes

Uncomment one `#define DOOR_*` line (`DOOR_FL`, `DOOR_FR`, `DOOR_RL`, `DOOR_RR`) with `SHOW_DOOR_ID_ON_BOOT` set to `1`, verify the boot colour (FL red, FR green, RL blue, RR white), then set `SHOW_DOOR_ID_ON_BOOT` to `0` and reflash.

## 7. Bench Checks

1. Set MP1584EN outputs to 5.00 V at 12 V before connecting nodes.
2. Verify groundOffsetMv at /api/oem with chassis ground vs brown wire.
3. Confirm door identity boot colours.
4. Confirm LED chain order and 3.3 V data reliability.
5. Verify OEM PWM follow, level-0 off/dead behaviour, and level-1 under-load stability (no 1000 µF dip or brownout reset).
6. Verify master-off fallback to OEM within 2000 ms and recovery on reconnect.

## 8. Packet Loss

Check `DOOR_RR` (or furthest door from master node) in near-final placement during steady custom and mode switches. Set `DOOR_MODEM_SLEEP` to `0` if sleep causes drops.

## 9. Fitting

Fit enclosures with strain relief, fleece tape, and light guides; verify buck trim pots have not moved.

## 10. Commissioning in the Car

### 10.1 Confirm the car's lighting

Check brightness levels 1–6 and level 0 off across master and all four doors.

### 10.2 Calibrate the Car Levels and OEM Colours

Calibration values live in `mbambient_common.h` and require reflashing.
1. Open custom mode (6× CW dial steps within 5 s, ≤ 1.5 s gaps) and join `MB Ambient` WiFi.
2. Check `blueHz` and `amberHz` at `/api/oem`; set `PWM_WINDOW_US` to at least 4 PWM cycles (never below 3 ms) and confirm 14.4 V ADC headroom.
3. Record level 0 and levels 1–6 (`level`, `blueDuty`, `amberDuty`, `groundOffsetMv`).
4. Update `kOemLevelDutyPct[0..6]`, `OEM_OFF_DUTY` (between level 0 and level 1), and verify `PWM_FLOOR_MV and PWM_FLAT_MV` if noise or steady-line detection needs tuning.
5. Tune `kOemLevelBrightPct[1..5]` by eye (keep 0 = 0 and 6 = 100).
6. Tune `OEM_AMBER_*`, `OEM_ICE_*`, and `OEM_NEUTRAL_*` against stock lighting.
7. Reflash the nodes. Only bump `MB_CONFIG_VERSION` when changing defaults that affect saved NVS mode or preset—not on every colour, duty, or calibration tweak.

### 10.3 Wave, Presets and Trims

Adjust `kPresets` and default wave settings in `master.ino`, and H`ANDLE_LEVEL_PCT` / `POCKET_LEVEL_PCT` in `slaves.ino`, then reflash.

### 10.4 Confirm CAN Door Bits

Open one door at a time in custom mode, read `/api/can-log`, and verify `pollCan()` in `master.ino`.

### 10.5 Confirm Drive Mode Values

Cycle drive modes in custom mode, log ID/value in `/api/can-log`, and update the colour map in `pollCan()`.

### 10.6 A/B Test the Handle and Pocket

Start at `100` and trim as needed before the final door flash

### 10.7 Packet Loss

Record the section 8 check for each door

## 11. Troubleshooting
See the symptom table in the firmware notes: verify `#define DOOR_*`, `/api/can-log` mappings, 3.3 V data/level shifters, antenna clearance, and level-1 supply stability.
