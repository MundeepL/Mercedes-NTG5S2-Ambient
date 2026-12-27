#include <WiFi.h>
#include <esp_now.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <Update.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <Adafruit_NeoPixel.h>

// ============================================================================
// 1. HARDWARE, NETWORK & LED CONFIG
// ============================================================================
#define LED_PIN           4
#define PIN_BLUE_SENSE    2
#define PIN_AMBER_SENSE   3

#define AP_SSID           "MB Ambient"
#define MDNS_HOSTNAME     "mb-ambient"

#define WATERFALL_LEDS    2
#define CONSOLE_LEDS      2
#define TOTAL_LEDS        (WATERFALL_LEDS + CONSOLE_LEDS)

#define MAX_PRESETS       96

Adafruit_NeoPixel strip(TOTAL_LEDS, LED_PIN, NEO_GRBW + NEO_KHZ800);
WebServer server(80);
DNSServer dnsServer;
Preferences prefs;

// ============================================================================
// 2. SHARED ESP-NOW SYNC PACKET & PRESET TABLE
// ============================================================================
struct __attribute__((packed)) SyncPacket {
  uint8_t  magic;
  uint8_t  mode;          // 0 = OEM Follow (Stealth), 1 = Custom RGBW
  uint8_t  anim;          // 0 = Static, 1 = Welcome, 2 = Wave, 3 = Drift, 4 = Soft Green Unlock Breath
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
  0, 0, 0, 255,
  0, 90, 255, 180,
  200, 100, 100, 100, 100, 75,
  30, 40, 64,
  0x00,
  0, 0, 0, 255
};

uint8_t broadcastAddr[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
bool wifiTunerActive = false;
unsigned long wifiAutoCloseMs = 0;
unsigned long lastSyncMs = 0;
unsigned long lastSaveRequestMs = 0;
bool pendingNvsSave = false;

bool unlockWaveActive = false;
unsigned long unlockWaveStartMs = 0;
uint8_t savedCustomAnim = 0;
File uploadFile;
bool uploadIsFirmware = false;

// ============================================================================
// 3. PRESET TABLE LOADER (From /presets.json on LittleFS)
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
  JsonDocument doc;
  if (deserializeJson(doc, f) || !doc["presets"].is<JsonArray>()) {
    f.close();
    loadDefaultPresets();
    return;
  }
  f.close();

  presetCount = 0;
  for (JsonObject item : doc["presets"].as<JsonArray>()) {
    if (presetCount >= MAX_PRESETS) break;
    strlcpy(presets[presetCount].name, item["name"] | "Preset", sizeof(presets[presetCount].name));
    presets[presetCount].r1   = item["r1"]   | 0;
    presets[presetCount].g1   = item["g1"]   | 0;
    presets[presetCount].b1   = item["b1"]   | 0;
    presets[presetCount].w1   = item["w1"]   | 255;
    presets[presetCount].r2   = item["r2"]   | presets[presetCount].r1;
    presets[presetCount].g2   = item["g2"]   | presets[presetCount].g1;
    presets[presetCount].b2   = item["b2"]   | presets[presetCount].b1;
    presets[presetCount].w2   = item["w2"]   | presets[presetCount].w1;
    presets[presetCount].anim = item["anim"] | 0;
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
  savedCustomAnim = p.anim;
  if (scheduleSave) {
    pendingNvsSave = true;
    lastSaveRequestMs = millis();
  }
}

// ============================================================================
// 4. NVS PERSISTENCE & ESP-NOW BROADCAST
// ============================================================================
void saveStateNow() {
  SyncPacket toSave = state;
  if (toSave.anim == 4) toSave.anim = savedCustomAnim;
  toSave.doorMask = 0x00;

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
      if (saved.anim == 4) saved.anim = 0;
      saved.doorMask = 0x00;
      state = saved;
    }
  }
  prefs.end();
}

void broadcastSync() {
  state.magic = 0xA5;
  esp_now_send(broadcastAddr, (uint8_t *)&state, sizeof(SyncPacket));
  lastSyncMs = millis();
}

// ============================================================================
// 5. WI-FI TUNER, UNIFIED OTA UPLOADER & JSON API
// ============================================================================
void startWifiTuner(unsigned long autoCloseDurationMs = 0) {
  if (!wifiTunerActive) {
    WiFi.softAP(AP_SSID);
    dnsServer.start(53, "*", WiFi.softAPIP());
    MDNS.begin(MDNS_HOSTNAME);
    wifiTunerActive = true;
  }
  wifiAutoCloseMs = (autoCloseDurationMs > 0) ? (millis() + autoCloseDurationMs) : 0;
}

