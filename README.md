# Mercedes Multi-Zone Ambient Lighting Controller
OEM+ addressable RGBW ambient lighting system designed and tested using the following platforms: **Mercedes W205 (pre-facelift), iOS**

> **Status: Work in progress** — Colours, interface, 3D-printed enclosures/couplers, and CAN-bus features are still being refined.

A DIY **ESP32-C3 + SK6812 RGBW (NeoPixel)** upgrade for pre-facelift **Mercedes-Benz C-Class (W205, 2014–2018)** cars equipped with the factory 3-colour ambient lighting (*Solar Amber, Polar Ice Blue, Neutral White*). It utilises the existing 3-pin ambient lighting wiring and OEM acrylic light guides—paired with custom perf-board carrier nodes and 3D-printed light-pipe couplers—for an OEM+ look without any rewiring, with additional CAN-bus reactions as an optional advanced setup.

Also aimed at similar NTG 5.0–5.2 Mercedes models using the 3-wire analog PWM ambient layout (verify plugs before ordering):
* GLC-Class (X253 / C253, ~2015–2019 pre-facelift)
* S-Class (W222 / C217 / A217, ~2013–2017 pre-facelift)
* V-Class / Vito (W447, ~2014–2019)
* CLS-Class (C218 / X218, ~2014–2018) & E-Class (W212 / C207, ~2013–2016).

## Guides
* [Installation & Post-Install Checks](INSTALL.md) — Wiring, mounting, and the checks to run once fitted.
* [Colours, Zones & Modes](LIGHTMODES.md) — Colour tables, factory Color Worlds, and tuning controls.
* [Advanced CAN-Bus Integration](ADVANCED_SETUP.md) — Optional read-only `CAN B` wiring, ID capture, and reactive modes.

## Prerequisites & Parts
You do not need automotive software experience for the core build. Just basic soldering, multimeter checks, USB flashing, and care removing trim clips:
* **Tools & Fabrication:** Soldering iron, multimeter, wire strippers, heatshrink, fleece loom tape, plastic trim tools, Arduino IDE, USB data cable, and a 3D printer (PETG or ASA filament recommended for cabin heat resistance).
* **Core hardware:** 5× ESP32-C3 boards (1 master + 4 door slaves), 5× perf-board carrier assemblies, 5× buck converters set to `5.00 V`, `SK6812` RGBW NeoPixel LEDs (`GRBW`, 800 kHz, Natural White ~4000K–4500K), plus per-node `1N5819` diodes, `10 kΩ`/`3.3 kΩ` dividers on `GPIO 2`/`3`, a `330 Ω` data resistor on `GPIO 4`, and a `470 µF` capacitor on the `5 V` rail.
* **3D-Printed Parts:** Custom node enclosures and optical couplers to mate the `SK6812` emitters flush to the OEM acrylic light guides.
* **Optional CAN hardware (master only):** 1× `SN65HVD230` 3.3 V CAN transceiver with the `120 Ω` termination jumper left open mid-bus.

## How It Works
* **OEM fallback first:** Each node reads data from the existing ambient lighting `Blue` and `Amber` PWM lines (`GPIO 2` and `GPIO 3`) so factory colours and dimming work seamlessly.
* **True RGBW White Mixing:** Dedicated `W` channel diodes blend with `R,G,B` values to reproduce crisp OEM-grade cool whites, warm ambers, and soft pastel tones without the colour shift of mixed RGB.
* **Wireless sync:** The centre console master module broadcasts a packed `SyncPacket` over **ESP-NOW** to the four door slaves and saves state in NVS flash (`Preferences`).
* **Audio-friendly operation:** BLE (`MB-Ambient-BLE`) accepts live `R,G,B,W` changes without interrupting Apple CarPlay or Bluetooth audio; the Wi-Fi tuner (`192.168.4.1`) only starts on demand through a specific scroll wheel sequence from the existing 3-colour ambient lighting setting screen.
* **Read-only CAN (optional advanced setup):** When wired, the master listens at 125 kbps in `TWAI_MODE_LISTEN_ONLY`, so it cannot transmit frames that interfere with the vehicle's CAN bus.

## Repository Structure
* `README.md` — Project overview, prerequisites, architecture summary, and builder notes.
* `INSTALL.md` — Step-by-step build, trim fitment, and post-install checks.
* `LIGHTMODES.md` — Colour tables, zones, and animation settings.
* `ADVANCED_SETUP.md` — Optional `CAN B` tap and ID-sniffing workflow to update lighting based on specific events (e.g. temporarily pulses green when selecting Eco, blue for Comfort, orange for Sport and red for Sport+ driving modes).
* `firmware/` — `master.ino`, `slaves.ino`, and `can_sniffer.ino`.
* `hardware/` — Perf-board layout diagrams and STL/STEP files for enclosures and light-guide couplers *(WIP)*.

## Builder Notes & Known WIP Items
* Reconcile `NUM_LEDS 82` (`0–1` waterfall, `2–81` under-dash) in `master.ino` with the wiring notes.
* Update `SyncPacket`, BLE characteristic payload, and colour tables to support independent `R,G,B,W` white-mixing channels.
* Confirm the `"poc3"` NVS namespace and final folder paths before cutting a tagged release.
* Treat starter CAN IDs (`0x236`, `0x240`, `0x1E5`) as provisional until verified on the target vehicle.
