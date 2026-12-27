# Mercedes Multi-Zone Ambient Lighting Controller
OEM+ addressable RGB ambient lighting system designed and tested using the following platforms: **Mercedes W205 (pre-facelift), iOS**

> **Status: Work in progress** — Colours, interface, enclosure design, and CAN-bus features are still being refined[cite: 2, 3, 6].

A DIY **ESP32-C3 + WS2812 (NeoPixel)** upgrade for pre-facelift **Mercedes-Benz C-Class (W205, 2014–2018)** cars equipped with the factory 3-colour ambient lighting (*Solar Amber, Polar Ice Blue, Neutral White*)[cite: 2, 3, 4, 5]. It utilises the existing 3-pin ambient lighting wiring and light guides for an OEM+ look without any rewiring, with additional CAN-bus reactions as an optional advanced setup[cite: 2, 3, 4].

Also aimed at similar NTG 5.0–5.2 Mercedes models using the 3-wire analog PWM ambient layout (verify plugs before ordering):
* GLC-Class (X253 / C253, ~2015–2019 pre-facelift)
* S-Class (W222 / C217 / A217, ~2013–2017 pre-facelift)
* V-Class / Vito (W447, ~2014–2019)
* CLS-Class (C218 / X218, ~2014–2018) & E-Class (W212 / C207, ~2013–2016)[cite: 3]

## Guides
* [Installation & Post-Install Checks](INSTALL.md) — Wiring, mounting, and the checks to run once fitted[cite: 2, 3, 4, 5].
* [Colours, Zones & Modes](LIGHTMODES.md) — Colour tables, factory Color Worlds, and tuning controls[cite: 2, 3, 5, 6].
* [Advanced CAN-Bus Integration](ADVANCED_SETUP.md) — Optional read-only `CAN B` wiring, ID capture, and reactive modes[cite: 1, 2, 3, 4, 5].

## Prerequisites & Parts
You do not need automotive software experience for the core build. Just basic soldering, multimeter checks, USB flashing, and care removing trim clips[cite: 1, 2, 3, 4, 5]:
* **Tools:** Soldering iron, multimeter, wire strippers, heatshrink, fleece loom tape, plastic trim tools, Arduino IDE, and a USB data cable[cite: 2, 3, 4, 5].
* update this line -> * **Core hardware:** 5× ESP32-C3 boards (1 master + 4 door slaves), 5× buck converters set to `5.00 V`, `WS2812B`/NeoPixel LEDs (`GRB`, 800 kHz), plus per-node `1N5819` diodes, `10 kΩ`/`3.3 kΩ` dividers on `GPIO 2`/`3`, a `330 Ω` data resistor on `GPIO 4`, and a `470 µF` capacitor on the `5 V` rail[cite: 2, 3, 4, 5].
* **Optional CAN hardware (master only):** 1× `SN65HVD230` 3.3 V CAN transceiver with the `120 Ω` termination jumper left open mid-bus[cite: 1, 2, 3, 4].

## How It Works
* **OEM fallback first:** Each node reads data from the existing ambient lighting `Blue` and `Amber` PWM lines (`GPIO 2` and `GPIO 3`) so factory colours and dimming work[cite: 2, 3, 4, 5].
* **Wireless sync:** The centre console master module broadcasts a packed `SyncPacket` over **ESP-NOW** to the four door slaves and saves state in NVS flash (`Preferences`)[cite: 2, 3, 5].
* **Audio-friendly operation:** BLE (`W205-Ambient-BLE`) accepts live `R,G,B` changes without interrupting Apple CarPlay or Bluetooth audio; the Wi-Fi tuner (`192.168.4.1`) only starts on demand through a specific scroll wheel sequence from the existing 3-colour ambient lighting setting screen[cite: 2, 3].
* **Read-only CAN (optional advanced setup):** When wired, the master listens at 125 kbps in `TWAI_MODE_LISTEN_ONLY`, so it cannot transmit frames that interfere with the vehicle's CAN bus[cite: 1, 2, 3, 4].

## Repository Structure
* `README.md` — Project overview, prerequisites, architecture summary, and builder notes[cite: 2, 3, 4, 5, 6]
* `INSTALL.md` — Step-by-step build, trim fitment, and post-install checks[cite: 2, 3, 4, 5]
* `LIGHTMODES.md` — Colour tables, zones, and animation settings[cite: 2, 3, 5, 6]
* `ADVANCED_SETUP.md` — Optional `CAN B` tap and ID-sniffing workflow to update lighting based on specific events (e.g. temporarily pulses green when selecting Eco, blue for Comfort, orange for Sport and red for Sport+ driving modes)[cite: 1, 2, 3, 4, 5]
* `firmware/` — `master.ino`, `slaves.ino`, and `can_sniffer.ino`[cite: 1, 2, 5]

## Builder Notes & Known WIP Items
* Reconcile `NUM_LEDS 82` (`0–1` waterfall, `2–81` under-dash) in `controller.ino` with the wiring notes[cite: 2, 4].
* Confirm the `"poc3"` NVS namespace and final folder paths before cutting a tagged release[cite: 2, 3, 5].
* Treat starter CAN IDs (`0x236`, `0x240`, `0x1E5`) as provisional until verified on the target vehicle[cite: 1, 2].