void stopWifiTuner() {
  if (!wifiTunerActive) return;
  dnsServer.stop();
  MDNS.end();
  WiFi.softAPdisconnect(true);
  wifiTunerActive = false;
  wifiAutoCloseMs = 0;
}

void handleGetState() {
  JsonDocument doc;
  doc["mode"] = state.mode;
  doc["anim"] = (state.anim == 4) ? savedCustomAnim : state.anim;
  doc["presetIdx"] = activePresetIdx;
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
    server.streamFile(f, "application/json");
    f.close();
    return;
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

void handlePostState() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"no body\"}");
    return;
  }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain"))) {
    server.send(400, "application/json", "{\"error\":\"bad json\"}");
    return;
  }

  if (unlockWaveActive) {
    unlockWaveActive = false;
    state.anim = savedCustomAnim;
  }

  if (doc["presetIdx"].is<int>()) {
    state.mode = 1;
    applyPreset(doc["presetIdx"], false);
  }
  if (doc["mode"].is<int>())         state.mode = doc["mode"];
  if (doc["anim"].is<int>())         { state.anim = doc["anim"]; savedCustomAnim = state.anim; }
  if (doc["r1"].is<int>())           state.r1 = doc["r1"];
  if (doc["g1"].is<int>())           state.g1 = doc["g1"];
  if (doc["b1"].is<int>())           state.b1 = doc["b1"];
  if (doc["w1"].is<int>())           state.w1 = doc["w1"];
  if (doc["r2"].is<int>())           state.r2 = doc["r2"];
  if (doc["g2"].is<int>())           state.g2 = doc["g2"];
  if (doc["b2"].is<int>())           state.b2 = doc["b2"];
  if (doc["w2"].is<int>())           state.w2 = doc["w2"];
  if (doc["masterBright"].is<int>()) state.masterBright = doc["masterBright"];
  if (doc["dashLvl"].is<int>())      state.dashLvl = doc["dashLvl"];
  if (doc["waterfallLvl"].is<int>()) state.waterfallLvl = doc["waterfallLvl"];
  if (doc["frontDoorLvl"].is<int>()) state.frontDoorLvl = doc["frontDoorLvl"];
  if (doc["rearDoorLvl"].is<int>())  state.rearDoorLvl = doc["rearDoorLvl"];
  if (doc["handlePct"].is<int>())    state.handlePct = doc["handlePct"];
  if (doc["waveSpeed"].is<int>())    state.waveSpeed = doc["waveSpeed"];
  if (doc["waveDepth"].is<int>())    state.waveDepth = doc["waveDepth"];
  if (doc["phaseStep"].is<int>())    state.phaseStep = doc["phaseStep"];
  if (doc["doorMask"].is<int>())     state.doorMask = doc["doorMask"];
  if (doc["ovR"].is<int>())          state.ovR = doc["ovR"];
  if (doc["ovG"].is<int>())          state.ovG = doc["ovG"];
  if (doc["ovB"].is<int>())          state.ovB = doc["ovB"];
  if (doc["ovW"].is<int>())          state.ovW = doc["ovW"];

  broadcastSync();
  if (doc["save"] | false) {
    saveStateNow();
  }
  handleGetState();
}

void serveIndex() {
  if (LittleFS.exists("/index.html")) {
    File f = LittleFS.open("/index.html", "r");
    server.streamFile(f, "text/html");
    f.close();
  } else {
    // Fallback unified uploader if index.html hasn't been uploaded yet
    server.send(200, "text/html",
      "<!DOCTYPE html><html><body style='font-family:sans-serif;background:#111;color:#fff;padding:2rem'>"
      "<h2>MB Ambient — Setup & Updates</h2>"
      "<p>Upload <b>index.html</b> (UI), <b>presets.json</b> (Colour Table), or <b>master.ino.bin</b> (Firmware):</p>"
      "<form method='POST' action='/update' enctype='multipart/form-data'>"
      "<input type='file' name='update' accept='.html,.json,.bin' required><br><br>"
      "<button type='submit' style='padding:10px 20px'>Upload File</button>"
      "</form></body></html>");
  }
}

