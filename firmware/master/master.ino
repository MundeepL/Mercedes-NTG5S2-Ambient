/*
 * master.ino: centre console master (ESP32-C3 SuperMini)
 *
 * Power:   switched 12 V (ignition) through a fuse tap and a 5.00 V buck. Independent of the car's lights.
 * Drives:  4 footwell LEDs and 4 console frame LEDs on one data chain (GPIO 4).
 * Reads:   car's stock blue and amber PWM (GPIO 2 and 3), COMAND dial (via those PWM codes),
 *          CAN B (read-only, GPIO 5 and 6).
 * Sends:   full state to the four door nodes over ESP-NOW. Heartbeat every 250 ms, every 40 ms
 *          during an event, and short bursts after any change.
 * Hosts:   42 built-in presets, and an optional Wi-Fi tuner (open in custom mode only).
 *
 * Shared definitions live in the MBAmbient library (mbambient_common.h). See FIRMWARE.md and INSTALL.md.
 */

#include <mbambient_common.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <Update.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <Adafruit_NeoPixel.h>
#include "driver/twai.h"

// ============================================================================
// 1. CONFIGURATION
// ============================================================================

// ----- Pins -----
#define PIN_LED_DATA             4
#define PIN_OEM_BLUE             2       // ADC1, through the divider
#define PIN_OEM_AMBER            3       // ADC1, through the divider
#define PIN_GROUND_SENSE         0       // ADC1: car ground (brown wire) through a 10 kΩ / 10 kΩ divider
#define CAN_TX_PIN               GPIO_NUM_5
#define CAN_RX_PIN               GPIO_NUM_6

// ----- Master LED chain -----
// Index is the position along the data line from PIN_LED_DATA.
// Order: FL footwell, console TL, TR, BL, BR, FR footwell, RR footwell, RL footwell.
#define MASTER_LEDS              8

// ----- Network -----
#define WIFI_CHANNEL             1
#define AP_SSID                  "MB Ambient"
#define AP_PASSWORD              "XxE9QCPe"    // WPA2. Change before fitting if the repository is shared.
#define MDNS_HOSTNAME            "mb-ambient"

// ESP-NOW link budget. The longest run is front-left footwell to rear-right door.
#define ESPNOW_TX_POWER_QDBM     78        // quarter-dBm units: 78 = 19.5 dBm, the maximum
#define ESPNOW_PHY_RATE          WIFI_PHY_RATE_6M   // lower rate = more sensitive receive
#define WIFI_IDLE_TIMEOUT_MS     (5UL * 60UL * 1000UL)

// ----- Sync timing -----
#define SYNC_HEARTBEAT_MS        250UL     // full state to every door
#define EVENT_SYNC_MS            40UL      // packet rate while an event runs
#define BURST_SPACING_MS         95UL      // default gap between the copies in a burst

// ----- COMAND dial -----
#define DIAL_STEPS_TO_SWITCH     6         // steps in one direction to change mode
#define DIAL_WINDOW_MS           5000UL    // those steps must fall within this window
#define DIAL_DEBOUNCE_MS         150UL     // a new code must hold this long to count
#define DIAL_MAX_GAP_MS          1500UL    // a sequence breaks if this long passes between counted steps

// ----- OEM PWM sampling -----
#define PWM_POLL_OEM_MS          80UL
#define PWM_POLL_CUSTOM_MS       260UL

// ----- Start-up and storage -----
#define SOFT_START_MS            350.0f    // brightness ramp after power-up
#define NVS_NAMESPACE            "mb-ambient"
#define NVS_KEY_VERSION          "cfgVer"  // MB_CONFIG_VERSION when the values below were saved
#define NVS_KEY_MODE             "mode"
#define PRESET_SAVE_HOLD_MS      1500UL    // a preset must stay selected this long before it is saved
#define NVS_KEY_PRESET           "pIdx"
#define NVS_KEY_OTA_GRACE        "otaGrace"

// ----- CAN B (read-only) -----
#define CAN_ENABLED              true
#define CAN_ID_DOORS             0x236     // provisional, see ADVANCED_SETUP.md
#define CAN_ID_DRIVE_MODE        0x240     // provisional
#define CAN_LOG_ENTRIES          16        // kept for bench verification of CAN bits

// ----- Champagne (mode-switch breath) colour -----
#define CHAMPAGNE_R              255
#define CHAMPAGNE_G              140
#define CHAMPAGNE_B              15
#define CHAMPAGNE_W              160

// ----- Watchdog -----
#define WATCHDOG_TIMEOUT_MS      5000UL

// ============================================================================
// 2. MASTER LED MAP
// ============================================================================
struct PixelMap {
  uint8_t corner;    // CORNER_* for wave phase, drift offset and door-ajar blend
  bool    rear;      // rear corner: drift runs a quarter cycle behind
  bool    footwell;  // footwell: follows door-ajar and footwell level; frame: console level
};

const PixelMap kMasterMap[MASTER_LEDS] = {
  {CORNER_FL, false, true},   // 0  front-left footwell
  {CORNER_FL, false, false},  // 1  console frame, top-left
  {CORNER_FR, false, false},  // 2  console frame, top-right
  {CORNER_RL, true,  false},  // 3  console frame, bottom-left
  {CORNER_RR, true,  false},  // 4  console frame, bottom-right
  {CORNER_FR, false, true},   // 5  front-right footwell
  {CORNER_RR, true,  true},   // 6  rear-right footwell
  {CORNER_RL, true,  true},   // 7  rear-left footwell
};

