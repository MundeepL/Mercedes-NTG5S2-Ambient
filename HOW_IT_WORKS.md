# How It Works

- **Factory-first boot:** Each node reads the `Blue` and `Amber` PWM lines (`GPIO 2` and `GPIO 3`) to estimate factory colour and brightness, giving an OEM fallback on startup[cite: 2, 3, 5].
- **ESP-NOW sync:** The Centre Console Master broadcasts a packed `SyncPacket` state to the four Door Slaves and persists settings in NVS flash (`Preferences`)[cite: 2, 3, 5].
- **Updates without audio drops:** BLE GATT (`W205-Ambient-BLE`) accepts live `R,G,B` writes alongside CarPlay/Bluetooth audio; Wi-Fi AP mode only starts on demand[cite: 2, 3].
- **Read-only CAN (optional):** When wired, the Master listens at 125 kbps in `TWAI_MODE_LISTEN_ONLY` so it cannot transmit frames[cite: 1, 2, 3, 4].
