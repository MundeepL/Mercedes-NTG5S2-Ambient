#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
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
// 1. HARDWARE, NETWORK, CAN-B & LED CONFIG
// ============================================================================
#define LED_PIN                    4
#define PIN_BLUE_SENSE             2
#define PIN_AMBER_SENSE            3
#define SOFT_START_MS              350.0f
#define WIFI_IDLE_TIMEOUT_MS       (5UL * 60UL * 1000UL)
#define NVS_SAVE_DEBOUNCE_MS       2500UL
#define SYNC_HEARTBEAT_MS          2500UL
#define EVENT_SYNC_MS              40UL      // broadcast rate while welcome/pulse runs
#define PWM_SAMPLE_WINDOW_US       8000UL
#define PWM_POLL_OEM_MS            80UL
#define PWM_POLL_CUSTOM_MS         260UL
#define WIFI_CHANNEL               1

// Read-only CAN B (125 kbps) via SN65HVD230 3.3V transceiver
#define CAN_TX_PIN                 GPIO_NUM_5
#define CAN_RX_PIN                 GPIO_NUM_6
#define CAN_ENABLED                true
#define CAN_ID_DOORS               0x236
#define CAN_ID_DRIVEMODE           0x240

#define AP_SSID                    "MB Ambient"
#define AP_PASSWORD                "XxE9QCPe"
#define MDNS_HOSTNAME              "mb-ambient"

// COMAND dial: this many steps in one direction within the window toggles mode
#define COMAND_STEPS_TOGGLE        6
#define COMAND_WINDOW_MS           5000UL

// Door-ajar behaviour: coloured LEDs drop to this % while a door is open
#define AJAR_COLOUR_DIM_PCT        20
#define AJAR_BLEND_STEP            0.08f

#define EVENT_MIN_DIM              0.25f
#define PULSE_DURATION_MS          2200UL
#define WELCOME_DURATION_MS        3200UL
#define MAX_PRESETS                96
#define CAN_LOG_SIZE               16

// Pixel layout on the centre console master (8 LEDs)
// Footwells first (front L/R, rear L/R), then the console frame (2 top, 2 bottom)
#define PX_FW_FL                   0
#define PX_FW_FR                   1
#define PX_FW_RL                   2
#define PX_FW_RR                   3
#define PX_FRAME_START             4
#define MASTER_LEDS                8

#define MASK_DOOR_FL               0x01
#define MASK_DOOR_FR               0x02
#define MASK_DOOR_RL               0x04
#define MASK_DOOR_RR               0x08

#define UNLOCK_R                   255
#define UNLOCK_G                   140
#define UNLOCK_B                   15
#define UNLOCK_W                   160

// Event types carried in the sync packet
#define EV_NONE                    0
#define EV_WELCOME                 1
#define EV_PULSE                   2

#define SYNC_MAGIC                 0xA6

Adafruit_NeoPixel strip(MASTER_LEDS, LED_PIN, NEO_GRBW + NEO_KHZ800);
WebServer server(80);
DNSServer dnsServer;
Preferences prefs;

// ============================================================================
// 2. SHARED ESP-NOW SYNC PACKET & PRESET TABLE (MUST MATCH slaves.ino)
// ============================================================================
struct __attribute__((packed)) SyncPacket {
  uint8_t  magic;            // 0xA6
  uint8_t  mode;             // 0 = Stealth (OEM follow), 1 = Custom
  uint8_t  anim;             // 0 = Static, 2 = Wave, 3 = Drift
  uint8_t  r1, g1, b1, w1;
  uint8_t  r2, g2, b2, w2;
  uint8_t  masterBright;
  uint8_t  waterfallLvl;     // centre console frame
  uint8_t  frontDoorLvl;     // front doors + front footwells
  uint8_t  rearDoorLvl;      // rear doors + rear footwells
  uint8_t  handlePct;        // front door pocket LED
  uint8_t  waveSpeed;
  uint8_t  waveDepth;
  uint8_t  phaseStep;
  uint8_t  doorMask;         // doors open; always 0 in Stealth
  uint8_t  ovR, ovG, ovB, ovW; // door-ajar colour (white)
  uint8_t  eventType;        // EV_NONE / EV_WELCOME / EV_PULSE
  uint16_t eventElapsedMs;   // time since the event started
};

struct PresetItem {
  char    name[24];
  uint8_t r1, g1, b1, w1;
  uint8_t r2, g2, b2, w2;
  uint8_t anim;
};

PresetItem presets[MAX_PRESETS];
uint8_t presetCount = 0;
uint8_t activePresetIdx = 0;