// ============================================================================
// 3. PRESETS (the only preset source; no file is needed)
// Indices 0-31: static colours. Indices 32-41: colour worlds (wave or drift).
// ============================================================================
struct PresetItem {
  const char *name;
  uint8_t r1, g1, b1, w1;
  uint8_t r2, g2, b2, w2;
  uint8_t anim;
};

const PresetItem kPresets[] = {
  {"Pure Red",        255,   0,   0,   0,   255,   0,   0,   0, ANIM_STATIC},
  {"Crimson",         215,   0,  35,   0,   215,   0,  35,   0, ANIM_STATIC},
  {"Scarlet",         255,  28,   0,   0,   255,  28,   0,   0, ANIM_STATIC},
  {"Coral Red",       255,  58,  18,  35,   255,  58,  18,  35, ANIM_STATIC},
  {"Solar Orange",    255,  85,   0,   0,   255,  85,   0,   0, ANIM_STATIC},
  {"Classic Amber",   255, 125,   0,   0,   255, 125,   0,   0, ANIM_STATIC},
  {"Marigold",        255, 165,   0,   0,   255, 165,   0,   0, ANIM_STATIC},
  {"Golden Yellow",   255, 205,   0,   0,   255, 205,   0,   0, ANIM_STATIC},
  {"Lemon",           225, 255,   0,   0,   225, 255,   0,   0, ANIM_STATIC},
  {"Electric Lime",   135, 255,   0,   0,   135, 255,   0,   0, ANIM_STATIC},
  {"Pure Green",        0, 255,   0,   0,     0, 255,   0,   0, ANIM_STATIC},
  {"Emerald",           0, 235,  75,   0,     0, 235,  75,   0, ANIM_STATIC},
  {"Mint Green",       65, 245, 165,  55,    65, 245, 165,  55, ANIM_STATIC},
  {"Turquoise",         0, 225, 205,   0,     0, 225, 205,   0, ANIM_STATIC},
  {"Aqua",              0, 245, 245,   0,     0, 245, 245,   0, ANIM_STATIC},
  {"Ice Cyan",         70, 210, 255,  65,    70, 210, 255,  65, ANIM_STATIC},
  {"Sky Blue",          0, 165, 255,   0,     0, 165, 255,   0, ANIM_STATIC},
  {"Glacier Blue",      0, 130, 235,  35,     0, 130, 235,  35, ANIM_STATIC},
  {"Cobalt",            0,  85, 255,   0,     0,  85, 255,   0, ANIM_STATIC},
  {"Royal Blue",        0,  35, 255,   0,     0,  35, 255,   0, ANIM_STATIC},
  {"Deep Ocean",        0,  12, 195,   0,     0,  12, 195,   0, ANIM_STATIC},
  {"Indigo",           45,   0, 255,   0,    45,   0, 255,   0, ANIM_STATIC},
  {"Electric Violet", 105,   0, 255,   0,   105,   0, 255,   0, ANIM_STATIC},
  {"Royal Purple",    165,   0, 255,   0,   165,   0, 255,   0, ANIM_STATIC},
  {"Magenta",         235,   0, 235,   0,   235,   0, 235,   0, ANIM_STATIC},
  {"Hot Pink",        255,   0, 170,   0,   255,   0, 170,   0, ANIM_STATIC},
  {"Dawn Pink",       255,  75, 145,  55,   255,  75, 145,  55, ANIM_STATIC},
  {"Deep Rose",       225,   0,  90,   0,   225,   0,  90,   0, ANIM_STATIC},
  {"Candlelight",     255,  55,   0, 140,   255,  55,   0, 140, ANIM_STATIC},
  {"Warm White",      255,  80,   0, 180,   255,  80,   0, 180, ANIM_STATIC},
  {"Neutral White",     0,   0,   0, 255,     0,   0,   0, 255, ANIM_STATIC},
  {"Polar Ice White",   0,  25,  95, 235,     0,  25,  95, 235, ANIM_STATIC},
  {"Ocean Blue",        0,  95, 255,   0,     0, 185, 255,   0, ANIM_DRIFT},
  {"Fire Red",        235,  10,  15,   0,   255,  75,   0,   0, ANIM_WAVE},
  {"Purple Sky",      115,   0, 255,   0,   185,   0, 215,   0, ANIM_DRIFT},
  {"Dawn Red",        225,  15,  65,   0,   255,  85,  25,  25, ANIM_DRIFT},
  {"Jungle Green",      0,  95,  28,   0,    48, 155,  24,  12, ANIM_DRIFT},
  {"Sun Yellow",      255, 195,   0,   0,   255, 135,   0,   0, ANIM_WAVE},
  {"Glacial Drift",     0, 130, 235,  35,     0, 185, 255,  85, ANIM_DRIFT},
  {"Coral Reef",      255,  58,  18,  35,   255, 110,  45,  65, ANIM_DRIFT},
  {"Deep Sea",          0,  18, 110,   0,     0,  68, 150,   0, ANIM_DRIFT},
  {"Sunset",          255, 115,   0,   0,   205,  25, 145,   0, ANIM_DRIFT},
};
const uint8_t kPresetCount = sizeof(kPresets) / sizeof(kPresets[0]);