void setupWebServer() {
  server.on("/", HTTP_GET, serveIndex);
  server.onNotFound(serveIndex);

  server.on("/api/state", HTTP_GET, handleGetState);
  server.on("/api/state", HTTP_POST, handlePostState);
  server.on("/api/presets", HTTP_GET, handleGetPresets);

  server.on("/api/wifi-close", HTTP_POST, []() {
    saveStateNow();
    server.send(200, "application/json", "{\"ok\":true}");
    delay(150);
    stopWifiTuner();
  });

  // Unified OTA endpoint: handles .bin (firmware), .html (UI), and .json (colour table)
  server.on("/update", HTTP_POST, []() {
    if (uploadIsFirmware) {
      bool ok = !Update.hasError();
      if (ok) {
        prefs.begin("mb-ambient", false);
        prefs.putBool("otaGrace", true);
        prefs.end();
      }
      server.send(200, "application/json", ok ? "{\"ok\":true,\"reboot\":true}" : "{\"ok\":false}");
      delay(250);
      ESP.restart();
    } else {
      loadPresetsFromFS(); // Immediately reload presets.json if updated
      server.send(200, "application/json", "{\"ok\":true,\"reboot\":false}");
    }
  }, []() {
    HTTPUpload &upload = server.upload();
    if (upload.status == UPLOAD_FILE_START) {
      String fname = upload.filename;
      if (fname.endsWith(".bin")) {
        uploadIsFirmware = true;
        Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH);
      } else {
        uploadIsFirmware = false;
        String path = fname.endsWith(".json") ? "/presets.json" : "/index.html";
        uploadFile = LittleFS.open(path, "w");
      }
    } else if (upload.status == UPLOAD_FILE_WRITE) {
      if (uploadIsFirmware) Update.write(upload.buf, upload.currentSize);
      else if (uploadFile)  uploadFile.write(upload.buf, upload.currentSize);
    } else if (upload.status == UPLOAD_FILE_END) {
      if (uploadIsFirmware) Update.end(true);
      else if (uploadFile)  uploadFile.close();
    }
  });

  server.begin();
}

// ============================================================================
// 6. OEM PWM SAMPLER, STEALTH TRIGGER & PHONE-FREE PRESET CYCLING
// ============================================================================
float readPwmDuty(uint8_t pin) {
  const uint32_t windowUs = 20000;
  uint32_t start = micros();
  uint32_t sumMv = 0, samples = 0;
  while (micros() - start < windowUs) {
    sumMv += analogReadMilliVolts(pin);
    samples++;
  }
  if (samples == 0) return 0.0f;
  float avgMv = (float)sumMv / samples;
  if (avgMv < 150.0f) return 0.0f;
  return constrain((avgMv - 150.0f) / 2850.0f, 0.0f, 1.0f);
}