SyncPacket state = {
  SYNC_MAGIC, 0, 0,
  0, 145, 255, 35,
  0, 229, 255, 0,
  200, 100, 100, 100, 75,
  30, 40, 64,
  0x00,
  0, 0, 0, 255,
  EV_NONE, 0
};

const uint8_t broadcastAddr[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

bool wifiTunerActive = false;
bool webServerRunning = false;
unsigned long wifiAutoCloseMs = 0;
unsigned long lastWifiActivityMs = 0;
unsigned long lastSyncMs = 0;
unsigned long lastSaveRequestMs = 0;
unsigned long lastPwmPollMs = 0;
unsigned long bootMs = 0;
bool pendingNvsSave = false;

// Non-blocking ESP-NOW retry burst queue
uint8_t burstRemaining = 0;
unsigned long burstSpacingMs = 95;
unsigned long nextBurstAtMs = 0;

// Cached OEM PWM readings
float cachedBlueDuty = 0.0f;
float cachedAmberDuty = 0.0f;
float cachedOemDimmer = 0.0f;
uint8_t cachedOemCode = 0;

// Champagne welcome sweep (mode changes)
bool welcomeActive = false;
unsigned long welcomeStartMs = 0;

// Drive-mode pulse (custom mode only)
bool pulseActive = false;
unsigned long pulseStartMs = 0;
uint8_t pulseR = 0, pulseG = 0, pulseB = 0, pulseW = 0;
uint8_t lastDriveModeByte = 0xFF;

// Door-ajar blend per footwell (0 = normal, 1 = white)
float footBlend[4] = {0.0f, 0.0f, 0.0f, 0.0f};

bool canReady = false;

struct CanLogEntry {
  uint32_t id;
  uint8_t  dlc;
  uint8_t  data[8];
  uint32_t ageMs;
};
CanLogEntry canLog[CAN_LOG_SIZE];
uint8_t canLogIdx = 0;

File uploadFile;
bool uploadIsFirmware = false;
bool uploadOk = false;

static inline bool timeReached(unsigned long now, unsigned long target) {
  return (long)(now - target) >= 0;
}

static inline uint8_t clampU8(int v, int lo = 0, int hi = 255) {
  if (v < lo) return (uint8_t)lo;
  if (v > hi) return (uint8_t)hi;
  return (uint8_t)v;
}

static inline uint8_t toU8(float v) {
  if (v <= 0.0f) return 0;
  if (v >= 255.0f) return 255;
  return (uint8_t)v;
}

static inline uint16_t elapsedU16(unsigned long now, unsigned long start) {
  unsigned long e = now - start;
  return (e > 65535UL) ? 65535 : (uint16_t)e;
}

// ============================================================================
// 3. SHARED COLOUR HELPERS (identical in master.ino and slaves.ino)
// ============================================================================
float calcBreathEnv(float elapsedMs, float delayMs) {
  float t = elapsedMs - delayMs;
  if (t <= 0.0f || t >= 2200.0f) return 0.0f;
  float s = sinf((t / 2200.0f) * PI);
  return s * s * 0.85f;
}

// Stock 3-colour OEM output. code: 1 = amber, 2 = ice, 3 = neutral white
void oemColour(uint8_t code, float f, float &r, float &g, float &b, float &w) {
  r = 0; g = 0; b = 0; w = 0;
  if (code == 3)      { b = 25 * f; w = 255 * f; }
  else if (code == 1) { r = 255 * f; g = 85 * f; w = 15 * f; }
  else if (code == 2) { g = 135 * f; b = 255 * f; w = 55 * f; }
}

// Custom colour output before brightness scaling. Static, Wave or Drift.
void computeAnim(const SyncPacket &p, float wavePhaseRad, float driftOffsetRad,
                 unsigned long now, float &r, float &g, float &b, float &w) {
  if (p.anim == 2) {
    float speedHz = max(0.1f, p.waveSpeed / 25.0f);
    float wave = 0.5f + 0.5f * sinf(((float)now * 0.001f) * speedHz * TWO_PI - wavePhaseRad);
    float depth = p.waveDepth / 100.0f;
    float mod = (1.0f - depth) + depth * wave;
    r = p.r1 * mod; g = p.g1 * mod; b = p.b1 * mod; w = p.w1 * mod;
  } else if (p.anim == 3) {
    float t = 0.5f + 0.5f * sinf(((float)now / 4000.0f) * TWO_PI - driftOffsetRad);
    r = p.r1 * (1.0f - t) + p.r2 * t;
    g = p.g1 * (1.0f - t) + p.g2 * t;
    b = p.b1 * (1.0f - t) + p.b2 * t;
    w = p.w1 * (1.0f - t) + p.w2 * t;
  } else {
    r = p.r1; g = p.g1; b = p.b1; w = p.w1;
  }
}

// ============================================================================
// 4. PRESET TABLE LOADER
// ============================================================================
void loadDefaultPresets() {
  presetCount = 3;
  presets[0] = {"Warm White",  255, 140, 20,  200, 255, 110, 0,   120, 0};
  presets[1] = {"Polar Ice",   0,   90,  255, 220, 0,   145, 255, 35,  0};
  presets[2] = {"Ocean Drift", 0,   51,  255, 0,   0,   229, 255, 0,   3};
}

void loadPresetsFromFS() {
  if (!LittleFS.exists("/presets.json")) {
    loadDefaultPresets();
    return;
  }
  File f = LittleFS.open("/presets.json", "r");
  if (!f) {
    loadDefaultPresets();
    return;
  }
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();

  JsonArray arr = err ? JsonArray() : (doc.is<JsonArray>() ? doc.as<JsonArray>() : doc["presets"].as<JsonArray>());
  if (err || arr.isNull()) {
    loadDefaultPresets();
    return;
  }

  presetCount = 0;
  for (JsonObject item : arr) {
    if (presetCount >= MAX_PRESETS) break;
    PresetItem &p = presets[presetCount];
    strlcpy(p.name, item["name"] | "Preset", sizeof(p.name));
    p.r1 = clampU8(item["r1"] | 0);
    p.g1 = clampU8(item["g1"] | 0);
    p.b1 = clampU8(item["b1"] | 0);
    p.w1 = clampU8(item["w1"] | 0);          // missing white = off, not full white
    p.r2 = clampU8(item["r2"] | p.r1);
    p.g2 = clampU8(item["g2"] | p.g1);
    p.b2 = clampU8(item["b2"] | p.b1);
    p.w2 = clampU8(item["w2"] | p.w1);
    uint8_t a = clampU8(item["anim"] | 0, 0, 3);
    p.anim = (a == 1) ? 0 : a;                // 1 (old Welcome) is no longer a preset anim
    presetCount++;
  }
  if (presetCount == 0) loadDefaultPresets();
  if (activePresetIdx >= presetCount) activePresetIdx = 0;
}

void applyPreset(uint8_t idx, bool scheduleSave = true) {
  if (presetCount == 0) return;
  activePresetIdx = idx % presetCount;
  PresetItem &p = presets[activePresetIdx];
  state.r1 = p.r1; state.g1 = p.g1; state.b1 = p.b1; state.w1 = p.w1;
  state.r2 = p.r2; state.g2 = p.g2; state.b2 = p.b2; state.w2 = p.w2;
  state.anim = p.anim;
  if (scheduleSave) {
    pendingNvsSave = true;
    lastSaveRequestMs = millis();
  }
}

// ============================================================================
// 5. NVS PERSISTENCE & ESP-NOW SYNC
// ============================================================================
void saveStateNow() {
  SyncPacket toSave = state;
  toSave.magic = SYNC_MAGIC;
  toSave.doorMask = 0x00;
  toSave.eventType = EV_NONE;
  toSave.eventElapsedMs = 0;

  prefs.begin("mb-ambient", false);
  prefs.putBytes("cfg", &toSave, sizeof(SyncPacket));
  prefs.putUChar("pIdx", activePresetIdx);
  prefs.end();
  pendingNvsSave = false;
}

void loadState() {
  prefs.begin("mb-ambient", true);
  activePresetIdx = prefs.getUChar("pIdx", 0);
  if (prefs.getBytesLength("cfg") == sizeof(SyncPacket)) {
    SyncPacket saved;
    prefs.getBytes("cfg", &saved, sizeof(SyncPacket));
    if (saved.magic == SYNC_MAGIC) {
      state = saved;
      state.doorMask = 0x00;
      state.eventType = EV_NONE;
      state.eventElapsedMs = 0;
    }
  }
  prefs.end();
}

void ensureBroadcastPeer(uint8_t channel) {
  esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, broadcastAddr, 6);
  peer.channel = channel;
  peer.encrypt = false;
  if (esp_now_is_peer_exist(broadcastAddr)) {
    esp_now_mod_peer(&peer);
  } else {
    esp_now_add_peer(&peer);
  }
}