// ============================================================================
// 4. RUNTIME STATE
// ============================================================================
Adafruit_NeoPixel strip(MASTER_LEDS, PIN_LED_DATA, NEO_GRBW + NEO_KHZ800);
WebServer server(80);
DNSServer dnsServer;
Preferences prefs;

// The configuration that is broadcast and saved. Defaults apply on first boot only.
// Wave defaults: speed 5 (0.2 Hz), depth 40 %, phase step 64 (45 degrees per corner).
SyncPacket cfg = {
  MB_PROTOCOL_MAGIC, MODE_OEM, ANIM_STATIC,
  0, 145, 255, 35,
  0, 229, 255, 0,
  255, 100, 100, 100,
  5, 40, 64,
  0x00,
  0, 0, 0, 255,
  EV_NONE, 0, 0
};
uint8_t activePresetIdx = 0;

const uint8_t kBroadcastAddr[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// Door state from CAN (never saved, never broadcast in OEM)
uint8_t doorMask = 0x00;

// Heartbeat, burst and save timing
unsigned long lastSyncMs = 0;
bool presetSavePending = false;      // a preset change is waiting for the hold time
unsigned long presetSaveDueMs = 0;
uint8_t burstRemaining = 0;
unsigned long nextBurstMs = 0;
unsigned long burstSpacingMs = BURST_SPACING_MS;

// Car PWM readings
unsigned long lastPwmPollMs = 0;
float groundOffsetMv = 0.0f;           // car ground above master ground, mV
float pwmBlueDuty = 0.0f;
float pwmAmberDuty = 0.0f;
float pwmBlueHz = 0.0f;                // estimated PWM frequency, for calibration
float pwmAmberHz = 0.0f;
float oemBrightness = 0.0f;          // 0.0-1.0, from the car level (0 = off)
uint8_t oemLevel = 0;                // 0-6, as on the car dimmer
uint8_t oemCode = OEM_CODE_NONE;

// Events
bool modeSwitchActive = false;
unsigned long modeSwitchStartMs = 0;
bool driveActive = false;
unsigned long driveStartMs = 0;
uint8_t driveR = 0, driveG = 0, driveB = 0, driveW = 0;
uint8_t lastDriveModeByte = 0xFF;      // 0xFF = not seen yet

// Door-ajar blend per footwell corner (0 = normal, 1 = courtesy colour)
float footBlend[4] = {0.0f, 0.0f, 0.0f, 0.0f};
unsigned long lastBlendMs = 0;

// Power-up
unsigned long bootMs = 0;

// CAN
bool canReady = false;
struct CanLogEntry {
  uint32_t id;
  uint8_t  dlc;
  uint8_t  data[8];
  uint32_t ageMs;
};
CanLogEntry canLog[CAN_LOG_ENTRIES];
uint8_t canLogNext = 0;

// Wi-Fi tuner
bool tunerActive = false;
bool webActive = false;
bool otaGraceActive = false;           // open after an OTA update, even in OEM, so the result can be checked
unsigned long lastActivityMs = 0;

// Upload handling
File uploadFile;
bool uploadIsFirmware = false;
bool uploadOk = false;

// ============================================================================
// 5. PRESETS
// ============================================================================
// Sets the colours and animation from the built-in table. Nothing is saved here.
void applyPreset(uint8_t idx) {
  activePresetIdx = idx % kPresetCount;
  const PresetItem &p = kPresets[activePresetIdx];
  cfg.r1 = p.r1; cfg.g1 = p.g1; cfg.b1 = p.b1; cfg.w1 = p.w1;
  cfg.r2 = p.r2; cfg.g2 = p.g2; cfg.b2 = p.b2; cfg.w2 = p.w2;
  cfg.anim = p.anim;
}

// ============================================================================
// 6. STORAGE
// ============================================================================
// Only the mode and the preset survive a power cycle. Sliders stay in RAM only.
// A value is written only when flash holds something different, so repeated saves cost nothing.
void saveConfig() {
  prefs.begin(NVS_NAMESPACE, false);
  if (prefs.getUChar(NVS_KEY_MODE, 0xFF) != cfg.mode) {
    prefs.putUChar(NVS_KEY_MODE, cfg.mode);
  }
  if (prefs.getUChar(NVS_KEY_PRESET, 0xFF) != activePresetIdx) {
    prefs.putUChar(NVS_KEY_PRESET, activePresetIdx);
  }
  if (prefs.getUChar(NVS_KEY_VERSION, 0xFF) != MB_CONFIG_VERSION) {
    prefs.putUChar(NVS_KEY_VERSION, MB_CONFIG_VERSION);
  }
  prefs.end();
  presetSavePending = false;
}

// Preset changes are saved only once the colour has stayed selected for PRESET_SAVE_HOLD_MS.
// Each change restarts the hold, so a fast run of steps is saved once, at the end.
void requestPresetSave(unsigned long now) {
  presetSavePending = true;
  presetSaveDueMs = now + PRESET_SAVE_HOLD_MS;
}

// A saved set from another code version is ignored, so the defaults apply after a firmware change.
void loadConfig() {
  prefs.begin(NVS_NAMESPACE, true);
  bool valid = (prefs.getUChar(NVS_KEY_VERSION, 0) == MB_CONFIG_VERSION);
  cfg.mode = valid ? clampInt(prefs.getUChar(NVS_KEY_MODE, MODE_OEM), MODE_OEM, MODE_CUSTOM) : MODE_OEM;
  activePresetIdx = valid ? prefs.getUChar(NVS_KEY_PRESET, 0) : 0;
  prefs.end();
  if (activePresetIdx >= kPresetCount) activePresetIdx = 0;
  applyPreset(activePresetIdx);
}

// ============================================================================
// 7. ESP-NOW SYNC
// ============================================================================
// Full transmit power and a robust PHY rate. Only the master transmits.
void tuneEspNowLink() {
  esp_wifi_set_max_tx_power(ESPNOW_TX_POWER_QDBM);
#if defined(ESP_IDF_VERSION) && ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(4, 4, 0)
  esp_wifi_config_espnow_rate(WIFI_IF_STA, ESPNOW_PHY_RATE);
#endif
}

void ensureBroadcastPeer(uint8_t channel) {
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, kBroadcastAddr, 6);
  peer.channel = channel;
  peer.encrypt = false;
  if (esp_now_is_peer_exist(kBroadcastAddr)) {
    esp_now_mod_peer(&peer);
  } else {
    esp_now_add_peer(&peer);
  }
}

