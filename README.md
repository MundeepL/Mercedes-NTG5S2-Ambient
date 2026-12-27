# W205 OEM+ Multi-Zone Ambient Lighting Controller

> **Status: Work in Progress** — Colours, UI/interface, enclosure design, and CAN-bus features are still evolving.

A DIY **ESP32-C3 + SK6812 (NeoPixel)** upgrade for pre-facelift **Mercedes-Benz C-Class (W205, 2014–2018)** cars with the factory 3-colour ambient lighting (*Solar Amber, Polar Ice Blue, Neutral White*). It plugs into the existing 3-pin ambient harnesses for a layered, OEM+ look without door-boot rewiring, and keeps CAN-bus reactions in an optional advanced track[cite: 2, 3, 4].

Also aimed at similar NTG 5.0–5.2 Mercedes models using 3-wire analog PWM ambient wiring (verify plugs before buying):
- GLC-Class (X253 / C253, ~2015–2019 pre-facelift)
- S-Class (W222 / C217 / A217, ~2013–2017 pre-facelift)
- V-Class / Vito (W447, ~2014–2019)
- CLS-Class (C218 / X218, ~2014–2018) & E-Class (W212 / C207, ~2013–2016)[cite: 3]

## Guides
- [Prerequisites & Parts](PREREQUISITES.md) — Skill level, tools, and core vs. optional CAN parts[cite: 1, 2, 3, 4].
- [Installation & Post-Install Checks](INSTALL_AND_TEST.md) — Wiring, mounting, and quick checks after the trim is back on[cite: 2, 3, 4, 5].
- [How It Works](HOW_IT_WORKS.md) — Power, PWM sensing, ESP-NOW sync, BLE/Wi-Fi, and fail-safes[cite: 2, 3, 4, 5].
- [Colours, Zones & Modes](COLORS_AND_MODES.md) — Colour tables, factory Color Worlds, and tuning controls[cite: 2, 3, 5, 6].
- [Advanced CAN-Bus Add-On](ADVANCED_CAN.md) — Optional read-only `CAN B` wiring, ID capture, and reactive modes[cite: 1, 2, 3, 4, 5].
- [Builder Notes & WIP Checklist](BUILDER_NOTES.md) — Author-only development tasks and known code/doc mismatches[cite: 1, 2, 3, 4, 5].

## Repository Layout
```text
w205-oem-plus-ambient/
├── README.md
├── PREREQUISITES.md
├── INSTALL_AND_TEST.md
├── HOW_IT_WORKS.md
├── COLORS_AND_MODES.md
├── ADVANCED_CAN.md
├── BUILDER_NOTES.md
└── firmware/
    ├── master/master.ino
    ├── slave/slave.ino
    └── can_sniffer/can_sniffer.ino
