# Colours, Zones & Modes

## Modes & Controls
* **OEM Follow (`mode = 0`):** Reads the car's Blue and Amber PWM signals directly so the cabin behaves identically to the stock 3-colour system (*Solar*, *Polar*, *Neutral*)[cite: 1].
* **Custom Mode (`mode = 1`):** Unlocked by scrolling **6 steps forward within 5 seconds** on the COMAND Ambient Colour menu, triggering a ~3.2 s **Warm Champagne** cabin sweep before loading your active RGBW state (`r1..w1`, `r2..w2`) and animation (`0` Static, `1` Welcome, `2` Wave, `3` Drift)[cite: 1].
* **Phone-Free COMAND Wheel Cycling:** While in Custom Mode, each single forward or backward click on the COMAND scroll wheel steps directly through all **42 presets** in `presets.json` (`0–31` static single-colour shades with `anim: 0`, followed by `32–41` two-tone Color Worlds using `anim: 2` Wave or `anim: 3` Drift) and saves your selection automatically[cite: 1, 2]. Scrolling **6 rapid steps backward within 5 seconds** returns to OEM Mode and closes the Wi-Fi hotspot[cite: 1].
* **RGB + W White Mixing:** Dedicated Natural White (`W`) diodes on SK6812-NW LEDs are kept off on saturated/mid-tone colours (`0`) and reserved for light, pastel, and white shades (plus subtle two-tone endpoints where noted) to prevent mixing/dithering artefacts in the light guides[cite: 1].
* **Zone Balance:** Fine-tune `waterfallLvl`, `frontDoorLvl`, `rearDoorLvl`, and `handlePct` in the web tuner so direct light pipes stand out cleanly above indirect handle and pocket lighting[cite: 1].
* **Wi-Fi Tuner & OTA Updates:** Launches on demand at **`http://192.168.4.1`** / **`http://mb-ambient.local`** (`MB Ambient` network) when Custom Mode unlocks, providing live slider control, preset selection, and wireless uploads for `index.html`, `presets.json`, and `master.ino.bin`[cite: 1].

## Factory W205 Hardware Zones (2-Zone Split)
* **Zone 1 (Direct Trim Lines):** Waterfall centre console left/right light pipes and 4× upper door trim contours[cite: 1].
* **Zone 2 (Indirect Cabin Glow):** 4× footwell lamps, 4× interior door handle recesses, 4× lower map pockets, and the front cupholder/stowage compartment[cite: 1].
* **Door-Unified Color Worlds:** Pockets, bowls, and strips remain unified within each door under the updated zone arrangement; Color Worlds are separate animated presets from the `0–31` static bank[cite: 1, 2].

## Static Monochrome Palette (`0–31`, `anim: 0`)
All values are formatted as **`(R, G, B, W)`** tuned for **SK6812 Natural White (~4000K–4500K)** from a single 2 m reel[cite: 1, 2].

| Colour Family | Indices | Shades & RGBW Values |
| :--- | :--- | :--- |
| Reds, Corals & Ambers | 0–7 | 0: Pure Red `(255, 0, 0, 0)` · 1: Crimson `(215, 0, 35, 0)` · 2: Scarlet `(255, 28, 0, 0)` · 3: Coral Red `(255, 58, 18, 35)` · 4: Solar Orange `(255, 85, 0, 0)` · 5: Classic Amber `(255, 125, 0, 0)` · 6: Marigold `(255, 165, 0, 0)` · 7: Golden Yellow `(255, 205, 0, 0)` |
| Yellows & Greens | 8–12 | 8: Lemon `(225, 255, 0, 0)` · 9: Electric Lime `(135, 255, 0, 0)` · 10: Pure Green `(0, 255, 0, 0)` · 11: Emerald `(0, 235, 75, 0)` · 12: Mint Green `(65, 245, 165, 55)` |
| Teals, Cyans & Blues | 13–20 | 13: Turquoise `(0, 225, 205, 0)` · 14: Aqua `(0, 245, 245, 0)` · 15: Ice Cyan `(70, 210, 255, 65)` · 16: Sky Blue `(0, 165, 255, 0)` · 17: Glacier Blue `(0, 130, 235, 35)` · 18: Cobalt `(0, 85, 255, 0)` · 19: Royal Blue `(0, 35, 255, 0)` · 20: Deep Ocean `(0, 12, 195, 0)` |
| Violets, Magentas & Pinks | 21–27 | 21: Indigo `(45, 0, 255, 0)` · 22: Electric Violet `(105, 0, 255, 0)` · 23: Royal Purple `(165, 0, 255, 0)` · 24: Magenta `(235, 0, 235, 0)` · 25: Hot Pink `(255, 0, 170, 0)` · 26: Dawn Pink `(255, 75, 145, 55)` · 27: Deep Rose `(225, 0, 90, 0)` |
| Whites & Warm Tones | 28–31 | 28: Candlelight `(255, 55, 0, 140)` · 29: Warm White `(255, 80, 0, 180)` · 30: Neutral White `(0, 0, 0, 255)` · 31: Polar Ice White `(0, 25, 95, 235)`[cite: 1, 2] |

## Color Worlds (`32–41`, Animated Presets)
| Index | Color World | Anim | Endpoint 1 `(R1, G1, B1, W1)` | Endpoint 2 `(R2, G2, B2, W2)` |
| :--- | :--- | :--- | :--- | :--- |
| 32 | Ocean Blue | 3 (Drift) | `(0, 95, 255, 0)` | `(0, 185, 255, 0)` |
| 33 | Fire Red | 2 (Wave) | `(235, 10, 15, 0)` | `(255, 75, 0, 0)` |
| 34 | Purple Sky | 3 (Drift) | `(115, 0, 255, 0)` | `(185, 0, 215, 0)` |
| 35 | Dawn Red | 3 (Drift) | `(225, 15, 65, 0)` | `(255, 85, 25, 25)` |
| 36 | Jungle Green | 3 (Drift) | `(0, 95, 28, 0)` | `(48, 155, 24, 12)` |
| 37 | Sun Yellow | 2 (Wave) | `(255, 195, 0, 0)` | `(255, 135, 0, 0)` |
| 38 | Glacial Drift | 3 (Drift) | `(0, 130, 235, 35)` | `(0, 185, 255, 85)` |
| 39 | Coral Reef | 3 (Drift) | `(255, 58, 18, 35)` | `(255, 110, 45, 65)` |
| 40 | Deep Sea | 3 (Drift) | `(0, 18, 110, 0)` | `(0, 68, 150, 0)` |
| 41 | Sunset | 3 (Drift) | `(255, 115, 0, 0)` | `(205, 25, 145, 0)`[cite: 1, 2] |