// Build and send one packet. Every packet is the full state.
void sendPacket(unsigned long now) {
  SyncPacket pkt = cfg;
  pkt.magic = MB_PROTOCOL_MAGIC;
  pkt.doorMask = (cfg.mode == MODE_CUSTOM) ? doorMask : 0x00;
  pkt.eventType = EV_NONE;
  pkt.eventElapsedMs = 0;
  pkt.syncMs = (uint32_t)now;

  if (driveActive) {
    pkt.eventType = EV_DRIVE;
    pkt.anim = ANIM_STATIC;
    pkt.r1 = driveR; pkt.g1 = driveG; pkt.b1 = driveB; pkt.w1 = driveW;
    pkt.eventElapsedMs = (uint16_t)min<unsigned long>(now - driveStartMs, 65535UL);
  } else if (modeSwitchActive) {
    pkt.eventType = EV_MODE_SWITCH;
    pkt.anim = ANIM_STATIC;
    pkt.r1 = CHAMPAGNE_R; pkt.g1 = CHAMPAGNE_G; pkt.b1 = CHAMPAGNE_B; pkt.w1 = CHAMPAGNE_W;
    pkt.eventElapsedMs = (uint16_t)min<unsigned long>(now - modeSwitchStartMs, 65535UL);
  }

  esp_now_send(kBroadcastAddr, (uint8_t *)&pkt, sizeof(SyncPacket));
  lastSyncMs = now;
}

// Send now, then send extra copies so a lost packet doesn't leave a door stale
void queueBurst(uint8_t copies, unsigned long spacingMs) {
  sendPacket(millis());
  if (copies > 1) {
    burstRemaining = copies - 1;
    burstSpacingMs = spacingMs;
    nextBurstMs = millis() + spacingMs;
  }
}

void serviceBurst(unsigned long now) {
  if (burstRemaining > 0 && timeReached(now, nextBurstMs)) {
    sendPacket(now);
    burstRemaining--;
    nextBurstMs = now + burstSpacingMs;
  }
}

// ============================================================================
// 8. EVENTS
// ============================================================================
void startModeSwitch(unsigned long now) {
  modeSwitchActive = true;
  modeSwitchStartMs = now;
  driveActive = false;
  queueBurst(3, BURST_SPACING_MS);
}

// A new drive-mode change restarts the event in the new colour
void startDrive(uint8_t r, uint8_t g, uint8_t b, uint8_t w) {
  driveR = r; driveG = g; driveB = b; driveW = w;
  driveActive = true;
  driveStartMs = millis();
  queueBurst(3, 85);
}

// ============================================================================
// 9. CAN B (read-only: TWAI listen-only, 125 kbps)
// ============================================================================
void initCan() {
  if (!CAN_ENABLED) return;

  twai_general_config_t generalConfig = TWAI_GENERAL_CONFIG_DEFAULT(CAN_TX_PIN, CAN_RX_PIN, TWAI_MODE_LISTEN_ONLY);
  generalConfig.rx_queue_len = 32;
  twai_timing_config_t timingConfig = TWAI_TIMING_CONFIG_125KBITS();
  twai_filter_config_t filterConfig = TWAI_FILTER_CONFIG_ACCEPT_ALL();

  if (twai_driver_install(&generalConfig, &timingConfig, &filterConfig) == ESP_OK &&
      twai_start() == ESP_OK) {
    canReady = true;
  }
}