void handleComandWheel(uint8_t oemColourCode) {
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

  unsigned long now = millis();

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

    if (stepCount == 0 || (now - sequenceStartMs > 5000) || ((stepCount > 0) != (dir > 0))) {
      stepCount = dir;
      sequenceStartMs = now;
    } else {
      stepCount += dir;
    }

    // A. IN STEALTH OEM MODE (mode == 0):
    //    6 rapid steps forward within 5s unlocks Custom Mode + Soft Green Wave + Web UI
    if (state.mode == 0) {
      if (stepCount >= 6) {
        stepCount = 0;
        savedCustomAnim = (state.anim == 4) ? 0 : state.anim;
        state.mode = 1;
        state.anim = 4;
        unlockWaveActive = true;
        unlockWaveStartMs = now;

        startWifiTuner();
        saveStateNow();
        broadcastSync();
      }
    }
    // B. IN CUSTOM MODE (mode == 1):
    //    - 6 rapid steps backward within 5s -> Return to Stealth OEM Mode + close Wi-Fi
    //    - Every single forward/backward click -> Cycle through presets.json without a phone!
    else {
      if (stepCount <= -6) {
        stepCount = 0;
        unlockWaveActive = false;
        state.mode = 0;
        state.anim = savedCustomAnim;

        stopWifiTuner();
        saveStateNow();
        broadcastSync();
      } else if (!unlockWaveActive && presetCount > 0) {
        uint8_t nextIdx = (dir > 0)
          ? (activePresetIdx + 1) % presetCount
          : (activePresetIdx + presetCount - 1) % presetCount;
        applyPreset(nextIdx, true);
        broadcastSync();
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
  savedCustomAnim = state.anim;

  strip.begin();
  strip.clear();
  strip.show();

  WiFi.mode(WIFI_AP_STA);
  if (esp_now_init() == ESP_OK) {
    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, broadcastAddr, 6);
    peer.channel = 0;
    peer.encrypt = false;
    esp_now_add_peer(&peer);
  }

  setupWebServer();

  prefs.begin("mb-ambient", false);
  bool otaGrace = prefs.getBool("otaGrace", false);
  if (otaGrace) {
    prefs.putBool("otaGrace", false);
  }
  prefs.end();
  if (otaGrace) {
    startWifiTuner(60000);
  }

  broadcastSync();
}

void loop() {
  if (wifiTunerActive) {
    dnsServer.processNextRequest();
    server.handleClient();
    if (wifiAutoCloseMs > 0 && millis() > wifiAutoCloseMs) {
      stopWifiTuner();
    }
  }

  // Debounced NVS save (2.5s after user stops scrolling presets on COMAND wheel)
  if (pendingNvsSave && (millis() - lastSaveRequestMs >= 2500)) {
    saveStateNow();
  }

  // End ~3.4s soft green breath wave and resume previous custom state
  if (unlockWaveActive && (millis() - unlockWaveStartMs >= 3400)) {
    unlockWaveActive = false;
    state.anim = savedCustomAnim;
    broadcastSync();
  }

  float blueDuty  = readPwmDuty(PIN_BLUE_SENSE);
  float amberDuty = readPwmDuty(PIN_AMBER_SENSE);
  float oemDimmer = max(blueDuty, amberDuty);

  uint8_t oemCode = 0;
  if (oemDimmer >= 0.03f) {
    if (blueDuty > 0.08f && amberDuty > 0.08f) oemCode = 3;
    else if (amberDuty >= blueDuty) oemCode = 1;
    else oemCode = 2;
  }
  handleComandWheel(oemCode);

  if (millis() - lastSyncMs >= 500) {
    broadcastSync();
  }

  if (oemDimmer < 0.03f) {
    strip.clear();
    strip.show();
    delay(25);
    return;
  }

  uint8_t r = 0, g = 0, b = 0, w = 0;
  if (state.mode == 0) {
    if (oemCode == 3)      { r = 0; g = 0; b = (uint8_t)(25 * oemDimmer); w = (uint8_t)(255 * oemDimmer); }
    else if (oemCode == 1) { r = (uint8_t)(255 * oemDimmer); g = (uint8_t)(85 * oemDimmer); b = 0; w = (uint8_t)(15 * oemDimmer); }
    else                   { r = 0; g = (uint8_t)(135 * oemDimmer); b = (uint8_t)(255 * oemDimmer); w = (uint8_t)(55 * oemDimmer); }
  } else if (unlockWaveActive) {
    float t = (float)(millis() - unlockWaveStartMs);
    float breath = 0.0f;
    if (t < 2400.0f) {
      float s = sinf((t / 2400.0f) * PI);
      breath = s * s * 0.85f;
    }
    float scale = (state.masterBright / 255.0f) * breath * oemDimmer;
    r = 0;
    g = (uint8_t)constrain(255.0f * scale, 0, 255);
    b = (uint8_t)constrain(40.0f * scale, 0, 255);
    w = (uint8_t)constrain(20.0f * scale, 0, 255);
  } else {
    float scale = (state.masterBright / 255.0f) * oemDimmer;
    r = (uint8_t)constrain(state.r1 * scale, 0, 255);
    g = (uint8_t)constrain(state.g1 * scale, 0, 255);
    b = (uint8_t)constrain(state.b1 * scale, 0, 255);
    w = (uint8_t)constrain(state.w1 * scale, 0, 255);
  }

  float wfScale = (state.mode == 0 || unlockWaveActive) ? 1.0f : (state.waterfallLvl / 100.0f);
  for (int i = 0; i < WATERFALL_LEDS; i++) {
    strip.setPixelColor(i, strip.Color(r * wfScale, g * wfScale, b * wfScale, w * wfScale));
  }
  for (int i = WATERFALL_LEDS; i < TOTAL_LEDS; i++) {
    strip.setPixelColor(i, strip.Color(r, g, b, w));
  }

  strip.show();
  delay(16);
}
