# Hardware Assembly & Post-Install Verification

This guide walks through bench-preparing, wiring, and testing the five ESP32-C3 nodes on the factory 3-pin ambient harness. For optional read-only `CAN B` reactive wiring, refer to [Advanced CAN-Bus Integration](ADVANCED_SETUP.md).

## 1. Set Up the DC-DC Buck Converters
1. Power each `Mini-360` or `MP1584EN` regulator from a steady `12 V` bench source.
2. Turn the trim pot until your meter measures **`5.00 V`** across the output pads.
3. Dab hot glue or threadlocker onto the screw so road vibration will not alter the voltage.

## 2. Build the Five Perf-Board Carrier Nodes
Prepare **1× console master** (`master.ino`) and **4× door modules** (`slaves.ino`). On each door board, uncomment a single `#define` flag (`DOOR_FL`, `DOOR_FR`, `DOOR_RL`, or `DOOR_RR`) before flashing on the bench so the door trims never need reopening later.

### Master Wiring Diagram
```text
Front-Left Fusebox (Switched 12V Tap, 3A–5A fuse) ──> Buck IN+
Chassis Ground Bolt (FL Kick Panel) ────────────────> Buck IN-

OEM Ambient Plug (Sense Only - <0.8 mA load):
 ├─ Blue   (+12V PWM) ──[15 kΩ]──┬──[3.3 kΩ]── GND ──> GPIO 2
 ├─ Yellow (+12V PWM) ──[15 kΩ]──┬──[3.3 kΩ]── GND ──> GPIO 3
 └─ Brown  (OEM GND)  ───────────────────────────────> Common GND (tie to Buck GND)

Buck OUT (5.00V) ──┬──[470 µF 16V]──> ESP32 5V
                   └──> Star 5V Power to LED0–LED7
```
### Slaves Wiring Diagram
```text
Door 3-Pin Plug (Brown = GND, Blue & Yellow = +12 V PWM)
 ├─ Blue   (+12 V PWM) ──┬──[15 kΩ 1/4W]──┬──[3.3 kΩ 1/4W]── GND  (to GPIO 2)
 │                       └──|>| (1N5819) ──┐
 │                                         ├──[10 Ω 0.5W]──┬──[1000 µF 25V]──> Buck IN+
 ├─ Yellow (+12 V PWM) ──┬──[15 kΩ 1/4W]──┬──[3.3 kΩ 1/4W]── GND  (to GPIO 3)
 │                       └──|>| (1N5819) ──┘               │
 └─ Brown  (GND) ──────────────────────────────────────────┴─────────────────> Buck IN-

Buck OUT (5.00 V) ──┬──[470 µF 16V]──> ESP32 5V (unplug 5V before USB flash)
                    └──> SK6812 +5V (3 LEDs)
Buck GND ───────────┴──> ESP32 GND & SK6812 GND

ESP32 GPIO 4 ──[330 Ω 1/4W]──> SK6812 Data In
```
