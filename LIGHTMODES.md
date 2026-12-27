# Colours, Zones & Modes

## Modes & Controls
* **Stealth OEM Follow (`mode = 0`):** Reads the car's Blue and Amber PWM signals directly so the cabin behaves identically to the stock 3-colour system (*Solar*, *Polar*, *Neutral*).
* **Custom Mode (`mode = 1`):** Unlocked by scrolling **6 steps forward within 5 seconds** on the COMAND Ambient Colour menu, triggering a ~3.2 s **Warm Champagne** cabin sweep before loading your active RGBW state (`r1..w1`, `r2..w2`) and animation (`0` Static, `1` Welcome, `2` Wave, `3` Drift).
* **Phone-Free COMAND Wheel Cycling:** While in Custom Mode, each single forward or backward click on the COMAND scroll wheel steps directly through all **74 presets** in `presets.json` (`0–63` monochrome shades followed by `64–73` two-tone Color Worlds) and saves your selection automatically. Scrolling **6 rapid steps backward within 5 seconds** returns to Stealth OEM Mode and closes the Wi-Fi hotspot.
* **RGB + W White Mixing:** Dedicated Natural White (`W`) diodes blend with `R, G, B` channels for accurate cool whites, warm whites, and soft pastels without RGB colour shift.
* **Zone Balance:** Fine-tune `waterfallLvl`, `frontDoorLvl`, `rearDoorLvl`, and `handlePct` in the web tuner so direct light pipes stand out cleanly above indirect handle and pocket lighting.
* **Wi-Fi Tuner & OTA Updates:** Launches on demand at **`http://192.168.4.1`** / **`http://mb-ambient.local`** (`MB Ambient` network) when Custom Mode unlocks, providing live slider control, preset selection, and wireless uploads for `index.html`, `presets.json`, and `master.ino.bin`.

## Factory W205 Hardware Zones (2-Zone Split)
* **Zone 1 (Direct Trim Lines):** Waterfall centre console left/right light pipes and 4× upper door trim contours.
* **Zone 2 (Indirect Cabin Glow):** 4× footwell lamps, 4× interior door handle recesses, 4× lower map pockets, and the front cupholder/stowage compartment.

## MBUX Classic Monochrome Reference (Grouped by Family)
All values are formatted as **`(R, G, B, W)`** tuned for **SK6812 Natural White (~4000K–4500K)**.

