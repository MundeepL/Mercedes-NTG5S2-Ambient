# Colours, Zones & Modes

## Modes & Controls
* **`mode = 0` (OEM Follow):** Tracks the factory *Solar*, *Polar*, and *Neutral* PWM state.
* **`mode = 1` (Custom Mode):** Uses primary (`r1, g1, b1`) and drift (`r2, g2, b2`) RGB values with `anim`:
  * `0`: Static Glow
  * `1`: Welcome Cascade
  * `2`: Front-to-Back Wave (`waveSpeed`, `waveDepth`, `phaseStep`)
  * `3`: Two-Tone Spatial Drift
* **Zone caps & balance:** Adjust `dashLvl`, `waterfallLvl`, `frontDoorLvl`, `rearDoorLvl`, and `handlePct` in the tuner to keep trim lines crisp without overpowering indirect glow.
* **BLE updates:** Write `R,G,B` to characteristic `beb5483e-36e1-4688-b7f5-ea07361b26a8` (service `4fafc201-1fb5-459e-8fcc-c5c9c331914b`). This updates the primary colour (`r1, g1, b1`) and switches to Custom Mode.
* **Wi-Fi tuner:** Open on demand at `192.168.4.1` (`W205-POC-Tuner`) after the colour-flip trigger, then use **Preview Live** or **Save & Close Wi-Fi**.

## Factory W205 Hardware Zones (2-Zone Split)
* **Zone 1 (Direct Trim Lines):** Waterfall centre console left/right light pipes and 4× upper door trim contours.
* **Zone 2 (Indirect Cabin Glow):** 4× footwell lamps, 4× interior door handle recesses, 4× lower map pockets, and the front cupholder/stowage compartment.

## MBUX Classic Monochrome Reference (Grouped by Family)
| Colour Family | Indices | Shades & RGB Values |
| :--- | :--- | :--- |
| Reds & Corals | 0–5, 56–59 | 0: Pure Red `(255, 0, 0)` · 1: Crimson `(255, 15, 0)` · 2: Scarlet `(255, 30, 0)` · 3: Vermilion `(255, 45, 0)` · 4: Coral Red `(255, 60, 0)` · 5: Sunset Red `(255, 75, 0)` · 56: Ruby `(255, 0, 70)` · 57: Berry Red `(255, 0, 50)` · 58: Cherry `(255, 0, 30)` · 59: Carmine `(255, 0, 15)` |
| Oranges & Ambers | 6–10 | 6: Solar Orange `(255, 90, 0)` · 7: Vivid Orange `(255, 110, 0)` · 8: Classic Amber `(255, 130, 0)` · 9: Warm Amber `(255, 150, 0)` · 10: Marigold `(255, 170, 0)` |
| Yellows | 11–15 | 11: Golden Yellow `(255, 190, 0)` · 12: Sun Yellow `(255, 210, 0)` · 13: Bright Yellow `(255, 230, 0)` · 14: Lemon `(240, 255, 0)` · 15: Lime Yellow `(200, 255, 0)` |
| Greens | 16–23 | 16: Chartreuse `(160, 255, 0)` · 17: Electric Lime `(120, 255, 0)` · 18: Leaf Green `(80, 255, 0)` · 19: Meadow Green `(40, 255, 0)` · 20: Pure Green `(0, 255, 0)` · 21: Jungle Green `(0, 255, 35)` · 22: Emerald `(0, 255, 70)` · 23: Jade `(0, 255, 105)` |
| Teals & Cyans | 24–29 | 24: Mint Green `(0, 255, 140)` · 25: Seafoam `(0, 255, 175)` · 26: Turquoise `(0, 255, 210)` · 27: Aqua `(0, 255, 240)` · 28: Bright Cyan `(0, 235, 255)` · 29: Ice Cyan `(0, 210, 255)` |
| Blues | 30–39 | 30: Sky Blue `(0, 185, 255)` · 31: Polar Blue `(0, 160, 255)` · 32: Malibu Blue `(0, 135, 255)` · 33: Azure `(0, 110, 255)` · 34: Cobalt `(0, 85, 255)` · 35: Bright Blue `(0, 60, 255)` · 36: Royal Blue `(0, 35, 255)` · 37: Deep Ocean `(0, 15, 255)` · 38: Twilight Blue `(15, 0, 255)` · 39: Indigo `(35, 0, 255)` |
| Purples & Violets | 40–47 | 40: Deep Indigo `(55, 0, 255)` · 41: Electric Violet `(75, 0, 255)` · 42: Ultraviolet `(95, 0, 255)` · 43: Royal Purple `(115, 0, 255)` · 44: Amethyst `(135, 0, 255)` · 45: Vivid Purple `(155, 0, 255)` · 46: Orchid `(175, 0, 255)` · 47: Neon Purple `(195, 0, 255)` |
| Magentas & Pinks | 48–55 | 48: Bright Magenta `(215, 0, 255)` · 49: Fuchsia `(235, 0, 255)` · 50: Electric Pink `(255, 0, 245)` · 51: Hot Pink `(255, 0, 215)` · 52: Flamingo `(255, 0, 185)` · 53: Neon Rose `(255, 0, 155)` · 54: Dawn Pink `(255, 0, 125)` · 55: Deep Rose `(255, 0, 95)` |
| Whites | 60–63 | 60: Candlelight `(255, 147, 41)` · 61: Warm White `(255, 167, 87)` · 62: Neutral White `(255, 217, 179)` · 63: Polar Ice White `(230, 240, 255)` |

## Factory Color Worlds (Mapped to W205 Zones)
| Color World | Zone 1: Console & Door Trim Strips | Zone 2: Footwells, Handle Recesses, Pockets & Cupholder |
| :--- | :--- | :--- |
| Ocean Blue | Royal Blue `(0, 51, 255)` | Bright Cyan `(0, 229, 255)` |
| Fire Red | Crimson Red `(255, 0, 21)` | Solar Orange `(255, 85, 0)` |
| Purple Sky | Ultraviolet `(119, 0, 255)` | Bright Magenta `(255, 0, 136)` |
| Dawn Red | Deep Rose `(255, 0, 102)` | Warm Amber `(255, 119, 0)` |
| Jungle Green | Emerald Green `(0, 204, 68)` | Sun Yellow `(255, 238, 0)` |
| Sun Yellow | Golden Yellow `(255, 204, 0)` | Vivid Orange `(255, 68, 0)` |
| Glacier Blue | Polar Ice White `(230, 240, 255)` | Glacier Blue `(0, 119, 255)` |
| Coral Red | Coral Red `(255, 64, 51)` | Warm Peach `(255, 170, 102)` |
| Deep Sea | Deep Ocean `(0, 17, 170)` | Seafoam `(0, 255, 170)` |
| Sunset | Classic Amber `(255, 136, 0)` | Electric Violet `(153, 0, 255)` |
