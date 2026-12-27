# Installation & Post-Install Checks

This guide covers the plug-and-play build (5× ESP32-C3 nodes tapping the factory 3-pin ambient plugs) and the checks to run once everything is fitted. For optional `CAN B` wiring and ID capture, see [Advanced CAN-Bus Add-On](ADVANCED_CAN.md).

## 1. Pre-Calibrate the Buck Converters
1. Connect each buck converter (`Mini-360` / `MP1584EN`) to a 12 V bench supply.
2. Adjust the brass potentiometer until a multimeter across `OUT+` and `OUT-` reads **`5.00 V`**.
3. Lock the screw with a drop of nail varnish or hot glue so vibration cannot shift it.

## 2. Wire the 5 Identical Power & Sense Nodes
Build **1× centre console master** and **4× door slaves** (`DOOR_INDEX`: `0` = FL, `1` = FR, `2` = RL, `3` = RR):

```text
OEM 3-Pin Ambient Plug
 ├── Pin 1 (Blue +12V PWM) ──┬──|>|──(1N5819)──┐
 │                           └──[10 kΩ]──┬──[3.3 kΩ]── GND  (Midpoint -> ESP32-C3 GPIO 2)
 │                                       │
 ├── Pin 2 (Amber +12V PWM) ─┬──|>|──(1N5819)──┼──> [Buck IN+] ──> [Buck 5V OUT+] ──┬──> ESP32 5V
 │                           └──[10 kΩ]──┬──[3.3 kΩ]── GND  (Midpoint -> GPIO 3)      ├──> Cap (+)
 │                                                                                   └──> LEDs 5V
 └── Pin 3 (Brown Ground) ──────────────────────────> [Buck IN-] ──> [Buck GND OUT] ──┬──> ESP32 GND
                                                                                      ├──> Cap (- stripe)
                                                                                      └──> LEDs GND

ESP32-C3 GPIO 4 ──[330 Ω Resistor]──> NeoPixel DIN
