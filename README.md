# W205 OEM+ Multi-Zone Ambient Lighting Controller

**CURRENTLY A WORK IN PROGRESS -> COLOURS, INTERFACE, PACKAGE DESIGN, TESTING PHASE 1, CAN READING, TESTING PHASE 2 INSTRUCTIONS**

A plug-and-play, 5-node **ESP32-C3 + SK6812** addressable LED retrofit for pre-facelift **Mercedes-Benz C-Class (W205, 2014–2018)** models equipped with the factory 3-colour ambient lighting package (*Solar Amber, Polar Ice Blue, Neutral White*).

Also compatible with other NTG 5.0–5.2 Mercedes-Benz models using the 3-wire analog PWM ambient architecture:
- **GLC-Class (X253 / C253, 2015–2019 pre-facelift)**
- **S-Class (W222 / C217 / A217, 2013–2017 pre-facelift)**
- **V-Class / Vito (W447, 2014–2019)**
- **CLS-Class (C218 / X218, 2014–2018) & E-Class (W212 / C207, 2013–2016)**

---

## Key Features
- **Zero Door-Boot Rewiring:** Each door node taps directly into the existing 3-pin factory ambient harness (`Blue +12V PWM`, `Amber +12V PWM`, `GND`) and syncs wirelessly via **ESP-NOW** (<250ms cold boot).
- **100% OEM Stealth Fallback:** Boots into exact factory COMAND colours (*Solar*, *Polar*, *Neutral*) with native 1–5 brightness dimming until unlocked via a COMAND button long-press or colour-flip handshake.
- **Executive Multi-Zone Brightness Ratios:** Independent brightness caps per zone (`Under-Dash` ~10%, `Door Handle Bowls` ~25%, `Door Contours` ~50%, `Centre Waterfall` ~55%) to replicate the layered W222 S-Class look without tacky hotspots.
- **Tasteful Dynamic Modes & Spatial Phase Offset:** Supports Static Glow, OEM Welcome Cascade, Front-to-Back Imperceptible Brightness Wave, and Two-Tone Crimson/Ruby Drift with configurable spatial phase lag (`Under-Dash -> Waterfall -> Front Doors -> Rear Doors`).
- **Interior CAN (`CAN B`, 125 kbps) Reactive Events:** Listen-only (`TWAI_MODE_LISTEN_ONLY`) integration via an `SN65HVD230` transceiver for per-door courtesy white highlights when a door opens, Reverse-gear auto-dimming, and stealth COMAND button triggers.
- **Simultaneous CarPlay / BT Audio + BLE Updates:** Permanent BLE GATT service (`W205-Ambient-BLE`) accepts live RGB pushes (`R,G,B`) from iOS Shortcuts/companion apps without interrupting Wireless/Wired CarPlay or Bluetooth audio, alongside an on-demand Wi-Fi POC Web Tuner (`192.168.4.1`).

---

## Repository Structure
```text
w205-oem-plus-ambient/
├── README.md
└── firmware/
    ├── can_sniffer/
    │   └── can_sniffer.ino    # Step 1: Listen-only CAN-B differential event logger
    ├── master/
    │   └── master.ino         # Step 2: Centre Console Master (CAN + BLE + Wi-Fi POC Tuner + ESP-NOW)
    └── slave/
        └── slave.ino          # Step 3: Door Slave firmware (Set DOOR_INDEX 0..3)