| Colour Family | Indices | Shades & RGBW Values |
| :--- | :--- | :--- |
| Reds & Corals | 0–5, 56–59 | 0: Pure Red `(255, 0, 0, 0)` · 1: Crimson `(255, 15, 0, 0)` · 2: Scarlet `(255, 30, 0, 0)` · 3: Vermilion `(255, 45, 0, 0)` · 4: Coral Red `(255, 50, 0, 25)` · 5: Sunset Red `(255, 65, 0, 20)` · 56: Ruby `(255, 0, 70, 0)` · 57: Berry Red `(255, 0, 50, 0)` · 58: Cherry `(255, 0, 30, 0)` · 59: Carmine `(255, 0, 15, 0)` |
| Oranges & Ambers | 6–10 | 6: Solar Orange `(255, 90, 0, 0)` · 7: Vivid Orange `(255, 110, 0, 0)` · 8: Classic Amber `(255, 130, 0, 0)` · 9: Warm Amber `(255, 145, 0, 15)` · 10: Marigold `(255, 165, 0, 20)` |
| Yellows | 11–15 | 11: Golden Yellow `(255, 190, 0, 0)` · 12: Sun Yellow `(255, 210, 0, 0)` · 13: Bright Yellow `(255, 230, 0, 15)` · 14: Lemon `(240, 255, 0, 20)` · 15: Lime Yellow `(200, 255, 0, 0)` |
| Greens | 16–23 | 16: Chartreuse `(160, 255, 0, 0)` · 17: Electric Lime `(120, 255, 0, 0)` · 18: Leaf Green `(80, 255, 0, 0)` · 19: Meadow Green `(40, 255, 0, 0)` · 20: Pure Green `(0, 255, 0, 0)` · 21: Jungle Green `(0, 255, 35, 0)` · 22: Emerald `(0, 255, 70, 0)` · 23: Jade `(0, 255, 105, 15)` |
| Teals & Cyans | 24–29 | 24: Mint Green `(0, 255, 140, 30)` · 25: Seafoam `(0, 255, 175, 35)` · 26: Turquoise `(0, 255, 210, 15)` · 27: Aqua `(0, 255, 240, 0)` · 28: Bright Cyan `(0, 235, 255, 0)` · 29: Ice Cyan `(0, 195, 255, 45)` |
| Blues | 30–39 | 30: Sky Blue `(0, 170, 255, 40)` · 31: Polar Blue `(0, 145, 255, 35)` · 32: Malibu Blue `(0, 135, 255, 0)` · 33: Azure `(0, 110, 255, 0)` · 34: Cobalt `(0, 85, 255, 0)` · 35: Bright Blue `(0, 60, 255, 0)` · 36: Royal Blue `(0, 35, 255, 0)` · 37: Deep Ocean `(0, 15, 255, 0)` · 38: Twilight Blue `(15, 0, 255, 0)` · 39: Indigo `(35, 0, 255, 0)` |
| Purples & Violets | 40–47 | 40: Deep Indigo `(55, 0, 255, 0)` · 41: Electric Violet `(75, 0, 255, 0)` · 42: Ultraviolet `(95, 0, 255, 0)` · 43: Royal Purple `(115, 0, 255, 0)` · 44: Amethyst `(135, 0, 255, 15)` · 45: Vivid Purple `(155, 0, 255, 0)` · 46: Orchid `(175, 0, 255, 25)` · 47: Neon Purple `(195, 0, 255, 0)` |
| Magentas & Pinks | 48–55 | 48: Bright Magenta `(215, 0, 255, 0)` · 49: Fuchsia `(235, 0, 255, 0)` · 50: Electric Pink `(255, 0, 245, 0)` · 51: Hot Pink `(255, 0, 215, 0)` · 52: Flamingo `(255, 0, 185, 20)` · 53: Neon Rose `(255, 0, 155, 0)` · 54: Dawn Pink `(255, 0, 125, 30)` · 55: Deep Rose `(255, 0, 95, 0)` |
| Whites | 60–63 | 60: Candlelight `(255, 110, 0, 120)` · 61: Warm White `(255, 140, 20, 200)` · 62: Neutral White `(0, 0, 0, 255)` · 63: Polar Ice White `(0, 90, 255, 220)` |

## Factory Color Worlds (Mapped to W205 Zones)
| Color World | Zone 1: Console & Door Trim Strips | Zone 2: Footwells, Handle Recesses, Pockets & Cupholder |
| :--- | :--- | :--- |
| Ocean Blue | Royal Blue `(0, 51, 255, 0)` | Bright Cyan `(0, 229, 255, 0)` |
| Fire Red | Crimson Red `(255, 0, 21, 0)` | Solar Orange `(255, 85, 0, 0)` |
| Purple Sky | Ultraviolet `(119, 0, 255, 0)` | Bright Magenta `(255, 0, 136, 0)` |
| Dawn Red | Deep Rose `(255, 0, 102, 0)` | Warm Amber `(255, 119, 0, 15)` |
| Jungle Green | Emerald Green `(0, 204, 68, 0)` | Sun Yellow `(255, 238, 0, 0)` |
| Sun Yellow | Golden Yellow `(255, 204, 0, 0)` | Vivid Orange `(255, 68, 0, 0)` |
| Glacier Blue | Polar Ice White `(0, 90, 255, 220)` | Glacier Blue `(0, 119, 255, 25)` |
| Coral Red | Coral Red `(255, 50, 0, 25)` | Warm Peach `(255, 135, 30, 85)` |
| Deep Sea | Deep Ocean `(0, 17, 170, 0)` | Seafoam `(0, 255, 170, 35)` |
| Sunset | Classic Amber `(255, 136, 0, 0)` | Electric Violet `(153, 0, 255, 0)` |
