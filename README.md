# Mercedes Multi-Zone Ambient Lighting Controller

An OEM+ addressable RGBW ambient lighting system for pre-facelift Mercedes-Benz C-Class (W205, 2014–2018) cars with the factory three-colour ambient lighting. It uses an ESP32-C3 master, four door nodes and SK6812-NW RGBW LEDs. It reuses the car's existing three-pin ambient wiring and the existing light guides.

**Status: work in progress.** The firmware is complete for the main features but has not yet been tested in a car. The power stage is being refined, and calibration and CAN verification are outstanding. See section 7 and section 8.

---

## 1. What it Does

- **OEM follow.** Reproduces the car's stock lighting: neutral white, amber and ice. Brightness follows the car's dimmer, in six equal steps. The stock colour cycle still works on the dial.
- **Custom mode.** Six steps clockwise within 5 seconds switch to custom. Six steps anticlockwise within 5 seconds switch back to OEM. In custom, the dial cycles through 42 built-in presets in either direction.
- **Animations.** Presets can be static, wave or drift.
- **Mode switch.** A wave of light plays as an indicator for the change OEM<->custom.
- **Open door courtesy lighting.** Optional and not yet verified. In custom mode, the LEDs of an open door brighten to improve visibility for entering/exiting the vehicle. Upon door closure this fades back to the prior state. Other doors are unaffected.
- **DYNAMIC SELECT change.** Optional and not yet verified. In custom mode, when the drive mode changes, the lights ramp up, hold and ramp back down.
- **Fallback.** A door node that receives no packet from the master for 2000 ms reverts to OEM follow, so the car behaves as it does from the factory.
- **Standalone.** Once installed, the system works without a mobile device/web browser. A mobile device is only needed for the optional web UI.

---

## 2. How It Works

The **master** sits in the front passenger footwell. It reads the car's lighting controls, drives four footwell LEDs and four console frame LEDs, and sends the full lighting state to the four **door nodes**. The heartbeat is every 250 ms, with faster packets during events.

Each **door node** drives its own strip, handle and (on front doors) pocket LEDs. It takes no input from the car or the user. It follows the master's state, and falls back to OEM on its own if the master goes quiet.

At car level 0 (no PWM signal) the master's LEDs switch off, and the door nodes are unpowered.

The master also reads CAN B in listen-only mode for door-open and DYNAMIC SELECT information. This is optional and provisional until verified on a car.

---

## 3. Power Architecture

**Master.** Runs from the switched 12 V (ignition) supply through a 3 A fuse, and a 5.00 V MP1584EN buck. It has a 220 µF capacitor before the buck and a 470 µF capacitor after it. It stays on whenever the ignition is on, whatever the lights are doing. It reads three wires from the original plug: the blue and yellow PWM lines through 15 kΩ / 3.3 kΩ dividers, and the brown car ground through a 10 kΩ / 10 kΩ divider. The brown reading is subtracted from the PWM readings, so a raised car ground can't be read as a signal.

**Door nodes.** Run from the car's blue and yellow PWM lines, OR-ed through two 1N5819 diodes into a junction. A 100 µF low-ESR capacitor at the junction smooths each PWM edge. An NTC thermistor (10 Ω cold) limits the inrush into a 1000 µF reservoir, and that feeds a 5.00 V MP1584EN buck. Their ground is the brown wire from the door control module. At car level 0 there is no PWM, so the door nodes are dead. The LEDs and the ESP32 share one ground rail, which is the buck output ground.

Full schematics and the values still to confirm are in [INSTALL.md](docs/INSTALL.md), sections 3.2 to 3.4.

---

## 4. LED Chains

**Master Chain (8 LEDs, one data line from GPIO 4):**

| Index | LED | Position |
| ---: | :--- | :--- |
| 0 | Front-left footwell | Front left, inches from the master |
| 1 | Console frame, top-left | Centre console |
| 2 | Console frame, top-right | Centre console |
| 3 | Console frame, bottom-left | Centre console |
| 4 | Console frame, bottom-right | Centre console |
| 5 | Front-right footwell | Across the lower dash |
| 6 | Rear-right footwell | Down the centre console tunnel |
| 7 | Rear-left footwell | Across the rear console cavity |

The master's data line needs a 330 Ω series resistor, and a level shifter is recommended (see [INSTALL.md](docs/INSTALL.md)). Long runs between footwells need a power feed of its own, as covered in [INSTALL.md](docs/INSTALL.md).

**Door Chains:**