// Every packet carries the full state. While an event runs, the event type and
// its elapsed time go with it, so slaves never have to track start times.
void broadcastSync() {
  unsigned long now = millis();
  SyncPacket pkt = state;
  pkt.magic = SYNC_MAGIC;
  pkt.doorMask = (state.mode == 1) ? state.doorMask : 0x00;
  pkt.eventType = EV_NONE;
  pkt.eventElapsedMs = 0;

  if (pulseActive) {
    pkt.eventType = EV_PULSE;
    pkt.anim = 0;
    pkt.r1 = pulseR; pkt.g1 = pulseG; pkt.b1 = pulseB; pkt.w1 = pulseW;
    pkt.eventElapsedMs = elapsedU16(now, pulseStartMs);
  } else if (welcomeActive) {
    pkt.eventType = EV_WELCOME;
    pkt.anim = 0;
    pkt.r1 = UNLOCK_R; pkt.g1 = UNLOCK_G; pkt.b1 = UNLOCK_B; pkt.w1 = UNLOCK_W;
    pkt.eventElapsedMs = elapsedU16(now, welcomeStartMs);
  }

  esp_now_send(broadcastAddr, (uint8_t *)&pkt, sizeof(SyncPacket));
  lastSyncMs = now;
}

void queueSyncBurst(uint8_t shots = 3, unsigned long spacingMs = 95) {
  broadcastSync();
  if (shots > 1) {
    burstRemaining = shots - 1;
    burstSpacingMs = spacingMs;
    nextBurstAtMs = millis() + spacingMs;
  }
}