// Door state is recorded. Door ajar and drive-mode changes only act in custom mode, outside a mode switch.
void pollCan() {
  if (!canReady) return;

  twai_message_t msg;
  uint8_t drained = 0;
  while (drained < 16 && twai_receive(&msg, 0) == ESP_OK) {
    drained++;
    if (msg.extd || msg.rtr) continue;

    canLog[canLogNext].id = msg.identifier;
    canLog[canLogNext].dlc = msg.data_length_code;
    canLog[canLogNext].ageMs = millis();
    memcpy(canLog[canLogNext].data, msg.data, min<uint8_t>(8, msg.data_length_code));
    canLogNext = (canLogNext + 1) % CAN_LOG_ENTRIES;

    if (msg.identifier == CAN_ID_DOORS && msg.data_length_code >= 2) {
      uint8_t raw = msg.data[1];
      uint8_t newMask = 0x00;
      if (raw & 0x01) newMask |= MASK_DOOR_FL;
      if (raw & 0x02) newMask |= MASK_DOOR_FR;
      if (raw & 0x04) newMask |= MASK_DOOR_RL;
      if (raw & 0x08) newMask |= MASK_DOOR_RR;

      if (newMask != doorMask) {
        doorMask = newMask;
        if (cfg.mode == MODE_CUSTOM) {
          queueBurst(3, BURST_SPACING_MS);
        }
      }
    } else if (msg.identifier == CAN_ID_DRIVE_MODE && msg.data_length_code >= 1) {
      uint8_t driveModeByte = msg.data[0] & 0x0F;
      if (driveModeByte != lastDriveModeByte) {
        bool firstSeen = (lastDriveModeByte == 0xFF);
        lastDriveModeByte = driveModeByte;
        if (!firstSeen && cfg.mode == MODE_CUSTOM && !modeSwitchActive) {
          // Provisional colour map. Confirm against the car before relying on it.
          switch (driveModeByte) {
            case 0x01: startDrive(0,   255, 70,  0);  break; // Green for Eco mode
            case 0x02: startDrive(0,   145, 255, 35); break; // Blue for Comfort mode
            case 0x03: startDrive(255, 90,  0,   0);  break; // Orange-Red for Sport mode
            case 0x04: startDrive(255, 0,   0,   0);  break; // Red for Sport+ mode
            case 0x04: startDrive(165, 0,   255,   0);  break; // Purple for Individual mode
            default: break;
          }
        }
      }
    }
  }
}

// ============================================================================
// 10. WI-FI TUNER
// ============================================================================
void touchActivity() {
  lastActivityMs = millis();
}

void startTuner() {
  touchActivity();
  if (tunerActive) return;

  WiFi.setSleep(false);
  WiFi.softAP(AP_SSID, AP_PASSWORD, WIFI_CHANNEL);
  ensureBroadcastPeer(WIFI_CHANNEL);
  dnsServer.start(53, "*", WiFi.softAPIP());
  MDNS.begin(MDNS_HOSTNAME);
  if (!webActive) {
    server.begin();
    webActive = true;
  }
  tunerActive = true;
}

void stopTuner() {
  if (!tunerActive && !webActive) return;
  if (webActive) {
    server.stop();
    webActive = false;
  }
  dnsServer.stop();
  MDNS.end();
  WiFi.softAPdisconnect(true);
  ensureBroadcastPeer(WIFI_CHANNEL);
  tunerActive = false;
  otaGraceActive = false;
}

// Run the tuner's web and DNS work, and close it when idle or when OEM is active
void serviceTuner(unsigned long now) {
  if (!tunerActive) return;

  dnsServer.processNextRequest();
  server.handleClient();

  bool idle = timeReached(now, lastActivityMs + WIFI_IDLE_TIMEOUT_MS);
  bool oemWithoutGrace = (cfg.mode == MODE_OEM) && !otaGraceActive;
  if (idle || oemWithoutGrace) {
    stopTuner();
  }
}

