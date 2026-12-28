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
#define MDNS_HOSTNAME              "mb-ambient"

#define WATERFALL_LEDS             2
#define CONSOLE_LEDS               2
#define TOTAL_LEDS                 (WATERFALL_LEDS + CONSOLE_LEDS)
#define MAX_PRESETS                96

#define MASK_DOOR_FL               0x01
#define MASK_DOOR_FR               0x02
#define MASK_DOOR_RL               0x04
#define MASK_DOOR_RR               0x08

#define UNLOCK_R                   255
#define UNLOCK_G                   140
#define UNLOCK_B                   15
#define UNLOCK_W                   160
#define WELCOME_DURATION_MS        3200UL

Adafruit_NeoPixel strip(TOTAL_LEDS, LED_PIN, NEO_GRBW + NEO_KHZ800);
WebServer server(80);
DNSServer dnsServer;
Preferences prefs;

// ============================================================================
// 2. SHARED ESP-NOW SYNC PACKET & PRESET TABLE (25 BYTES, PACKED)
// ============================================================================
struct __attribute__((packed)) SyncPacket {
  uint8_t  magic;          // 0xA5
  uint8_t  mode;           // 0 = OEM Follow (Stealth), 1 = Custom RGBW
  uint8_t  anim;           // 0 = Static, 1 = Welcome (one-shot), 2 = Wave, 3 = Drift
  uint8_t  r1, g1, b1, w1;
  uint8_t  r2, g2, b2, w2;
  uint8_t  masterBright;
  uint8_t  dashLvl;
  uint8_t  waterfallLvl;
  uint8_t  frontDoorLvl;
  uint8_t  rearDoorLvl;
  uint8_t  handlePct;
  uint8_t  waveSpeed;
  uint8_t  waveDepth;
  uint8_t  phaseStep;
  uint8_t  doorMask;
  uint8_t  ovR, ovG, ovB, ovW;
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
  0xA5, 0, 0,
  0, 145, 255, 35,
  0, 229, 255, 0,
  200, 100, 100, 100, 100, 75,
  30, 40, 64,
  0x00,
  0, 0, 0, 255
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

// Cached OEM PWM readings for adaptive polling
float cachedBlueDuty = 0.0f;
float cachedAmberDuty = 0.0f;
float cachedOemDimmer = 0.0f;
uint8_t cachedOemCode = 0;

// One-shot Welcome sweep on entering Custom mode
bool welcomeActive = false;
unsigned long welcomeStartMs = 0;
float welcomeConsoleEnv = 0.0f;

// One-shot CAN drive-mode pulse
bool canReady = false;
bool canPulseActive = false;
unsigned long canPulseStartMs = 0;
uint8_t pulseR = 0, pulseG = 0, pulseB = 0, pulseW = 0;
uint8_t lastDriveModeByte = 0xFF;

struct CanLogEntry {
  uint32_t id;
  uint8_t  dlc;
  uint8_t  data[8];
  uint32_t ageMs;
};
#define CAN_LOG_SIZE 16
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

// ============================================================================
// 3. LOCAL ENVELOPE HELPERS
// ============================================================================
float calcBreathEnv(float elapsedMs, float delayMs) {
  float t = elapsedMs - delayMs;
  if (t <= 0.0f || t >= 2200.0f) return 0.0f;
  float s = sinf((t / 2200.0f) * PI);
  return s * s * 0.85f;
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
    strlcpy(presets[presetCount].name, item["name"] | "Preset", sizeof(presets[presetCount].name));
    presets[presetCount].r1   = clampU8(item["r1"]   | 0);
    presets[presetCount].g1   = clampU8(item["g1"]   | 0);
    presets[presetCount].b1   = clampU8(item["b1"]   | 0);
    presets[presetCount].w1   = clampU8(item["w1"]   | 255);
    presets[presetCount].r2   = clampU8(item["r2"]   | presets[presetCount].r1);
    presets[presetCount].g2   = clampU8(item["g2"]   | presets[presetCount].g1);
    presets[presetCount].b2   = clampU8(item["b2"]   | presets[presetCount].b1);
    presets[presetCount].w2   = clampU8(item["w2"]   | presets[presetCount].w1);
    presets[presetCount].anim = clampU8(item["anim"] | 0, 0, 3);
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
// 5. NVS PERSISTENCE & CHANNEL-LOCKED ESP-NOW SYNC
// ============================================================================
void saveStateNow() {
  SyncPacket toSave = state;
  toSave.magic = 0xA5;
  toSave.doorMask = 0x00;
  if (toSave.anim == 1) toSave.anim = 0; // Never persist one-shot Welcome as steady anim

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
    if (saved.magic == 0xA5) {
      saved.doorMask = 0x00;
      if (saved.anim == 1) saved.anim = 0;
      state = saved;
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

void broadcastSync() {
  unsigned long now = millis();
  SyncPacket pkt = state;
  pkt.magic = 0xA5;

  // Send one-shot Welcome (anim=1) only during the initial burst so slaves
  // trigger their local sweep once without streaming frames.
  if (welcomeActive) {
    float elapsed = (float)(now - welcomeStartMs);
    welcomeConsoleEnv = calcBreathEnv(elapsed, 0.0f);
    pkt.mode = 1;
    pkt.anim = 1;
    pkt.r1 = UNLOCK_R; pkt.g1 = UNLOCK_G; pkt.b1 = UNLOCK_B; pkt.w1 = UNLOCK_W;
  } else if (pkt.anim == 1) {
    pkt.anim = 0;
  }

  if (canPulseActive) {
    float t = (float)(now - canPulseStartMs);
    float env = (t < 2200.0f) ? sinf((t / 2200.0f) * PI) : 0.0f;
    pkt.mode = 1;
    pkt.anim = 0;
    pkt.r1 = (uint8_t)(pulseR * env);
    pkt.g1 = (uint8_t)(pulseG * env);
    pkt.b1 = (uint8_t)(pulseB * env);
    pkt.w1 = (uint8_t)(pulseW * env);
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
  canPulseActive = false;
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
  canPulseActive = true;
  canPulseStartMs = millis();
  queueSyncBurst(3, 85);
}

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
        if (!firstSeen) {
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
    WiFi.softAP(AP_SSID, nullptr, WIFI_CHANNEL);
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
  doc["dashLvl"]      = state.dashLvl;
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
  canPulseActive = false;

  if (doc["presetIdx"].is<int>()) {
    state.mode = 1;
    applyPreset((uint8_t)max(0, (int)doc["presetIdx"]), false);
  }
  if (doc["mode"].is<int>())         state.mode = clampU8(doc["mode"], 0, 1);
  if (doc["anim"].is<int>())         state.anim = clampU8(doc["anim"], 0, 3);
  if (doc["r1"].is<int>())           state.r1 = clampU8(doc["r1"]);
  if (doc["g1"].is<int>())           state.g1 = clampU8(doc["g1"]);
  if (doc["b1"].is<int>())           state.b1 = clampU8(doc["b1"]);
  if (doc["w1"].is<int>())           state.w1 = clampU8(doc["w1"]);
  if (doc["r2"].is<int>())           state.r2 = clampU8(doc["r2"]);
  if (doc["g2"].is<int>())           state.g2 = clampU8(doc["g2"]);
  if (doc["b2"].is<int>())           state.b2 = clampU8(doc["b2"]);
  if (doc["w2"].is<int>())           state.w2 = clampU8(doc["w2"]);
  if (doc["masterBright"].is<int>()) state.masterBright = clampU8(doc["masterBright"]);
  if (doc["dashLvl"].is<int>())      state.dashLvl = clampU8(doc["dashLvl"], 0, 100);
  if (doc["waterfallLvl"].is<int>()) state.waterfallLvl = clampU8(doc["waterfallLvl"], 0, 100);
  if (doc["frontDoorLvl"].is<int>()) state.frontDoorLvl = clampU8(doc["frontDoorLvl"], 0, 100);
  if (doc["rearDoorLvl"].is<int>())  state.rearDoorLvl = clampU8(doc["rearDoorLvl"], 0, 100);
  if (doc["handlePct"].is<int>())    state.handlePct = clampU8(doc["handlePct"], 0, 100);
  if (doc["waveSpeed"].is<int>())    state.waveSpeed = clampU8(doc["waveSpeed"], 1, 100);
  if (doc["waveDepth"].is<int>())    state.waveDepth = clampU8(doc["waveDepth"], 0, 100);
  if (doc["phaseStep"].is<int>())    state.phaseStep = clampU8(doc["phaseStep"]);
  if (doc["doorMask"].is<int>())     state.doorMask = clampU8(doc["doorMask"], 0, 0x0F);
  if (doc["ovR"].is<int>())          state.ovR = clampU8(doc["ovR"]);
  if (doc["ovG"].is<int>())          state.ovG = clampU8(doc["ovG"]);
  if (doc["ovB"].is<int>())          state.ovB = clampU8(doc["ovB"]);
  if (doc["ovW"].is<int>())          state.ovW = clampU8(doc["ovW"]);

  if (prevMode == 0 && state.mode == 1) {
    triggerWelcomeSweep(millis());
  } else {
    if (state.mode == 0) welcomeActive = false;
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
// 8. ADAPTIVE OEM PWM SAMPLER, STEALTH TRIGGER & PRESET CYCLING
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

void handleComandWheel(uint8_t oemColourCode, unsigned long now) {
  static uint8_t stableCode = 0;
  static uint8_t candidateCode = 0;
  static unsigned long candidateSinceMs = 0;
  static int8_t stepCount = 0;
  static unsigned long sequenceStartMs = 0;

  if (oemColourCode == 0) {
    stableCode = 0;
    candidateCode = 0;
    stepCount = 0;
    return;
  }

  if (oemColourCode != candidateCode) {
    candidateCode = oemColourCode;
    candidateSinceMs = now;
    return;
  }
  if ((now - candidateSinceMs) < 120) return;

  if (stableCode == 0) {
    stableCode = candidateCode;
    return;
  }

  if (candidateCode != stableCode) {
    uint8_t ringDelta = (candidateCode - stableCode + 3) % 3;
    int8_t dir = (ringDelta == 1) ? 1 : -1;
    stableCode = candidateCode;

    if (stepCount == 0 || (now - sequenceStartMs > 6000) || ((stepCount > 0) != (dir > 0))) {
      stepCount = dir;
      sequenceStartMs = now;
    } else {
      stepCount += dir;
    }

    if (state.mode == 0) {
      if (stepCount >= 6) {
        stepCount = 0;
        state.mode = 1;
        startWifiTuner();
        saveStateNow();
        triggerWelcomeSweep(now);
      }
    } else {
      if (stepCount <= -6) {
        stepCount = 0;
        welcomeActive = false;
        state.mode = 0;
        stopWifiTuner();
        saveStateNow();
        queueSyncBurst(3, 90);
      } else if (!welcomeActive && presetCount > 0) {
        uint8_t nextIdx = (dir > 0)
          ? (activePresetIdx + 1) % presetCount
          : (activePresetIdx + presetCount - 1) % presetCount;
        applyPreset(nextIdx, true);
        queueSyncBurst(2, 110);
      }
    }
  }
}

void setup() {
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  LittleFS.begin(true);
  loadPresetsFromFS();
  loadState();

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

  if (welcomeActive && timeReached(now, welcomeStartMs + WELCOME_DURATION_MS)) {
    welcomeActive = false;
    queueSyncBurst(2, 90);
  }

  if (canPulseActive) {
    if (timeReached(now, canPulseStartMs + 2200)) {
      canPulseActive = false;
      queueSyncBurst(2, 90);
    } else if (timeReached(now, lastSyncMs + 50UL)) {
      broadcastSync();
    }
  }

  updatePwmCache(now);
  handleComandWheel(cachedOemCode, now);

  serviceSyncBurst(now);
  if (burstRemaining == 0 && timeReached(now, lastSyncMs + SYNC_HEARTBEAT_MS)) {
    broadcastSync();
  }

  if (cachedOemDimmer < 0.03f && !canPulseActive && !welcomeActive) {
    strip.clear();
    strip.show();
    delay(20);
    return;
  }

  uint8_t r = 0, g = 0, b = 0, w = 0;
  float dimmer = max(cachedOemDimmer, 0.25f);

  if (canPulseActive) {
    float t = (float)(now - canPulseStartMs);
    float env = (t < 2200.0f) ? sinf((t / 2200.0f) * PI) : 0.0f;
    float scale = (state.masterBright / 255.0f) * env * dimmer * bootFade;
    r = clampU8((int)(pulseR * scale));
    g = clampU8((int)(pulseG * scale));
    b = clampU8((int)(pulseB * scale));
    w = clampU8((int)(pulseW * scale));
  } else if (welcomeActive) {
    float scale = (state.masterBright / 255.0f) * welcomeConsoleEnv * dimmer * bootFade;
    r = clampU8((int)(UNLOCK_R * scale));
    g = clampU8((int)(UNLOCK_G * scale));
    b = clampU8((int)(UNLOCK_B * scale));
    w = clampU8((int)(UNLOCK_W * scale));
  } else if (state.mode == 0) {
    float oemFade = cachedOemDimmer * bootFade;
    if (cachedOemCode == 3)      { r = 0; g = 0; b = clampU8((int)(25 * oemFade)); w = clampU8((int)(255 * oemFade)); }
    else if (cachedOemCode == 1) { r = clampU8((int)(255 * oemFade)); g = clampU8((int)(85 * oemFade)); b = 0; w = clampU8((int)(15 * oemFade)); }
    else                         { r = 0; g = clampU8((int)(135 * oemFade)); b = clampU8((int)(255 * oemFade)); w = clampU8((int)(55 * oemFade)); }
  } else {
    float scale = (state.masterBright / 255.0f) * dimmer * bootFade;
    r = clampU8((int)(state.r1 * scale));
    g = clampU8((int)(state.g1 * scale));
    b = clampU8((int)(state.b1 * scale));
    w = clampU8((int)(state.w1 * scale));
  }

  float wfScale = (state.mode == 0 || welcomeActive || canPulseActive) ? 1.0f : (state.waterfallLvl / 100.0f);
  for (int i = 0; i < WATERFALL_LEDS; i++) {
    strip.setPixelColor(i, strip.Color(clampU8((int)(r * wfScale)), clampU8((int)(g * wfScale)), clampU8((int)(b * wfScale)), clampU8((int)(w * wfScale))));
  }
  for (int i = WATERFALL_LEDS; i < TOTAL_LEDS; i++) {
    strip.setPixelColor(i, strip.Color(r, g, b, w));
  }

  strip.show();
  delay(12);
}
