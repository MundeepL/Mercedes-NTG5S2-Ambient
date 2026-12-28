# Mercedes Multi-Zone Ambient Lighting Controller
OEM+ addressable RGBW ambient lighting system designed and tested using the following platforms: **Mercedes W205 (pre-facelift), iOS**

> **Status: Work in progress** — Interface (`index.html`), 3D-printed enclosures/couplers, and CAN-bus ID mappings are still being refined.

A DIY **ESP32-C3 + SK6812 RGBW (NeoPixel)** upgrade for pre-facelift **Mercedes-Benz C-Class (W205, 2014–2018)** cars equipped with the factory 3-colour ambient lighting (*Solar Amber, Polar Ice Blue, Neutral White*). It utilises the existing (no extra installation of wiring necessary) 3-pin ambient lighting wiring in each door and panel and existing acrylic light guides—paired with carrier nodes (can order the custom PCBs or use perf-board) and 3D-printed light-pipe couplers—for an OEM+ look without any rewiring, with additional read-only CAN-bus reactions as an optional advanced setup *(CAN bus data may differ between vehicles so installers may have to read own vehicle's data)*.

Also aimed at similar NTG 5.0–5.2 Mercedes models using the 3-wire analog PWM ambient layout (verify plugs before ordering):
* GLC-Class (X253 / C253, ~2015–2019 pre-facelift)
* S-Class (W222 / C217 / A217, ~2013–2017 pre-facelift)
* V-Class / Vito (W447, ~2014–2019)
* CLS-Class (C218 / X218, ~2014–2018) & E-Class (W212 / C207, ~2013–2016).

## Guides
* [Installation & Post-Install Checks](INSTALL.md) — Wiring, mounting, and the checks to run once fitted.
* [Colours, Zones & Modes](LIGHTMODES.md) — Colour tables, factory Color Worlds, and tuning controls.
* [Advanced CAN-Bus Integration](ADVANCED_SETUP.md) — Optional read-only `CAN B` wiring, ID capture, and reactive modes.

## Prerequisites & Shopping List
You do not need automotive software experience for the core build—just basic soldering, multimeter checks, USB flashing, and care when removing trim clips.

### Tools & Fabrication
* Soldering iron, solder, multimeter, wire strippers, heatshrink tubing, plastic trim removal tools, Arduino IDE, USB-C data cable, and a 3D printer (PETG or ASA filament recommended for heat resistance and longevity).

### Parts & Bill of Materials (5-Node Build + Spares)
| Qty | Component | Exact Spec to Order | Purpose |
| :--- | :--- | :--- | :--- |
| **6×** | **ESP32-C3 SuperMini** | USB-C, 4 MB Flash, single-sided SMD layout | 1× Centre Console Master + 4× Door Slaves + 1× Spare |
| **1×** | **SK6812 RGBW LED Strip** | `1 m`–`2 m`, **Natural White (4000 K–4500 K)**, `GRBW`, 800 kHz, `60 LEDs/m` (easier to cut/power than `144/m`), IP30 non-waterproof, black PCB | Cut out individual LEDs for use in light guides + short strips for footwells/cubby if you choose |
| **6×** | **DC-DC Buck Converter** | **Mini-360** (`17 × 11 mm`) or **MP1584EN**, bench-calibrated to `5.00 V` | Drops `12 V–14.4 V` car power to regulated `5.00 V` |
| **12–15×** | **Schottky Diodes** | `1N5819` (through-hole) | Power OR-ing on Blue & Yellow `+12 V` PWM lines (2×/node + spares) |
| **1/4 W Resistors** | **Divider & Data Pack** | `15× 15 kΩ`, `15× 3.3 kΩ`, `10× 330 Ω` | Safer `GPIO 2/3` voltage dividers (`~2.6 V` at `14.4 V`) + `GPIO 4` data protection |
| **Capacitors** | **Through-Hole Electrolytic** | `6× 100 µF` (`25 V+`), `6× 470 µF` (`16 V+`) | Input smoothing before buck + `5 V` output rail smoothing |
| **6×** | **Perf-Board & Headers** | `5 × 7 cm` double-sided perf-board + `2.54 mm` female pin headers | Socketed carrier boards (snapped to `18 × 12` holes per node, includes 1 spare) |
| **1×** | **Connectors & Wiring** | 3-pin `JST-XH` (`2.54 mm`) sets, `30 AWG` silicone wire, `Tesa 51608` fleece loom tape | Detachable LED leads, tight door routing, rattle-free wrapping |
| **1×** | **3D Filament & Foil Tape** | Black **PETG or ASA** (`1.75 mm`) + self-adhesive aluminium foil tape | Heat-resistant enclosures/couplers + internal light-pipe reflector |
| **1×** | **CAN Transceiver *(Optional)*** | `SN65HVD230` 3.3 V CAN breakout board (leave `120 Ω` jumper open) | Read-only `CAN B` listener on Master (`GPIO 5` / `GPIO 6`) |

*Optional extras: female sockets/headers make ESP32-C3 swaps easy without desoldering, and aluminium foil tape helps reflect light inside acrylic guides. Always confirm **Brown = GND** and **Blue / Yellow = +12 V PWM** on your actual harness before splicing.*

## How It Works
* **OEM Fallback & Directional Unlock:** Boots in the last saved state (`mode = 0` OEM, following factory 3-colour ambient lighting, or `mode = 1` Custom RGBW). Scrolling **6 steps forward within 5 seconds** on the COMAND Ambient Colour screen unlocks Custom Mode, breathes a soft ~3.4 s warm champagne/warm white wave across the cabin, and launches the **`MB Ambient`** Wi-Fi hotspot (`http://192.168.4.1` / `http://mb-ambient.local`); scrolling **6 steps backward within 5 seconds** returns to OEM Mode and closes Wi-Fi.
* **Phone-Free Preset Cycling:** Once Custom Mode is unlocked, single forward/backward clicks on the factory COMAND ambient wheel cycle directly through the `presets.json` colour table stored on the master—no phone required while driving.
* **True RGBW White Mixing:** Dedicated Natural White (`W`) diodes blend with `R,G,B` channels to reproduce crisp OEM-grade cool whites, warm ambers, and soft pastel tones without the colour shift of mixed RGB.
* **Flash-Once Wireless Door Sync:** The centre console master broadcasts a `SyncPacket` over **ESP-NOW** to the four door slaves (`DOOR_FL`, `DOOR_FR`, `DOOR_RL`, `DOOR_RR`), including per-door courtesy override masking (`doorMask`) so door cards never need to be opened again after initial install.
* **Unified Web UI & Over-the-Air Updates:** When **`MB Ambient`** Wi-Fi is active, `index.html` provides live RGBW/zone tuning plus an integrated OTA uploader (`/update`) for `index.html`, `presets.json`, and `master.ino.bin`.
* **Read-Only CAN (Optional Advanced Setup):** When wired, the master listens on `CAN B` at 125 kbps in `TWAI_MODE_LISTEN_ONLY`, triggering per-door courtesy white and Dynamic Select drive-mode pulses without ever transmitting onto the vehicle bus.

## Repository Structure
* `README.md` — Project overview, shopping list, architecture summary, and builder notes.
* `INSTALL.md` — Step-by-step build, trim fitment, and post-install checks.
* `index.html` — Web UI to edit settings, viewable on devices connected to the `MB Ambient` Wi-Fi network.
* `LIGHTMODES.md` — RGBW colour tables, zones, and animation settings.
* `ADVANCED_SETUP.md` — Optional `CAN B` tap and ID-sniffing workflow for door-open and drive-mode reactions.
* `firmware/` — `master/master.ino`, `slaves.ino`, and `master/presets.json`.
* `hardware/` — KiCad schematic, perf-board layout, and 3D-printable enclosures/couplers *(WIP)*.

## Builder Notes & Known WIP Items
* Finalise `index.html` single-page tuner and unified `/update` drawer (`presets.json`, `index.html`, `master.ino.bin`).
* Design 3D-printable PETG/ASA node enclosures and optical light-guide couplers for the W205 door and waterfall acrylic pipes.
* Verify starter `CAN B` IDs (`0x236` door status, `0x240` Dynamic Select) on the target UK RHD vehicle via `/api/can-log`.
