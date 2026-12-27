# Hardware Assembly & Post-Install Verification

This guide walks through bench-preparing, wiring, and testing the five ESP32-C3 nodes on the factory 3-pin ambient harness. For optional read-only `CAN B` reactive wiring, refer to [Advanced CAN-Bus Integration](ADVANCED_SETUP.md).

## 1. Set Up the DC-DC Buck Converters
1. Power each `Mini-360` or `MP1584EN` regulator from a steady `12 V` bench source.
2. Turn the trim pot until your meter measures **`5.00 V`** across the output pads.
3. Dab hot glue or threadlocker onto the screw so road vibration will not alter the voltage.

## 2. Build the Five Perf-Board Carrier Nodes
Prepare **1× console master** (`master.ino`) and **4× door modules** (`slaves.ino`). On each door board, uncomment a single `#define` flag (`DOOR_FL`, `DOOR_FR`, `DOOR_RL`, or `DOOR_RR`) before flashing on the bench so the door trims never need reopening later.

```text
Factory 3-Pin Plug
 ├─ Blue (+12V PWM) ──┬──|>|──(1N5819)──┐
 │                    └──[10 kΩ]─┬─[3.3 kΩ]─ GND (to GPIO 2)
 │                               │
 ├─ Amber (+12V PWM) ─┬──|>|──(1N5819)──┼─[100µF 25V]─> [Buck IN+] ─> [5.00V OUT+] ─┬─> ESP32 5V
 │                    └──[10 kΩ]─┬─[3.3 kΩ]─ GND (to GPIO 3)                        ├─> [470µF 10V +]
 │                                                                                  └─> SK6812 +5V
 └─ Brown (GND) ──────────────────────────────────────> [Buck IN-] ─> [GND OUT] ────┬─> ESP32 GND
                                                                                    ├─> [470µF -]
                                                                                    └─> SK6812 GND

ESP32 GPIO 4 ──[330 Ω]──> SK6812 Data In
