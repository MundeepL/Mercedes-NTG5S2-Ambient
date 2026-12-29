# Colours, modes and controls

This is the user reference: how to change modes and presets, and what each preset looks like. Firmware details are in [FIRMWARE.md](FIRMWARE.md).

---

## 1. Modes

| Mode | Shown on the car as | What it does |
| :--- | :--- | :--- |
| **OEM** | Stock behaviour | Follows the car's own stock lighting: neutral white, amber or ice. Brightness follows the car's dimmer. No animation. |
| **Custom** | Your chosen colours | Shows the current preset. Brightness follows the car's dimmer, multiplied by the sliders. Presets can be static, wave or drift. |

---

## 2. Using the COMAND dial

The dial is the only control needed in the car. It works without a phone.

| Action | In OEM | In custom |
| :--- | :--- | :--- |
| Turn clockwise (one step) | Changes the stock colour: neutral → amber → ice. | Next preset. |
| Turn anticlockwise (one step) | Does nothing. | Previous preset. |
| Six steps clockwise within 5 seconds | Switches to **custom**. The champagne breath plays. | Does nothing. |
| Six steps anticlockwise within 5 seconds | Does nothing. | Switches to **OEM**. The champagne breath plays. |

Presets wrap around at both ends. The dial is ignored during the champagne breath, so a step made during it does not change anything.

A mode change needs six steps in one direction, all within 5 seconds, with no gap longer than 1.5 seconds between steps. Ordinary adjustments don't start it.

The current mode is saved straight away. The last custom preset is saved once it has stayed selected for 1.5 seconds, so a fast run through the presets is saved once, at the end. Both survive a power cycle. Brightness is read from the car every time, so it is never saved. The brightness sliders return to their defaults after the car is switched off.

---

## 3. Champagne breath and drive-mode change

- **Mode switch (champagne breath):** a single soft breath in warm champagne, lasting about 3.2 seconds. It plays whenever the mode changes, in either direction. The current colour fades through it and back.
- **Drive-mode change:** when the car's drive mode changes (custom mode only), the car's lights ramp up in the drive-mode colour, hold for 5 seconds, and ramp back. If the driver changes mode again during the hold, the sequence restarts in the new colour.

---

## 4. Brightness and zone sliders

The car's own dimmer controls the overall brightness in custom mode. It has six steps. Level 0 means no signal from the car: the console and footwell LEDs switch off, and the door LEDs lose power. Level 1 is the minimum brightness, and levels 2 to 5 step evenly up to level 6, which is full brightness. The web UI can then adjust:

| Slider | Affects | Notes |
| :--- | :--- | :--- |
| Overall brightness | All zones, in custom mode | Multiplies the dimmer. |
| Centre console | The four console frame LEDs | |
| Doors | All door LEDs, front and rear | Handle and pocket trims are fixed in the firmware, not on the slider. |
| Footwells | The four footwell LEDs | |

Sliders do not apply in OEM mode, which stays as stock.

---

## 5. Door ajar

When a door opens (custom mode only), its LEDs and its footwell fade to a courtesy colour (white, by default) over half a second. The coloured channels dim, so the courtesy colour is easier to see. When the door closes, the LEDs fade back to whatever they were showing.

Only the open door is affected. The other doors and the console frame are not affected.

---

## 6. Animations

Each preset has one of three animations:

- **Static:** one colour, constant.
- **Wave:** swings between two colours at a set speed. The depth controls how far it swings. Each corner of the car is offset slightly, so the wave runs across the front and then down the back.
- **Drift:** blends slowly between two colours over a fixed 4-second cycle. The back of the car lags the front by a quarter cycle.

The wave speed, depth and phase are shared by all presets. The defaults are a speed of 5 (a 5-second cycle), a depth of 40 % and a phase step of 64.

---

## 7. Built-in presets (42)

All 42 presets are built into the master firmware. Indices 0–31 are static colours, and indices 32–41 are colour worlds. Values are R, G, B, W (0–255).