// ============================================================================
// 11. JSON API
// ============================================================================
void handleGetState() {
  JsonDocument doc;
  doc["mode"] = cfg.mode;
  doc["anim"] = cfg.anim;
  doc["presetIdx"] = activePresetIdx;
  doc["canReady"] = canReady;
  doc["r1"] = cfg.r1; doc["g1"] = cfg.g1; doc["b1"] = cfg.b1; doc["w1"] = cfg.w1;
  doc["r2"] = cfg.r2; doc["g2"] = cfg.g2; doc["b2"] = cfg.b2; doc["w2"] = cfg.w2;
  doc["masterBright"] = cfg.masterBright;
  doc["consoleLvl"] = cfg.consoleLvl;
  doc["doorLvl"] = cfg.doorLvl;
  doc["footwellLvl"] = cfg.footwellLvl;
  doc["waveSpeed"] = cfg.waveSpeed;
  doc["waveDepth"] = cfg.waveDepth;
  doc["phaseStep"] = cfg.phaseStep;
  doc["doorMask"] = doorMask;
  doc["ovR"] = cfg.ovR; doc["ovG"] = cfg.ovG; doc["ovB"] = cfg.ovB; doc["ovW"] = cfg.ovW;

  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleGetPresets() {
  JsonDocument doc;
  JsonArray arr = doc["presets"].to<JsonArray>();
  for (uint8_t i = 0; i < kPresetCount; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["name"] = kPresets[i].name;
    o["r1"] = kPresets[i].r1; o["g1"] = kPresets[i].g1; o["b1"] = kPresets[i].b1; o["w1"] = kPresets[i].w1;
    o["r2"] = kPresets[i].r2; o["g2"] = kPresets[i].g2; o["b2"] = kPresets[i].b2; o["w2"] = kPresets[i].w2;
    o["anim"] = kPresets[i].anim;
  }
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

// Calibration aid: the car's live PWM readings, for setting OEM thresholds (see INSTALL.md)
void handleGetOem() {
  JsonDocument doc;
  doc["blueDuty"] = pwmBlueDuty;
  doc["amberDuty"] = pwmAmberDuty;
  doc["level"] = oemLevel;
  doc["brightness"] = oemBrightness;
  doc["groundOffsetMv"] = groundOffsetMv;
  doc["blueHz"] = pwmBlueHz;
  doc["amberHz"] = pwmAmberHz;
  doc["code"] = oemCode;
  doc["windowUs"] = PWM_WINDOW_US;
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleGetCanLog() {
  JsonDocument doc;
  doc["canReady"] = canReady;
  JsonArray frames = doc["frames"].to<JsonArray>();
  uint32_t now = millis();
  for (uint8_t i = 0; i < CAN_LOG_ENTRIES; i++) {
    if (canLog[i].id == 0) continue;
    JsonObject f = frames.add<JsonObject>();
    char idHex[8];
    snprintf(idHex, sizeof(idHex), "0x%03X", (unsigned int)canLog[i].id);
    f["id"] = idHex;
    f["msAgo"] = now - canLog[i].ageMs;
    char bytesHex[32] = {0};
    for (uint8_t b = 0; b < canLog[i].dlc; b++) {
      char tmp[4];
      snprintf(tmp, sizeof(tmp), "%02X ", canLog[i].data[b]);
      strlcat(bytesHex, tmp, sizeof(bytesHex));
    }
    f["data"] = bytesHex;
  }
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

// Accepts mode, preset, and the four brightness sliders. Sliders are kept in RAM only and are
// not saved to flash. Mode changes are saved immediately; preset changes are saved after the hold.
void handlePostState() {
  touchActivity();
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"no body\"}");
    return;
  }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", "{\"error\":\"bad json\"}");
    return;
  }

  uint8_t prevMode = cfg.mode;
  uint8_t prevPreset = activePresetIdx;

  if (doc["presetIdx"].is<int>()) {
    cfg.mode = MODE_CUSTOM;
    applyPreset((uint8_t)max(0, (int)doc["presetIdx"]));
  }
  if (doc["mode"].is<int>())         cfg.mode = clampInt(doc["mode"], MODE_OEM, MODE_CUSTOM);
  if (doc["masterBright"].is<int>()) cfg.masterBright = clampInt(doc["masterBright"], 0, 255);
  if (doc["consoleLvl"].is<int>())   cfg.consoleLvl = clampInt(doc["consoleLvl"], 0, 100);
  if (doc["doorLvl"].is<int>())      cfg.doorLvl = clampInt(doc["doorLvl"], 0, 100);
  if (doc["footwellLvl"].is<int>())  cfg.footwellLvl = clampInt(doc["footwellLvl"], 0, 100);

  if (cfg.mode != prevMode) {
    if (cfg.mode == MODE_CUSTOM) startTuner();    // the tuner only runs in custom; serviceTuner closes it in OEM
    startModeSwitch(millis());
  } else {
    queueBurst(2, 120);
  }
  if (cfg.mode != prevMode) {
    saveConfig();
  }
  if (activePresetIdx != prevPreset) {
    requestPresetSave(millis());
  }
  handleGetState();
}

void handleWifiClose() {
  touchActivity();
  queueBurst(2, 100);
  server.send(200, "application/json", "{\"ok\":true}");
  delay(180);
  stopTuner();
}

// ============================================================================
// 12. WEB UI AND UPLOADS
// ============================================================================
void serveIndex() {
  if (LittleFS.exists("/index.html")) {
    File f = LittleFS.open("/index.html", "r");
    if (f) {
      server.streamFile(f, "text/html");
      f.close();
      return;
    }
  }
  // Fallback when no web UI has been uploaded. The scroll wheel does not need this page.
  server.send(200, "text/html",
    "<!DOCTYPE html><html><body style='font-family:sans-serif;background:#111;color:#fff;padding:2rem'>"
    "<h2>MB Ambient: setup and updates</h2>"
    "<form method='POST' action='/update' enctype='multipart/form-data'>"
    "<input type='file' name='update' accept='.html,.bin' required><br><br>"
    "<button type='submit' style='padding:10px 20px'>Upload</button>"
    "</form></body></html>");
}

void handleUploadFinished() {
  touchActivity();
  if (uploadIsFirmware) {
    if (uploadOk) {
      prefs.begin(NVS_NAMESPACE, false);
      prefs.putBool(NVS_KEY_OTA_GRACE, true);
      prefs.end();
      server.send(200, "application/json", "{\"ok\":true,\"reboot\":true}");
      delay(250);
      ESP.restart();
    } else {
      server.send(500, "application/json", "{\"ok\":false,\"error\":\"ota_failed\"}");
    }
  } else {
    server.send(200, "application/json", uploadOk ? "{\"ok\":true,\"reboot\":false}" : "{\"ok\":false}");
  }
}

// Accepts index.html (web UI) and .bin (firmware). Anything else is refused.
void handleUploadChunk() {
  touchActivity();
  HTTPUpload &upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    uploadOk = false;
    uploadIsFirmware = false;          // reset, so a refused file is not reported as a failed firmware update
    String fname = upload.filename;
    fname.toLowerCase();
    if (fname.endsWith(".bin")) {
      uploadIsFirmware = true;
      uploadOk = Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH);
    } else if (fname.endsWith(".html")) {
      uploadIsFirmware = false;
      uploadFile = LittleFS.open("/index.html", "w");
      uploadOk = (bool)uploadFile;
    }
  } else if (upload.status == UPLOAD_FILE_WRITE && uploadOk) {
    if (uploadIsFirmware) {
      if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) uploadOk = false;
    } else if (uploadFile) {
      if (uploadFile.write(upload.buf, upload.currentSize) != upload.currentSize) uploadOk = false;
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (uploadIsFirmware) {
      uploadOk = uploadOk && Update.end(true) && !Update.hasError();
    } else if (uploadFile) {
      uploadFile.close();
    }
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    uploadOk = false;
    if (uploadIsFirmware) Update.abort();
    else if (uploadFile) uploadFile.close();
  }
}