void serviceSyncBurst(unsigned long now) {
  if (burstRemaining > 0 && timeReached(now, nextBurstAtMs)) {
    broadcastSync();
    burstRemaining--;
    nextBurstAtMs = now + burstSpacingMs;
  }
}

void triggerWelcomeSweep(unsigned long now) {
  welcomeActive = true;
  welcomeStartMs = now;
  pulseActive = false;
  queueSyncBurst(3, 95);
}

// ============================================================================
// 6. READ-ONLY CAN B (TWAI_MODE_LISTEN_ONLY @ 125 KBPS)
// ============================================================================
void initCanListenOnly() {
  if (!CAN_ENABLED) return;

  twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(
    CAN_TX_PIN, CAN_RX_PIN, TWAI_MODE_LISTEN_ONLY
  );
  g_config.rx_queue_len = 32;

  twai_timing_config_t t_config = TWAI_TIMING_CONFIG_125KBITS();
  twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

  if (twai_driver_install(&g_config, &t_config, &f_config) == ESP_OK) {
    if (twai_start() == ESP_OK) {
      canReady = true;
    }
  }
}

void triggerDriveModePulse(uint8_t r, uint8_t g, uint8_t b, uint8_t w) {
  pulseR = r; pulseG = g; pulseB = b; pulseW = w;
  pulseActive = true;
  pulseStartMs = millis();
  queueSyncBurst(3, 85);
}

// CAN is always recorded, but door and drive-mode events only act in custom mode
void pollCanBus() {
  if (!canReady) return;

  twai_message_t msg;
  uint8_t drained = 0;
  while (drained < 16 && twai_receive(&msg, 0) == ESP_OK) {
    drained++;
    if (msg.extd || msg.rtr) continue;

    canLog[canLogIdx].id = msg.identifier;
    canLog[canLogIdx].dlc = msg.data_length_code;
    canLog[canLogIdx].ageMs = millis();
    memcpy(canLog[canLogIdx].data, msg.data, min((uint8_t)8, msg.data_length_code));
    canLogIdx = (canLogIdx + 1) % CAN_LOG_SIZE;

    if (msg.identifier == CAN_ID_DOORS && msg.data_length_code >= 2) {
      uint8_t raw = msg.data[1];
      uint8_t newMask = 0x00;
      if (raw & 0x01) newMask |= MASK_DOOR_FL;
      if (raw & 0x02) newMask |= MASK_DOOR_FR;
      if (raw & 0x04) newMask |= MASK_DOOR_RL;
      if (raw & 0x08) newMask |= MASK_DOOR_RR;

      if (newMask != state.doorMask) {
        state.doorMask = newMask;
        queueSyncBurst(3, 95);
      }
    } else if (msg.identifier == CAN_ID_DRIVEMODE && msg.data_length_code >= 1) {
      uint8_t dm = msg.data[0] & 0x0F;
      if (dm != lastDriveModeByte) {
        bool firstSeen = (lastDriveModeByte == 0xFF);
        lastDriveModeByte = dm;
        if (!firstSeen && state.mode == 1 && !welcomeActive) {
          switch (dm) {
            case 0x01: triggerDriveModePulse(0,   255, 70,  0);  break;
            case 0x02: triggerDriveModePulse(0,   145, 255, 35); break;
            case 0x03: triggerDriveModePulse(255, 90,  0,   0);  break;
            case 0x04: triggerDriveModePulse(255, 0,   0,   0);  break;
            default: break;
          }
        }
      }
    }
  }
}

// ============================================================================
// 7. WI-FI TUNER, IDLE TIMEOUT, UNIFIED OTA UPLOADER & JSON API
// ============================================================================
void touchWifiActivity() {
  lastWifiActivityMs = millis();
}

