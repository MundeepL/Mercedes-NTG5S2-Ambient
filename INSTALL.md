# Hardware Assembly & Post-Install Verification

This guide walks through bench-preparing, wiring, and testing the five ESP32-C3 nodes on the factory 3-pin ambient harness. For optional read-only `CAN B` reactive wiring, refer to [Advanced CAN-Bus Integration](ADVANCED_SETUP.md).

## 1. Set Up the DC-DC Buck Converters
1. Power each `Mini-360` or `MP1584EN` regulator from a steady `12 V` bench source.
2. Turn the trim pot until your meter measures **`5.00 V`** across the output pads (do not connect the ESP32-C3 or SK6812 LEDs until the voltage is locked in).
3. Dab hot glue, nail polish, or threadlocker onto the trim pot screw so road vibration cannot shift the output voltage.

## 2. Build the Five Perf-Board Carrier Nodes
Prepare **1× master node** (`master.ino`, mounted in the front-left footwell/fusebox area) and **4× door modules** (`slaves.ino`). On each door board, uncomment a single `#define` flag (`DOOR_FL`, `DOOR_FR`, `DOOR_RL`, or `DOOR_RR`) before flashing on the bench so the door cards never need reopening later.

### Master Wiring Diagram (Fuse-Tapped Power + OEM Sense)
```text
Front-Left Fusebox (Switched 12V Tap, 3A–5A fuse) ──> Buck IN+
Chassis Ground Bolt (FL Kick Panel) ────────────────> Buck IN-

OEM Ambient Plug (Sense Only - <0.8 mA load):
 ├─ Blue   (+12V PWM) ──[15 kΩ 1/4W]──┬──[3.3 kΩ 1/4W]── GND ──> GPIO 2
 ├─ Yellow (+12V PWM) ──[15 kΩ 1/4W]──┬──[3.3 kΩ 1/4W]── GND ──> GPIO 3
 └─ Brown  (OEM GND)  ───────────────────────────────> Common GND (tie to Buck GND)

Buck OUT (5.00V) ──┬──[470 µF 16V]──> ESP32 5V (unplug 5V or add 1N5819 before USB flash)
                   └──> Star 5V Power to LED0–LED7 (20 AWG pair to rear)
Buck GND ──────────┴──> ESP32 GND & SK6812 GND

ESP32 GPIO 4 ──[330 Ω]──> LED0 (FL) ──> LED1..LED4 (Console) ──> LED5 (FR)
                                                                 │
                     LED7 (RL) <──[330 Ω]── LED6 (RR) <──[330 Ω]─┘
```
*(Tip: Place a `100 nF` ceramic disc capacitor directly across `+5 V` and `GND` at `LED6` and `LED7` to keep the 5V rail clean after the 1.5 m center-tunnel run.)*

### Slaves Wiring Diagram (OEM PWM Powered + Fallback)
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

ESP32 GPIO 4 ──[330 Ω 1/4W]──> SK6812 Data In (Door LED1 -> LED2 -> LED3)
```

---

## 3. Bench Verification (Before Installing in the Car)
1. **Voltage Divider Safety Check:** Apply `14.4 V` across the `Blue` and `Yellow` inputs before plugging in the ESP32-C3. Confirm `GPIO 2` and `GPIO 3` read **`~2.60 V`** (never exceeding `3.30 V`).
2. **Low-Brightness PWM Brownout Test:** Feed a `12 V`, `100–200 Hz` PWM signal at **10% duty cycle** into a door slave board with all 3 SK6812 LEDs connected. Verify that:
   * The `1000 µF` capacitor charges cleanly without tripping current limits.
   * The `5.00 V` rail stays flat with no ESP32-C3 reboot loops.
3. **Fallback Mode Test:** Power up a door slave board without the master node powered on. Confirm that after the ~2-second ESP-NOW timeout, the door LEDs automatically track the bench PWM color and duty cycle.
4. **Master Chain Continuity Test:** Connect all 8 master-controlled SK6812-NW LEDs (`LED0` through `LED7`) using the full target wire lengths (`0.5 m`, `1.5 m`, `1.0 m`) and run a solid white/color sweep to confirm zero flicker on `LED6` and `LED7`.

---

## 4. In-Vehicle Installation & Post-Install Verification
1. **Master Fuse Tap (UK RHD Front-Left Footwell):**
   * Remove the front-left passenger footwell/dash end fuse cover and insert a `3 A` or `5 A` piggyback fuse tap into an **ignition/accessory-switched (`Terminal 15R`)** slot (verify with a multimeter that it switches off when the car sleeps).
   * Secure the master ground ring terminal to a factory chassis ground stud in the FL kick panel, and tie the OEM ambient `Brown` wire into the same ground reference.
2. **Center-Console-Only Routing (No Carpet Lift):**
   * Route `LED0` (FL footwell) → `LED1–LED4` (center console) → `LED5` (FR footwell behind lower dash).
   * Run the `1.5 m` twisted data/ground pair + `20 AWG` star `5 V` power pair straight down the center console tunnel, popping off the rear air vent trim to branch out to `LED6` (RR footwell) and `LED7` (RL footwell).
3. **Door Module Tie-In:**
   * Unplug the 3-pin ambient harness at each Door Control Module (DCM), connect the matching door slave board, and secure the perf-board with foam tape/zip ties away from the window regulator track.
4. **Final Vehicle Checks:**
   * **All 3 OEM Themes:** Cycle COMAND/Audio 20 through **Solar (Amber)**, **Polar (Ice Blue)**, and **Neutral (White)** to confirm neither power nor color sensing drops out in any mode.
   * **Minimum Brightness:** Set infotainment ambient brightness to **Level 1 (minimum)** with the engine off and confirm all 4 door nodes stay online without flickering.
   * **Sleep/Wake Cycle:** Lock the car, wait 5 minutes for `CAN B` / `Terminal 15R` sleep, and confirm all ambient LEDs and the master fuse tap power down completely.
