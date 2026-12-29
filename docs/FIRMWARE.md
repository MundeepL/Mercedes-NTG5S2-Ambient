# Firmware Reference

This document describes how the firmware works, the 30-byte `SyncPacket`, timings, calibration constants, and the tuner HTTP API.

Installation and commissioning steps are in [INSTALL.md](INSTALL.md). User controls and presets are in [LIGHTMODES.md](LIGHTMODES.md). Read-only CAN B details are in [ADVANCED_SETUP.md](ADVANCED_SETUP.md).

---

## 1. Files

| File | Role |
| :--- | :--- |
| `firmware/master/master.ino` | Master: console/footwell LEDs, COMAND dial, CAN B reader, presets, Wi-Fi tuner, ESP-NOW sender. |
| `firmware/slaves/slaves.ino` | Door node (one sketch for all four doors via `#define DOOR_*`). |
| `firmware/library/MBAmbient/src/mbambient_common.h` | Shared header installed once as the `MBAmbient` Arduino library. |
| `firmware/master/data/index.html` | Optional web UI served from LittleFS or uploaded via `/update`. |

Keep `mbambient_common.h` in one shared library copy so `static_assert(sizeof(SyncPacket) == MB_PACKET_BYTES)` stays enforced.

---

## 2. Roles

**Master:** owns mode, preset, animations, sliders, dial decoding, CAN B listening, and ESP-NOW broadcasts.  
**Door nodes:** follow the master when packets arrive within `OEM_FALLBACK_MS` (2000 ms), evaluate their own door bit and OEM PWM, and fall back to OEM autonomously.

---

## 3. Packet (`SyncPacket`, 30 bytes, magic `0xA6`)

Offsets 0–29 match `mbambient_common.h` (little-endian `eventElapsedMs` at 24–25 and `syncMs` at 26–29). Door nodes reject packets with wrong length or magic.

---

## 4. Modes and Brightness

- **OEM (`mode = 0`):** follows stock colour and dimmer level; sliders do not apply.
- **Custom (`mode = 1`):** applies preset/animation, `masterBright`, zone slider, and `oemLevelBrightness()`.
- **Level 0:** no PWM/off; master clears LEDs and door nodes lose power.

---

## 5. Animations (Custom Mode Only)

Static (`0`), Wave (`2`), and Drift (`3`, fixed 4 s period with rear quarter-cycle lag) share the master's extrapolated `syncMs` clock.

---

## 6. Events and Door Ajar

- `EV_MODE_SWITCH` (3.2 s `sin²` champagne breath).
- `EV_DRIVE` (300 ms smoothstep up, 5 s hold, 300 ms smoothstep down; ignored during mode switch; first-seen CAN byte suppressed).
- Door ajar (`AJAR_RAMP_MS`, `AJAR_COLOUR_DIM_PCT`) blends per corner independently of events.

---

## 7. Dial

Debounced (`DIAL_DEBOUNCE_MS`), 6 steps in one direction within 5 s (max gap 1.5 s) toggles mode; single steps cycle presets in custom mode. Mode saves immediately; preset saves after `PRESET_SAVE_HOLD_MS` (1.5 s). Sliders stay in RAM only.

---

## 8. Timings

Heartbeat 250 ms, event sync 40 ms, bursts 2–3 copies, door fallback 2000 ms, event freshness 200 ms, watchdog 5000 ms.

---

## 9. Link Budget and Packet Loss

TX power 78 qdBm (19.5 dBm), PHY rate 6 Mbps, master modem sleep off, door modem sleep configurable (`DOOR_MODEM_SLEEP`).

---

## 10. Failure Behaviour

Level 0 clears/powers off nodes; 2000 ms loss triggers OEM fallback; master freeze holds last LED frame; tuner idles out after 5 min.

---

## 11. Loop Order

Master: watchdog → CAN → tuner → pending NVS save → events → OEM PWM → dial → bursts/heartbeat → footwell blend → level-0 guard → render.  
Door: watchdog → packet copy → OEM PWM → link/event/clock → door blend → base/event/ajar/trims → render.

---

## 12. Naming Conventions

`UPPER_SNAKE_CASE` constants, `lowerCamelCase` variables, `UpperCamelCase` types, en-GB spelling.

---

## 13. Calibration Reference

Key constants in `mbambient_common.h` and sketches:
- `PWM_WINDOW_US`, `OEM_OFF_DUTY`, `OEM_CHANNEL_ON_DUTY`, `PWM_FLOOR_MV`, `PWM_FLAT_MV`, `GROUND_SENSE_SCALE`
- `kOemLevelDutyPct`, `kOemLevelBrightPct`, `OEM_AMBER_*`, `OEM_ICE_*`, `OEM_NEUTRAL_*`
- `MB_CONFIG_VERSION` (bump only when changing defaults that invalidate saved NVS mode/preset)
- `HANDLE_LEVEL_PCT`, `POCKET_LEVEL_PCT`, CAN IDs/maps in `master.ino`

---

## 14. Web API (master only)

`GET /api/state`, `POST /api/state`, `GET /api/presets`, `GET /api/oem`, `GET /api/can-log`, `POST /api/wifi-close`, `POST /update`, `GET /`.

---

## 15. Known Limitations and Open Items

Unverified car CAN/OEM values, no door-to-master packet counter, `driveMode` ignored during `modeSwitchActive`, global wave parameters.
