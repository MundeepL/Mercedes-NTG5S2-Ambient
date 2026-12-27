# Hardware Assembly & Wiring Guide

Build **5 identical miniature power/sense nodes** on the bench before removing any vehicle trim:
- **1x Centre Console Master** (includes `SN65HVD230` CAN transceiver, drives 2 waterfall LEDs + 80 under-dash strip LEDs)
- **4x Door Slaves** (`DOOR_INDEX` `0` = Front Left, `1` = Front Right, `2` = Rear Left, `3` = Rear Right; each drives 1 door contour LED + 1 handle bowl LED)

---

## Step 1: Pre-Calibrate Buck Converters
1. Connect each **Mini-360 / MP1584EN** buck converter to a 12V bench power supply.
2. Adjust the tiny brass potentiometer with a screwdriver until a multimeter across `OUT+` and `OUT-` reads **`5.00V`**.
3. Lock the potentiometer screw with a drop of nail varnish or hot glue so road vibrations never shift the output voltage.

---

## Step 2: Node Power & Sense Circuit (Identical for All 5 Nodes)

```text
OEM 3-Pin Ambient Plug
 ├── Pin 1 (Blue +12V PWM) ──┬──|>|──(1N5819)──┐
 │                           └──[10kΩ]──┬──[3.3kΩ]── GND  (Midpoint -> ESP32-C3 GPIO 2)
 │                                      │
 ├── Pin 2 (Amber +12V PWM) ─┬──|>|──(1N5819)──┼──> [Buck IN+] ──> [Buck 5V OUT+] ──┬──> ESP32 5V
 │                           └──[10kΩ]──┬──[3.3kΩ]── GND  (Midpoint -> GPIO 3)      ├──> Cap (+)
 │                                                                                  └──> LEDs 5V
 └── Pin 3 (Brown Ground) ─────────────────────────> [Buck IN-] ──> [Buck GND OUT] ──┬──> ESP32 GND
                                                                                     ├──> Cap (- stripe)
                                                                                     └──> LEDs GND

ESP32-C3 GPIO 4 ──[330Ω Resistor]──> NeoPixel DIN
```

### Key Circuit Notes
- **Why Two `1N5819` Diodes?** The W205 switches `+12V` between Blue (`Polar`) and Amber (`Solar`) depending on the COMAND setting. Joining both wires through Schottky diodes (`stripe end` facing `Buck IN+`) ensures continuous power in all modes without back-feeding current into the car's SAM module.
- **Why `10kΩ` + `3.3kΩ` Voltage Dividers?** ESP32-C3 GPIO pins are **3.3V max**. Dividing `12V–14.8V` by `(10k + 3.3k) / 3.3k` yields a safe `2.98V–3.67V` signal while allowing `pulseIn()` to measure the factory PWM dimming duty cycle.
- **Why Place the `470µF` Capacitor on the `5V` Output?** Absorbs high-frequency NeoPixel PWM switching spikes so the ESP32-C3 never browns out, without smoothing out the upstream `12V` PWM dimming signal on `GPIO 2` and `GPIO 3`.

---

## Step 3: Master-Only Interior CAN (`CAN B`) Wiring

Wire a **3.3V `SN65HVD230`** CAN transceiver to the Centre Console Master ESP32-C3:

| `SN65HVD230` Pin | Connection |
| :--- | :--- |
| **`3.3V`** | ESP32-C3 `3V3` pin |
| **`GND`** | Common `GND` |
| **`CTX` (TX)** | ESP32-C3 `GPIO 5` |
| **`CRX` (RX)** | ESP32-C3 `GPIO 6` |
| **`CAN-H`** | W205 Interior `CAN B` **Brown / Red** twisted wire (behind centre console switch block) |
| **`CAN-L`** | W205 Interior `CAN B` **Brown** twisted wire (behind centre console switch block) |

*(Note: Keep the `120Ω` termination resistor jumper **open** when tapping mid-bus. The firmware runs in `TWAI_MODE_LISTEN_ONLY`, making it physically impossible to transmit frames or trigger dashboard fault codes).*

---

## Step 4: LED Chain Order & Trim Fitment
1. **Door Slaves (`×4`):** Solder `Pixel 0` (Door Contour Pipe) `DOUT` $ightarrow$ `Pixel 1` (Door Handle Bowl) `DIN`.
2. **Centre Console Master (`×1`):** Solder `Pixel 0` (Left Waterfall Pipe) $ightarrow$ `Pixel 1` (Right Waterfall Pipe) $ightarrow$ `Pixels 2–81` (Under-Dash Strip).
3. **Mounting:** Unclip the black factory 3-pin LED housing from each Mercedes acrylic light pipe, hot-glue the 10mm NeoPixel PCB flat against the polished pipe end, insulate the ESP32-C3 node in heatshrink + **19mm Tesa fleece loom tape**, and plug into the OEM 3-pin harness.