void setupWebServer() {
  server.on("/", HTTP_GET, serveIndex);
  server.onNotFound(serveIndex);

  server.on("/api/state", HTTP_GET, handleGetState);
  server.on("/api/state", HTTP_POST, handlePostState);
  server.on("/api/presets", HTTP_GET, handleGetPresets);
  server.on("/api/oem", HTTP_GET, handleGetOem);
  server.on("/api/can-log", HTTP_GET, handleGetCanLog);
  server.on("/api/wifi-close", HTTP_POST, handleWifiClose);
  server.on("/update", HTTP_POST, handleUploadFinished, handleUploadChunk);
}

// ============================================================================
// 13. OEM DIAL
// ============================================================================
void updateOemReadings(unsigned long now) {
  unsigned long interval = (cfg.mode == MODE_OEM) ? PWM_POLL_OEM_MS : PWM_POLL_CUSTOM_MS;
  if (lastPwmPollMs != 0 && !timeReached(now, lastPwmPollMs + interval)) return;
  lastPwmPollMs = now;

  groundOffsetMv = readGroundOffsetMv(PIN_GROUND_SENSE, PWM_WINDOW_US);
  PwmSample blue = readPwmSample(PIN_OEM_BLUE, PWM_WINDOW_US, groundOffsetMv);
  PwmSample amber = readPwmSample(PIN_OEM_AMBER, PWM_WINDOW_US, groundOffsetMv);
  pwmBlueDuty = blue.duty;
  pwmAmberDuty = amber.duty;
  pwmBlueHz = blue.freqHz;
  pwmAmberHz = amber.freqHz;
  oemLevel = oemLevelFromDuty(max(pwmBlueDuty, pwmAmberDuty));
  oemBrightness = oemLevelBrightness(oemLevel);
  oemCode = oemCodeFromDuty(pwmBlueDuty, pwmAmberDuty);
}

// Clockwise (ring forward) counts towards custom in OEM. Anticlockwise counts towards OEM in custom.
// In custom, every step also cycles presets in its direction. Steps are ignored during a mode switch.
void handleDial(uint8_t code, unsigned long now) {
  static uint8_t stableCode = 0;
  static uint8_t candidateCode = 0;
  static unsigned long candidateSinceMs = 0;
  static int8_t stepCount = 0;
  static unsigned long sequenceStartMs = 0;
  static unsigned long lastStepMs = 0;

  if (code == OEM_CODE_NONE) {
    stableCode = 0;
    candidateCode = 0;
    stepCount = 0;
    return;
  }

  if (code != candidateCode) {
    candidateCode = code;
    candidateSinceMs = now;
    return;
  }
  if ((now - candidateSinceMs) < DIAL_DEBOUNCE_MS) return;

  if (stableCode == 0) {
    stableCode = candidateCode;
    return;
  }
  if (candidateCode == stableCode) return;

  // The stock colours cycle neutral -> amber -> ice. Forward ring = clockwise.
  int ringDelta = ((int)candidateCode - (int)stableCode + 3) % 3;
  int8_t dir = (ringDelta == 1) ? 1 : -1;
  stableCode = candidateCode;

  if (modeSwitchActive) return;

  if (cfg.mode == MODE_OEM && dir < 0) {       // anticlockwise does nothing in OEM
    stepCount = 0;
    return;
  }

  bool newSequence = (stepCount == 0) ||
                     ((now - sequenceStartMs) > DIAL_WINDOW_MS) ||
                     ((now - lastStepMs) > DIAL_MAX_GAP_MS) ||
                     ((stepCount > 0) != (dir > 0));
  if (newSequence) {
    stepCount = 0;
    sequenceStartMs = now;
  }
  stepCount += dir;
  lastStepMs = now;

  if (cfg.mode == MODE_OEM) {
    if (stepCount >= DIAL_STEPS_TO_SWITCH) {
      stepCount = 0;
      cfg.mode = MODE_CUSTOM;
      startTuner();
      startModeSwitch(now);
      saveConfig();
    }
  } else {
    if (stepCount <= -DIAL_STEPS_TO_SWITCH) {
      stepCount = 0;
      cfg.mode = MODE_OEM;
      stopTuner();
      startModeSwitch(now);
      saveConfig();
    } else {
      uint8_t nextIdx = (dir > 0)
        ? (activePresetIdx + 1) % kPresetCount
        : (activePresetIdx + kPresetCount - 1) % kPresetCount;
      applyPreset(nextIdx);
      requestPresetSave(now);
      queueBurst(2, 110);
    }
  }
}

// ============================================================================
// 14. SETUP
// ============================================================================
void setup() {
  mbWatchdogInit(WATCHDOG_TIMEOUT_MS);

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  LittleFS.begin(true);                  // only for the optional web UI
  loadConfig();

  strip.begin();
  strip.clear();
  strip.show();

  WiFi.mode(WIFI_AP_STA);
  WiFi.setSleep(false);
  if (esp_now_init() == ESP_OK) {
    ensureBroadcastPeer(WIFI_CHANNEL);
    tuneEspNowLink();
  }

  initCan();
  setupWebServer();

  prefs.begin(NVS_NAMESPACE, false);
  otaGraceActive = prefs.getBool(NVS_KEY_OTA_GRACE, false);
  if (otaGraceActive) prefs.putBool(NVS_KEY_OTA_GRACE, false);
  prefs.end();

  // Tuner: after an OTA update, and whenever the car starts in custom mode. Never in OEM otherwise.
  if (otaGraceActive || cfg.mode == MODE_CUSTOM) {
    startTuner();
  }

  queueBurst(3, BURST_SPACING_MS);
  bootMs = millis();
  lastBlendMs = bootMs;
  updateOemReadings(bootMs);
}

