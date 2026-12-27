# Installation & Post-Install Checks

## 1. Prep & Wire the 5 Nodes
- Set each buck converter to **`5.00V`** with a multimeter and lock the screw before connecting boards or LEDs[cite: 2, 4, 5].
- Wire the 3-pin ambient tap (`Blue +12V PWM`, `Amber +12V PWM`, `GND`) through the diodes, dividers, and `5V` rail as shown in the circuit notes[cite: 2, 4, 5].
- Chain LEDs in order: Door Slaves (`0` contour → `1` handle bowl); Master (`0–1` waterfall → remaining under-dash pixels)[cite: 2, 4, 5].
- Insulate each node in heatshrink and Tesa fleece tape, and seat LEDs flat against the factory acrylic pipes[cite: 2, 4, 5].

## 2. Post-Install Checks (What Users Actually Test)
1. **Factory fallback:** Turn on COMAND lighting and confirm Solar/Polar/Neutral colours and dimming respond normally[cite: 2, 3, 5].
2. **Multi-zone sync:** Switch to custom mode and verify the dash, waterfall, and all four doors update together[cite: 2, 3, 5].
3. **Phone/Web tuning:** Send an `R,G,B` BLE update (confirming audio keeps playing), or open the Wi-Fi tuner (`192.168.4.1`) after the 5-flip trigger and click **Save & Close Wi-Fi**[cite: 2, 3].
4. **Optional CAN checks (only if installed):** Confirm door-ajar highlights, Reverse dimming, and COMAND button switching[cite: 2, 3, 5].
