# Advanced CAN-Bus Integration (Optional)

This guide covers wiring the optional **read-only `CAN B` transceiver** (`SN65HVD230`) to the centre console master node (`master.ino`). When fitted, the controller reacts to vehicle events—illuminating individual open doors in courtesy white and pulsing the cabin when switching **Dynamic Select** drive modes—without ever transmitting onto the vehicle bus.

> **Safety & Zero-Interference Guarantee:** `master.ino` configures the ESP32-C3's TWAI peripheral in **`TWAI_MODE_LISTEN_ONLY`**. In this mode, the hardware transmit driver and CAN ACK bits are physically disabled—it is electrically impossible for the controller to inject frames, disrupt bus timing, or log fault codes in Mercedes XENTRY diagnostics.

---

## 1. Transceiver Prep & Wiring (`SN65HVD230` → Master ESP32-C3)

1. **Check the `120 Ω` Termination Jumper/Resistor:** Ensure the `120 Ω` termination jumper on the `SN65HVD230` breakout board is **removed / left open** (or desolder the SMD `120 Ω` resistor labeled `R120` if there is no jumper). Mercedes `CAN B` is already terminated at both ends of the vehicle loom; adding a third terminator mid-bus degrades signal edges.
2. **Wire the Transceiver to the Centre Console Master:**

```text
SN65HVD230 Breakout        ESP32-C3 SuperMini (Master)
───────────────────        ───────────────────────────
3V3  ────────────────────> 3.3V
GND  ────────────────────> GND
CTX  ────────────────────> GPIO 5  (Silenced by TWAI_MODE_LISTEN_ONLY)
CRX  ────────────────────> GPIO 6  (Receives CAN B frames @ 125 kbps)

CANH ────────────────────> W205 CAN B High (Brown / Red stripe)
CANL ────────────────────> W205 CAN B Low  (Solid Brown)