### Static colours (0–31)

| Index | Name | R1, G1, B1, W1 |
| ---: | :--- | :--- |
| 0 | Pure Red | 255, 0, 0, 0 |
| 1 | Crimson | 215, 0, 35, 0 |
| 2 | Scarlet | 255, 28, 0, 0 |
| 3 | Coral Red | 255, 58, 18, 35 |
| 4 | Solar Orange | 255, 85, 0, 0 |
| 5 | Classic Amber | 255, 125, 0, 0 |
| 6 | Marigold | 255, 165, 0, 0 |
| 7 | Golden Yellow | 255, 205, 0, 0 |
| 8 | Lemon | 225, 255, 0, 0 |
| 9 | Electric Lime | 135, 255, 0, 0 |
| 10 | Pure Green | 0, 255, 0, 0 |
| 11 | Emerald | 0, 235, 75, 0 |
| 12 | Mint Green | 65, 245, 165, 55 |
| 13 | Turquoise | 0, 225, 205, 0 |
| 14 | Aqua | 0, 245, 245, 0 |
| 15 | Ice Cyan | 70, 210, 255, 65 |
| 16 | Sky Blue | 0, 165, 255, 0 |
| 17 | Glacier Blue | 0, 130, 235, 35 |
| 18 | Cobalt | 0, 85, 255, 0 |
| 19 | Royal Blue | 0, 35, 255, 0 |
| 20 | Deep Ocean | 0, 12, 195, 0 |
| 21 | Indigo | 45, 0, 255, 0 |
| 22 | Electric Violet | 105, 0, 255, 0 |
| 23 | Royal Purple | 165, 0, 255, 0 |
| 24 | Magenta | 235, 0, 235, 0 |
| 25 | Hot Pink | 255, 0, 170, 0 |
| 26 | Dawn Pink | 255, 75, 145, 55 |
| 27 | Deep Rose | 225, 0, 90, 0 |
| 28 | Candlelight | 255, 55, 0, 140 |
| 29 | Warm White | 255, 80, 0, 180 |
| 30 | Neutral White | 0, 0, 0, 255 |
| 31 | Polar Ice White | 0, 25, 95, 235 |

### Colour worlds (32–41)

Each colour world has two colours, A and B, and an animation.

| Index | Name | Animation | Colour A (R, G, B, W) | Colour B (R, G, B, W) |
| ---: | :--- | :--- | :--- | :--- |
| 32 | Ocean Blue | Drift | 0, 95, 255, 0 | 0, 185, 255, 0 |
| 33 | Fire Red | Wave | 235, 10, 15, 0 | 255, 75, 0, 0 |
| 34 | Purple Sky | Drift | 115, 0, 255, 0 | 185, 0, 215, 0 |
| 35 | Dawn Red | Drift | 225, 15, 65, 0 | 255, 85, 25, 25 |
| 36 | Jungle Green | Drift | 0, 95, 28, 0 | 48, 155, 24, 12 |
| 37 | Sun Yellow | Wave | 255, 195, 0, 0 | 255, 135, 0, 0 |
| 38 | Glacial Drift | Drift | 0, 130, 235, 35 | 0, 185, 255, 85 |
| 39 | Coral Reef | Drift | 255, 58, 18, 35 | 255, 110, 45, 65 |
| 40 | Deep Sea | Drift | 0, 18, 110, 0 | 0, 68, 150, 0 |
| 41 | Sunset | Drift | 255, 115, 0, 0 | 205, 25, 145, 0 |

---

## 8. Colour notes

- The white (W) channel uses the strip's natural white (about 4000–4500 K). A preset that mixes W with R, G and B will look different from one that does not. Judge the presets on the car, not on a screen.
- Presets were entered as RGBW values. Colours that look right on a screen may need adjusting in the car. Changes are made in `kPresets` in `master.ino`, and the firmware must be reflashed.
- Adding or changing a preset means editing the firmware. There is no preset file on the device.