- Front doors: strip, handle, pocket.
- Rear doors: strip, handle.

---

## 5. Parts Changes From Previous Design

- **Remove** the input diodes and bulk capacitor from the master's PWM path. The master is powered from the switched 12 V tap instead.
- **Add** the 3 A fuse holder and fuse for the master, and the 220 µF input capacitor.
- **Replace** the 100 µF buck input capacitors on the doors with the design in section 3: 100 µF at the junction, an NTC inrush limiter, and a 1000 µF reservoir, on each of the four door nodes.
- **Use the MP1584EN** (3 A) on all five nodes. The Mini-360 is not used.
- **Add** a 10 kΩ / 10 kΩ ground-sense divider on the master only, for the brown wire.
- **Add** 100 nF ceramic capacitors at each buck output, and across each rear footwell LED's supply.
- **Power wiring:** 20 AWG (or 22 AWG) for the star +5 V and GND feed to the rear footwells, alongside 30 AWG silicone for signals.
- **Output decoupling:** a 470 µF 16 V electrolytic on each buck output.

The full bill of materials is in [INSTALL.md](docs/INSTALL.md), section 2.

---

## 6. Timings

| Setting | Value |
| :--- | ---: |
| Heartbeat (full state to every door) | 250 ms |
| Event packets (mode switch and drive mode only) | 40 ms |
| Door fallback to OEM | 2000 ms |
| Dial: six steps, gaps no longer than | 1.5 s, within 5 s overall |
| Door boot: LEDs off before the radio starts | 250 ms |

---

## 7. Open Items

- Confirm the DCM's overcurrent threshold against the NTC inrush (about 1.2 A at first charge), and the NTC's energy rating ([INSTALL.md](docs/INSTALL.md), section 3.4).
- Test 3.3 V data on every chain first. Fit a level shifter only on a chain that fails.
- Measure packet loss on the front-left footwell to rear-right door path ([INSTALL.md](docs/INSTALL.md), section 8).
- Check the PWM readings at 14.4 V. The divider's top reading is about 2.6 V, which is near the top of the ADC range.
- Calibrate the car levels (duty and brightness for levels 0–6), the OEM colours, the wave defaults and the handle and pocket trims on the car. Procedure: [INSTALL.md](docs/INSTALL.md), section 10.
- Confirm the CAN door bits and drive-mode values on the car (see [ADVANCED_SETUP.md](docs/ADVANCED_SETUP.md)).
- Check door-node packet loss with modem sleep on. Set `DOOR_MODEM_SLEEP` to 0 if it's a problem.
- Read the car's PWM frequency at `/api/oem` (`blueHz`, `amberHz`). Set `PWM_WINDOW_US` in the shared header so each window holds at least 4 cycles, then size the 1000 µF reservoir against the frequency.
- Add a return path from the door nodes to the master if packet loss needs measuring. The door nodes do not report back at present.
- `index.html` has been aligned with the current firmware and should still be smoke-tested on hardware after flashing.

---

## 8. Information & Caveats

- **Rotate `AP_PASSWORD` before flashing:** Change `AP_PASSWORD` in `firmware/master/master.ino` (at least 8 characters consisting of UPPER_CASE, lower_case and numbers).
- **Unverified hardware values:** W205 CAN IDs (`0x236`, `0x240`), door bits, drive-mode colours, OEM duty/colour tables, and rear-door RF loss are provisional until verified on car.
- **Browser simulator:** Place the standalone simulator at `tools/sim.html` so newcomers can test dial rules, timings, NVS persistence, CAN gating, and fallback behaviour without hardware.

---

## 9. Repository Layout

```text
mb-ambient/
├── README.md                          this file
├── docs/
│   ├── INSTALL.md                     parts, wiring, flashing, bench checks, fitting, calibration
│   ├── FIRMWARE.md                    packet, modes, timings, calibration reference, web API
│   ├── LIGHTMODES.md                  user reference: dial, presets, sliders
│   └── ADVANCED_SETUP.md              optional read-only CAN B tap
├── firmware/
│   ├── master/
│   │   ├── data/
│   │   │   └── index.html             optional web UI for LittleFS / upload
│   │   └── master.ino                 centre console master
│   ├── slaves/
│   │   └── slaves.ino                 door node, one sketch for all four doors
│   └── library/
│       └── MBAmbient/                 Arduino library, installed once
│           ├── library.properties
│           └── src/
│               └── mbambient_common.h shared protocol, calibration and colour helpers
└── tools/
    └── sim.html                       optional standalone browser simulator
```
