# Advanced Setup: Read-Only CAN B

The CAN tap is optional. Without it, the system still works fully: dial, OEM follow, custom presets, mode switch and the doors. What it adds is open door courtesy lighting (lights the associated footwell and door ambient lighting when the associated door is opened) and illuminating the ambient lighting as the user makes DYNAMIC SELECT changes (lighting pulses purple for Individual, green for Eco, blue for Comfort, etc.).

The tap is **read-only**. The master listens and never transmits.

Status: **not yet verified on a car.** The CAN IDs, door bits and drive-mode values are provisional and may differ between vehicles.

---

## 1. What the CAN Tap Provides

| Feature | Source | Status |
| :--- | :--- | :--- |
| Door ajar | CAN ID `0x236`, door-status bits | Provisional. Needs confirming on the car. |
| Drive-mode change | CAN ID `0x240`, drive-mode value | Provisional. Colour map needs confirming. |

Both are optional. The rest of the system does not depend on them.

---

## 2. Hardware

| Connection | Pin on the master |
| :--- | :--- |
| SN65HVD230 3.3 V supply | 3.3 V |
| SN65HVD230 ground | GND |
| CTX (transmit from the transceiver) | GPIO 5. The listen-only mode silences this pin. |
| CRX (receive into the ESP32) | GPIO 6 |
| CANH | W205 CAN B high |
| CANL | W205 CAN B low |

Notes:

- Leave the 120 Ω termination jumper on the SN65HVD230 **open**. The car's CAN B is already terminated at both ends of the loom. A third terminator degrades the signal.
- CAN B runs at 125 kbps on the W205.
- The firmware configures the ESP32's TWAI peripheral in **listen-only** mode. In this mode the controller does not acknowledge frames or transmit, so it cannot disturb the bus.

---

## 3. Confirming the Door Bits

Door ajar is decoded from one byte of frame `0x236`. The byte and bit positions are provisional, and in `pollCan()` the code assumes:

| Bit | Door |
| ---: | :--- |
| `0x01` | Front-left |
| `0x02` | Front-right |
| `0x04` | Rear-left |
| `0x08` | Rear-right |

These bits are read from `msg.data[1]`.

To confirm them:

1. Enter custom mode, so the tuner is open (see [INSTALL.md](INSTALL.md), section 9.2).
2. Open one door, and leave the others closed.
3. Read `http://192.168.4.1/api/can-log`.
4. Note which byte and bit change for that door.
5. Repeat for each door.

If the wrong byte or bit changes, adjust `pollCan()` in `master.ino`, reflash the master, and check again. The door nodes do not need reflashing for this.

`/api/can-log` is kept in the firmware until these bits are confirmed. It can be removed afterwards.

---

## 4. Confirming the DYNAMIC SELECT values

1. Enter custom mode.
2. Change drive mode in the car.
3. Read `/api/can-log` and note the frame and the value.
4. Repeat for each drive mode.

Update the colour map in `pollCan()` to match. The map is currently:

| Value | Colour (R, G, B, W) |
| :--- | :--- |
| `0x01` | 0, 255, 70, 0 |
| `0x02` | 0, 145, 255, 35 |
| `0x03` | 255, 90, 0, 0 |
| `0x04` | 255, 0, 0, 0 |
| `0x05` | 165, 0, 255, 0 |

These colours are placeholders. Replace them with the design you want for each mode.

---

## 5. Limits and Behaviour

- A drive-mode change during a mode switch is ignored.
- Door ajar only acts in custom mode.
- A drive-mode change only acts in custom mode.
- The first drive-mode value seen after power-up is recorded but does not trigger an event.

---

## 6. Planned: a sniffer tool

Confirming the bits and values is currently done with the master's built-in log. A dedicated sniffer sketch would make the job faster on other vehicles. It has not been written yet.