// ============================================================================
// 15. LOOP
// Order: watchdog, CAN, tuner, saves, events, OEM reading, dial, bursts, heartbeat, render
// ============================================================================
void loop() {
  mbWatchdogFeed();
  unsigned long now = millis();

  pollCan();
  serviceTuner(now);

  if (presetSavePending && timeReached(now, presetSaveDueMs)) {
    saveConfig();                       // the colour has stayed selected for PRESET_SAVE_HOLD_MS
  }

  // End of events: one trailing packet with EV_NONE goes out via the burst
  if (modeSwitchActive && timeReached(now, modeSwitchStartMs + MODE_SWITCH_DURATION_MS)) {
    modeSwitchActive = false;
    queueBurst(2, 90);
  }
  if (driveActive && timeReached(now, driveStartMs + DRIVE_DURATION_MS)) {
    driveActive = false;
    queueBurst(2, 90);
  }
  bool eventActive = modeSwitchActive || driveActive;
  if (eventActive && timeReached(now, lastSyncMs + EVENT_SYNC_MS)) {
    sendPacket(now);
  }

  updateOemReadings(now);
  handleDial(oemCode, now);

  serviceBurst(now);
  if (burstRemaining == 0 && timeReached(now, lastSyncMs + SYNC_HEARTBEAT_MS)) {
    sendPacket(now);
  }

  // Footwell door-ajar blend, time-based so every footwell ramps in step with the doors
  float dtFrac = constrain((float)(now - lastBlendMs) / (float)AJAR_RAMP_MS, 0.0f, 1.0f);
  lastBlendMs = now;
  const uint8_t footwellMask[4] = {MASK_DOOR_FL, MASK_DOOR_FR, MASK_DOOR_RL, MASK_DOOR_RR};
  for (int corner = 0; corner < 4; corner++) {
    bool open = (cfg.mode == MODE_CUSTOM) && (doorMask & footwellMask[corner]);
    footBlend[corner] = constrain(footBlend[corner] + (open ? dtFrac : -dtFrac), 0.0f, 1.0f);
  }

  // Car level 0 (no PWM): show nothing
  if (oemLevel == 0) {                 // no PWM signal = level 0: LEDs off, even during an event
    strip.clear();
    strip.show();
    delay(20);
    return;
  }

  // Render
  float bootFade = 1.0f;
  float sinceBoot = (float)(now - bootMs);
  if (sinceBoot < SOFT_START_MS) {
    float s = sinf((sinceBoot / SOFT_START_MS) * (PI * 0.5f));
    bootFade = s * s;
  }

  float bright = cfg.masterBright / 255.0f;

  // Event colour and envelope. The event is crossfaded over each LED's base colour.
  float eventEnv = 0.0f;
  Rgbw eventColour = rgbw(0, 0, 0, 0);
  if (driveActive) {
    eventEnv = driveEnvelope((float)(now - driveStartMs));
    eventColour = scaleRgbw(rgbw(driveR, driveG, driveB, driveW), bright * oemBrightness * bootFade);
  } else if (modeSwitchActive) {
    eventEnv = modeSwitchEnvelope((float)(now - modeSwitchStartMs));
    eventColour = scaleRgbw(rgbw(CHAMPAGNE_R, CHAMPAGNE_G, CHAMPAGNE_B, CHAMPAGNE_W),
                            bright * oemBrightness * bootFade);
  }

  Rgbw courtesy = rgbw(cfg.ovR, cfg.ovG, cfg.ovB, cfg.ovW);

  for (int i = 0; i < MASTER_LEDS; i++) {
    const PixelMap &px = kMasterMap[i];
    Rgbw c;

    if (cfg.mode == MODE_OEM) {
      c = oemColour(oemCode, oemBrightness * bootFade);
    } else {
      float zoneLvl = px.footwell ? cfg.footwellLvl / 100.0f : cfg.consoleLvl / 100.0f;
      float phaseRad = px.corner * (cfg.phaseStep / 255.0f) * PI;
      float driftRad = px.rear ? PI * 0.5f : 0.0f;
      c = computeAnim(cfg, phaseRad, driftRad, (unsigned long)now);
      c = scaleRgbw(c, bright * zoneLvl * oemBrightness * bootFade);
    }

    if (eventEnv > 0.0f) {
      c = mixRgbw(c, eventColour, eventEnv);
    }

    // Footwells match the door nodes: dim coloured channels and add the courtesy colour
    if (px.footwell) {
      float blend = footBlend[px.corner];
      float keep = 1.0f - blend * (1.0f - AJAR_COLOUR_DIM_PCT / 100.0f);
      c = addRgbw(scaleRgbw(c, keep), scaleRgbw(courtesy, blend));
    }

    strip.setPixelColor(i, strip.Color(u8(c.r), u8(c.g), u8(c.b), u8(c.w)));
  }

  strip.show();
  delay(12);
}