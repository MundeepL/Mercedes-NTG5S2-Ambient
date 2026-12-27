---

### `PREREQUISITES.md`

```markdown
# Prerequisites & Parts

You do not need automotive software experience for the core build, just comfort with basic soldering, USB flashing, multimeter checks, and carefully removing interior trim[cite: 1, 2, 3, 4].

## Core Build (Plug & Play)
- **Tools:** Soldering iron, multimeter, wire strippers, heatshrink, 19mm Tesa fleece tape, plastic trim tools, Arduino IDE + USB data cable[cite: 2, 3, 4].
- **Controllers:** 5× ESP32-C3 boards (1 Master + 4 Door Slaves, with `DOOR_INDEX` set to `0`–`3`)[cite: 2, 4, 5].
- **Power & protection (per node):** Buck converter set to `5.00V`, 2× `1N5819` diodes, `10kΩ` + `3.3kΩ` dividers on `GPIO 2`/`3`, `330Ω` resistor on `GPIO 4`, and a `470µF` capacitor on the `5V` rail[cite: 2, 4, 5].
- **LEDs:** `SK6812` / NeoPixel (`GRB`, `800kHz`) for waterfall, under-dash, door contours, and handle bowls[cite: 2, 3, 4, 5].

## Optional CAN-Bus Add-On
- **1× `SN65HVD230`** 3.3V CAN transceiver on the Master only (keep the `120Ω` termination jumper open mid-bus)[cite: 3, 4].