void startWifiTuner(unsigned long autoCloseDurationMs = 0) {
  unsigned long now = millis();
  touchWifiActivity();

  if (!wifiTunerActive) {
    WiFi.setSleep(false);
    WiFi.softAP(AP_SSID, AP_PASSWORD, WIFI_CHANNEL);   // WPA2
    ensureBroadcastPeer(WIFI_CHANNEL);
    dnsServer.start(53, "*", WiFi.softAPIP());
    MDNS.begin(MDNS_HOSTNAME);
    if (!webServerRunning) {
      server.begin();
      webServerRunning = true;
    }
    wifiTunerActive = true;
  }
  wifiAutoCloseMs = (autoCloseDurationMs > 0) ? (now + autoCloseDurationMs) : 0;
}

void stopWifiTuner() {
  if (!wifiTunerActive && !webServerRunning) return;
  if (webServerRunning) {
    server.stop();
    webServerRunning = false;
  }
  dnsServer.stop();
  MDNS.end();
  WiFi.softAPdisconnect(true);
  ensureBroadcastPeer(WIFI_CHANNEL);
  wifiTunerActive = false;
  wifiAutoCloseMs = 0;
}

void handleGetState() {
  JsonDocument doc;
  doc["mode"] = state.mode;
  doc["anim"] = state.anim;
  doc["presetIdx"] = activePresetIdx;
  doc["canReady"] = canReady;
  doc["r1"] = state.r1; doc["g1"] = state.g1; doc["b1"] = state.b1; doc["w1"] = state.w1;
  doc["r2"] = state.r2; doc["g2"] = state.g2; doc["b2"] = state.b2; doc["w2"] = state.w2;
  doc["masterBright"] = state.masterBright;
  doc["waterfallLvl"] = state.waterfallLvl;
  doc["frontDoorLvl"] = state.frontDoorLvl;
  doc["rearDoorLvl"]  = state.rearDoorLvl;
  doc["handlePct"]    = state.handlePct;
  doc["waveSpeed"]    = state.waveSpeed;
  doc["waveDepth"]    = state.waveDepth;
  doc["phaseStep"]    = state.phaseStep;
  doc["doorMask"]     = state.doorMask;
  doc["ovR"] = state.ovR; doc["ovG"] = state.ovG; doc["ovB"] = state.ovB; doc["ovW"] = state.ovW;

  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleGetPresets() {
  if (LittleFS.exists("/presets.json")) {
    File f = LittleFS.open("/presets.json", "r");
    if (f) {
      server.streamFile(f, "application/json");
      f.close();
      return;
    }
  }
  JsonDocument doc;
  JsonArray arr = doc["presets"].to<JsonArray>();
  for (uint8_t i = 0; i < presetCount; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["name"] = presets[i].name;
    o["r1"] = presets[i].r1; o["g1"] = presets[i].g1; o["b1"] = presets[i].b1; o["w1"] = presets[i].w1;
    o["r2"] = presets[i].r2; o["g2"] = presets[i].g2; o["b2"] = presets[i].b2; o["w2"] = presets[i].w2;
    o["anim"] = presets[i].anim;
  }
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleGetCanLog() {
  JsonDocument doc;
  doc["canReady"] = canReady;
  JsonArray arr = doc["frames"].to<JsonArray>();
  uint32_t now = millis();
  for (uint8_t i = 0; i < CAN_LOG_SIZE; i++) {
    if (canLog[i].id == 0) continue;
    JsonObject f = arr.add<JsonObject>();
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

void handlePostState() {
  touchWifiActivity();
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"no body\"}");
    return;
  }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", "{\"error\":\"bad json\"}");
    return;
  }

  uint8_t prevMode = state.mode;

  if (doc["presetIdx"].is<int>()) {
    state.mode = 1;
    applyPreset((uint8_t)max(0, (int)doc["presetIdx"]), false);
  }
  if (doc["mode"].is<int>())         state.mode = clampU8(doc["mode"], 0, 1);
  if (doc["anim"].is<int>()) {
    int a = doc["anim"];
    state.anim = (a == 2 || a == 3) ? (uint8_t)a : 0;
  }
  if (doc["r1"].is<int>())           state.r1 = clampU8(doc["r1"]);
  if (doc["g1"].is<int>())           state.g1 = clampU8(doc["g1"]);
  if (doc["b1"].is<int>())           state.b1 = clampU8(doc["b1"]);
  if (doc["w1"].is<int>())           state.w1 = clampU8(doc["w1"]);
  if (doc["r2"].is<int>())           state.r2 = clampU8(doc["r2"]);
  if (doc["g2"].is<int>())           state.g2 = clampU8(doc["g2"]);
  if (doc["b2"].is<int>())           state.b2 = clampU8(doc["b2"]);
  if (doc["w2"].is<int>())           state.w2 = clampU8(doc["w2"]);
  if (doc["masterBright"].is<int>()) state.masterBright = clampU8(doc["masterBright"]);
  if (doc["waterfallLvl"].is<int>()) state.waterfallLvl = clampU8(doc["waterfallLvl"], 0, 100);
  if (doc["frontDoorLvl"].is<int>()) state.frontDoorLvl = clampU8(doc["frontDoorLvl"], 0, 100);
  if (doc["rearDoorLvl"].is<int>())  state.rearDoorLvl = clampU8(doc["rearDoorLvl"], 0, 100);
  if (doc["handlePct"].is<int>())    state.handlePct = clampU8(doc["handlePct"], 0, 100);
  if (doc["waveSpeed"].is<int>())    state.waveSpeed = clampU8(doc["waveSpeed"], 1, 100);
  if (doc["waveDepth"].is<int>())    state.waveDepth = clampU8(doc["waveDepth"], 0, 100);
  if (doc["phaseStep"].is<int>())    state.phaseStep = clampU8(doc["phaseStep"]);
  if (doc["ovR"].is<int>())          state.ovR = clampU8(doc["ovR"]);
  if (doc["ovG"].is<int>())          state.ovG = clampU8(doc["ovG"]);
  if (doc["ovB"].is<int>())          state.ovB = clampU8(doc["ovB"]);
  if (doc["ovW"].is<int>())          state.ovW = clampU8(doc["ovW"]);

  if (state.mode != prevMode) {
    triggerWelcomeSweep(millis());
  } else {
    queueSyncBurst(2, 120);
  }

  if (doc["save"] | false) {
    saveStateNow();
  }
  handleGetState();
}

void serveIndex() {
  if (LittleFS.exists("/index.html")) {
    File f = LittleFS.open("/index.html", "r");
    if (f) {
      server.streamFile(f, "text/html");
      f.close();
      return;
    }
  }
  server.send(200, "text/html",
    "<!DOCTYPE html><html><body style='font-family:sans-serif;background:#111;color:#fff;padding:2rem'>"
    "<h2>MB Ambient — Setup & Updates</h2>"
    "<form method='POST' action='/update' enctype='multipart/form-data'>"
    "<input type='file' name='update' accept='.html,.json,.bin' required><br><br>"
    "<button type='submit' style='padding:10px 20px'>Upload File</button>"
    "</form></body></html>");
}

void setupWebServer() {
  server.on("/", HTTP_GET, serveIndex);
  server.onNotFound(serveIndex);

  server.on("/api/state", HTTP_GET, handleGetState);
  server.on("/api/state", HTTP_POST, handlePostState);
  server.on("/api/presets", HTTP_GET, handleGetPresets);
  server.on("/api/can-log", HTTP_GET, handleGetCanLog);

  server.on("/api/wifi-close", HTTP_POST, []() {
    touchWifiActivity();
    saveStateNow();
    queueSyncBurst(2, 100);
    server.send(200, "application/json", "{\"ok\":true}");
    delay(180);
    stopWifiTuner();
  });

  server.on("/update", HTTP_POST, []() {
    touchWifiActivity();
    if (uploadIsFirmware) {
      if (uploadOk) {
        prefs.begin("mb-ambient", false);
        prefs.putBool("otaGrace", true);
        prefs.end();
        server.send(200, "application/json", "{\"ok\":true,\"reboot\":true}");
        delay(250);
        ESP.restart();
      } else {
        server.send(500, "application/json", "{\"ok\":false,\"error\":\"ota_failed\"}");
      }
    } else {
      loadPresetsFromFS();
      server.send(200, "application/json", uploadOk ? "{\"ok\":true,\"reboot\":false}" : "{\"ok\":false}");
    }
  }, []() {
    touchWifiActivity();
    HTTPUpload &upload = server.upload();
    if (upload.status == UPLOAD_FILE_START) {
      uploadOk = false;
      String fname = upload.filename;
      fname.toLowerCase();
      if (fname.endsWith(".bin")) {
        uploadIsFirmware = true;
        uploadOk = Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH);
      } else {
        uploadIsFirmware = false;
        String path = fname.endsWith(".json") ? "/presets.json" : "/index.html";
        uploadFile = LittleFS.open(path, "w");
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
      else if (uploadFile) { uploadFile.close(); }
    }
  });
}

// ============================================================================
// 8. ADAPTIVE OEM PWM SAMPLER & COMAND DIAL LOGIC
// ============================================================================
float readPwmDuty(uint8_t pin) {
  uint32_t start = micros();
  uint32_t sumMv = 0, samples = 0;
  while ((micros() - start) < PWM_SAMPLE_WINDOW_US) {
    sumMv += analogReadMilliVolts(pin);
    samples++;
  }
  if (samples == 0) return 0.0f;
  float avgMv = (float)sumMv / samples;
  if (avgMv < 150.0f) return 0.0f;
  return constrain((avgMv - 150.0f) / 2850.0f, 0.0f, 1.0f);
}

void updatePwmCache(unsigned long now) {
  unsigned long interval = (state.mode == 0) ? PWM_POLL_OEM_MS : PWM_POLL_CUSTOM_MS;
  if (lastPwmPollMs != 0 && !timeReached(now, lastPwmPollMs + interval)) return;
  lastPwmPollMs = now;

  cachedBlueDuty  = readPwmDuty(PIN_BLUE_SENSE);
  cachedAmberDuty = readPwmDuty(PIN_AMBER_SENSE);
  cachedOemDimmer = max(cachedBlueDuty, cachedAmberDuty);

  if (cachedOemDimmer < 0.03f) {
    cachedOemCode = 0;
  } else if (cachedBlueDuty > 0.08f && cachedAmberDuty > 0.08f) {
    cachedOemCode = 3;
  } else if (cachedAmberDuty >= cachedBlueDuty) {
    cachedOemCode = 1;
  } else {
    cachedOemCode = 2;
  }
}

// Dial steps are counted per direction. Clockwise (ring forward) counts toward
// unlock, anticlockwise toward lock. In custom mode each step also cycles presets,
// and the step that completes the sequence does not.
void handleComandWheel(uint8_t code, unsigned long now) {
  static uint8_t stableCode = 0;
  static uint8_t candidateCode = 0;
  static unsigned long candidateSinceMs = 0;
  static int8_t stepCount = 0;
  static unsigned long sequenceStartMs = 0;

  if (code == 0) {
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
  if ((now - candidateSinceMs) < 120) return;

  if (stableCode == 0) {
    stableCode = candidateCode;
    return;
  }
  if (candidateCode == stableCode) return;

  int ringDelta = ((int)candidateCode - (int)stableCode + 3) % 3;
  int8_t dir = (ringDelta == 1) ? 1 : -1;
  stableCode = candidateCode;

  if (state.mode == 0) {
    if (dir < 0) {                       // anticlockwise does nothing in stealth
      stepCount = 0;
      return;
    }
  } else if (welcomeActive) {
    return;                              // ignore the dial during the champagne sweep
  }

  bool newSeq = (stepCount == 0) ||
                ((now - sequenceStartMs) > COMAND_WINDOW_MS) ||
                ((stepCount > 0) != (dir > 0));
  if (newSeq) {
    stepCount = 0;
    sequenceStartMs = now;
  }
  stepCount += dir;

  if (state.mode == 0) {
    if (stepCount >= COMAND_STEPS_TOGGLE) {
      stepCount = 0;
      state.mode = 1;
      startWifiTuner();
      triggerWelcomeSweep(now);
      saveStateNow();
    }
  } else {
    if (stepCount <= -COMAND_STEPS_TOGGLE) {
      stepCount = 0;
      state.mode = 0;
      stopWifiTuner();
      triggerWelcomeSweep(now);
      saveStateNow();
    } else if (presetCount > 0) {
      uint8_t nextIdx = (dir > 0)
        ? (activePresetIdx + 1) % presetCount
        : (activePresetIdx + presetCount - 1) % presetCount;
      applyPreset(nextIdx, true);
      queueSyncBurst(2, 110);
    }
  }
}

// ============================================================================
// 9. SETUP & LOOP
// ============================================================================
void setup() {
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  LittleFS.begin(true);
  loadPresetsFromFS();
  loadState();
  if (activePresetIdx >= presetCount) activePresetIdx = 0;

  strip.begin();
  strip.clear();
  strip.show();

  WiFi.mode(WIFI_AP_STA);
  WiFi.setSleep(false);
  if (esp_now_init() == ESP_OK) {
    ensureBroadcastPeer(WIFI_CHANNEL);
  }

  initCanListenOnly();
  setupWebServer();

  prefs.begin("mb-ambient", false);
  bool otaGrace = prefs.getBool("otaGrace", false);
  if (otaGrace) prefs.putBool("otaGrace", false);
  prefs.end();

  if (otaGrace) {
    startWifiTuner(60000);
  } else {
    stopWifiTuner();
  }

  queueSyncBurst(3, 95);
  bootMs = millis();
  updatePwmCache(bootMs);
}

void loop() {
  unsigned long now = millis();
  pollCanBus();

  float bootElapsed = (float)(now - bootMs);
  float bootFade = 1.0f;
  if (bootElapsed < SOFT_START_MS) {
    float s = sinf((bootElapsed / SOFT_START_MS) * (PI * 0.5f));
    bootFade = s * s;
  }

  if (wifiTunerActive && webServerRunning) {
    dnsServer.processNextRequest();
    server.handleClient();

    if ((wifiAutoCloseMs > 0 && timeReached(now, wifiAutoCloseMs)) ||
        timeReached(now, lastWifiActivityMs + WIFI_IDLE_TIMEOUT_MS)) {
      stopWifiTuner();
    }
  }

  if (pendingNvsSave && timeReached(now, lastSaveRequestMs + NVS_SAVE_DEBOUNCE_MS)) {
    saveStateNow();
  }

  // Event end: one trailing packet with EV_NONE goes out via the burst
  if (welcomeActive && timeReached(now, welcomeStartMs + WELCOME_DURATION_MS)) {
    welcomeActive = false;
    queueSyncBurst(2, 90);
  }
  if (pulseActive && timeReached(now, pulseStartMs + PULSE_DURATION_MS)) {
    pulseActive = false;
    queueSyncBurst(2, 90);
  }

  bool eventActive = welcomeActive || pulseActive;
  if (eventActive && timeReached(now, lastSyncMs + EVENT_SYNC_MS)) {
    broadcastSync();
  }

  updatePwmCache(now);
  handleComandWheel(cachedOemCode, now);

  serviceSyncBurst(now);
  if (burstRemaining == 0 && timeReached(now, lastSyncMs + SYNC_HEARTBEAT_MS)) {
    broadcastSync();
  }

  // Footwell door-ajar blend (custom mode only; doorMask is zeroed in stealth)
  const uint8_t fwMask[4] = {MASK_DOOR_FL, MASK_DOOR_FR, MASK_DOOR_RL, MASK_DOOR_RR};
  for (int i = 0; i < 4; i++) {
    bool open = (state.mode == 1) && (state.doorMask & fwMask[i]);
    footBlend[i] += open ? AJAR_BLEND_STEP : -AJAR_BLEND_STEP;
    footBlend[i] = constrain(footBlend[i], 0.0f, 1.0f);
  }

  if (cachedOemDimmer < 0.03f && !eventActive) {
    strip.clear();
    strip.show();
    delay(20);
    return;
  }

  float bright = state.masterBright / 255.0f;
  float dimmer = max(cachedOemDimmer, EVENT_MIN_DIM);

  // Event colour for the whole console, if one is running
  bool evt = false;
  float er = 0, eg = 0, eb = 0, ew = 0;
  if (pulseActive) {
    float t = (float)(now - pulseStartMs);
    float env = (t < PULSE_DURATION_MS) ? sinf((t / (float)PULSE_DURATION_MS) * PI) : 0.0f;
    float s = bright * dimmer * env * bootFade;
    er = pulseR * s; eg = pulseG * s; eb = pulseB * s; ew = pulseW * s;
    evt = true;
  } else if (welcomeActive) {
    float env = calcBreathEnv((float)(now - welcomeStartMs), 0.0f);
    float s = bright * dimmer * env * bootFade;
    er = UNLOCK_R * s; eg = UNLOCK_G * s; eb = UNLOCK_B * s; ew = UNLOCK_W * s;
    evt = true;
  }

  for (int i = 0; i < MASTER_LEDS; i++) {
    float r, g, b, w;

    if (evt) {
      r = er; g = eg; b = eb; w = ew;
    } else if (state.mode == 0) {
      oemColour(cachedOemCode, cachedOemDimmer * bootFade, r, g, b, w);
    } else {
      float zoneLvl = (i < 2) ? state.frontDoorLvl / 100.0f
                    : (i < PX_FRAME_START) ? state.rearDoorLvl / 100.0f
                    : state.waterfallLvl / 100.0f;
      float phaseRad = i * (state.phaseStep / 255.0f) * PI;
      float driftRad = (i == PX_FW_RL || i == PX_FW_RR) ? PI * 0.5f : 0.0f;
      computeAnim(state, phaseRad, driftRad, now, r, g, b, w);
      float s = bright * zoneLvl * dimmer * bootFade;
      r *= s; g *= s; b *= s; w *= s;
    }

    // Footwell goes to the courtesy colour (white) when its door is open
    if (i < 4) {
      float bl = footBlend[i];
      r = r * (1.0f - bl) + state.ovR * bl;
      g = g * (1.0f - bl) + state.ovG * bl;
      b = b * (1.0f - bl) + state.ovB * bl;
      w = w * (1.0f - bl) + state.ovW * bl;
    }

    strip.setPixelColor(i, strip.Color(toU8(r), toU8(g), toU8(b), toU8(w)));
  }

  strip.show();
  delay(12);
}
