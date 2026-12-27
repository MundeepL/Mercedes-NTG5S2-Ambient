#include <WiFi.h>
#include <esp_now.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <Update.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <Adafruit_NeoPixel.h>

// ============================================================================
// 1. HARDWARE & LED CONFIG
// ============================================================================
#define LED_PIN           4
#define PIN_BLUE_SENSE    2
#define PIN_AMBER_SENSE   3

#define WATERFALL_LEDS    2   // Indices 0..1: Left/Right waterfall light pipes
#define CONSOLE_LEDS      2   // Indices 2..3: Cupholder / centre cubby
#define TOTAL_LEDS        (WATERFALL_LEDS + CONSOLE_LEDS)

#define SERVICE_UUID      "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHAR_UUID         "beb5483e-36e1-4688-b7f5-ea07361b26a8"

// Door bitmasks for doorMask (also usable later by CAN B door-open handlers)
#define MASK_DOOR_FL      0x01
#define MASK_DOOR_FR      0x02
#define MASK_DOOR_RL      0x04
#define MASK_DOOR_RR      0x08

Adafruit_NeoPixel strip(TOTAL_LEDS, LED_PIN, NEO_GRBW + NEO_KHZ800);
WebServer server(80);
Preferences prefs;

// ============================================================================
// 2. SHARED ESP-NOW SYNC PACKET (25 Bytes — Matches slaves.ino exactly)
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
  uint8_t  doorMask;      // Bitmask: 0x01=FL, 0x02=FR, 0x04=RL, 0x08=RR
  uint8_t  ovR, ovG, ovB, ovW; // Per-door override RGBW colour
};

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

// Soft unlock green breath tracking (~3.4s total across cabin)
bool unlockWaveActive = false;
unsigned long unlockWaveStartMs = 0;
uint8_t savedCustomAnim = 0;

// ============================================================================
// 3. NVS PERSISTENCE & ESP-NOW BROADCAST
// ============================================================================
void saveState() {
  SyncPacket toSave = state;
  if (toSave.anim == 4) toSave.anim = savedCustomAnim;
  toSave.doorMask = 0x00; // Never persist transient door-open overrides to flash

  prefs.begin("mb-ambient", false);
  prefs.putBytes("cfg", &toSave, sizeof(SyncPacket));
  prefs.end();
}

void loadState() {
  prefs.begin("mb-ambient", true);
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
// 4. BLE CALLBACK (Accepts "R,G,B,W" or legacy "R,G,B")
// ============================================================================
class ColorBleCallback : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pChar) override {
    String val = pChar->getValue().c_str();
    int r = 0, g = 0, b = 0, w = -1;
    int parsed = sscanf(val.c_str(), "%d,%d,%d,%d", &r, &g, &b, &w);
    if (parsed >= 3) {
      state.r1 = constrain(r, 0, 255);
      state.g1 = constrain(g, 0, 255);
      state.b1 = constrain(b, 0, 255);
      if (parsed == 4) {
        state.w1 = constrain(w, 0, 255);
      } else {
        uint8_t minVal = min(state.r1, min(state.g1, state.b1));
        state.w1 = minVal;
        state.r1 -= minVal;
        state.g1 -= minVal;
        state.b1 -= minVal;
      }
      state.mode = 1;
      broadcastSync();
      saveState();
    }
  }
};

// ============================================================================
// 5. WI-FI TUNER & OTA WEB SERVER (192.168.4.1)
// ============================================================================
void startWifiTuner(unsigned long autoCloseDurationMs = 0) {
  if (!wifiTunerActive) {
    WiFi.softAP("W205-Ambient-Tuner");
    wifiTunerActive = true;
  }
  wifiAutoCloseMs = (autoCloseDurationMs > 0) ? (millis() + autoCloseDurationMs) : 0;
}

void stopWifiTuner() {
  if (!wifiTunerActive) return;
  WiFi.softAPdisconnect(true);
  wifiTunerActive = false;
  wifiAutoCloseMs = 0;
}

void handleGetState() {
  JsonDocument doc;
  doc["mode"] = state.mode;
  doc["anim"] = (state.anim == 4) ? savedCustomAnim : state.anim;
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

  if (doc["mode"].is<int>())         state.mode = doc["mode"];
  if (doc["anim"].is<int>())         state.anim = doc["anim"];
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
    saveState();
  }
  handleGetState();
}

void setupWebServer() {
  server.on("/", HTTP_GET, []() {
    if (LittleFS.exists("/index.html")) {
      File f = LittleFS.open("/index.html", "r");
      server.streamFile(f, "text/html");
      f.close();
    } else {
      server.send(200, "text/html",
        "<body style='font-family:sans-serif;background:#111;color:#fff;padding:2rem'>"
        "<h3>No index.html uploaded yet.</h3><a href='/upload' style='color:#4ade80'>Go to OTA Uploader</a></body>");
    }
  });

  server.on("/upload", HTTP_GET, []() {
    server.send(200, "text/html",
      "<!DOCTYPE html><html><body style='font-family:sans-serif;background:#111;color:#fff;padding:2rem'>"
      "<h2>W205 Ambient — OTA Update</h2>"
      "<p>Upload <b>index.html</b> (UI) or <b>master.ino.bin</b> (Firmware):</p>"
      "<form method='POST' action='/update' enctype='multipart/form-data'>"
      "<input type='file' name='update' accept='.html,.bin' required><br><br>"
      "<button type='submit' style='padding:10px 20px;font-size:1rem'>Upload & Reboot</button>"
      "</form></body></html>");
  });

  server.on("/api/state", HTTP_GET, handleGetState);
  server.on("/api/state", HTTP_POST, handlePostState);
  server.on("/api/wifi-close", HTTP_POST, []() {
    saveState();
    server.send(200, "application/json", "{\"ok\":true}");
    delay(150);
    stopWifiTuner();
  });

  server.on("/update", HTTP_POST, []() {
    bool ok = !Update.hasError();
    if (ok) {
      prefs.begin("mb-ambient", false);
      prefs.putBool("otaGrace", true);
      prefs.end();
    }
    server.send(200, "text/plain", ok ? "Upload OK - Rebooting..." : "Upload FAILED");
    delay(250);
    ESP.restart();
  }, []() {
    HTTPUpload &upload = server.upload();
    if (upload.status == UPLOAD_FILE_START) {
      int cmd = upload.filename.endsWith(".bin") ? U_FLASH : U_SPIFFS;
      Update.begin(UPDATE_SIZE_UNKNOWN, cmd);
    } else if (upload.status == UPLOAD_FILE_WRITE) {
      Update.write(upload.buf, upload.currentSize);
    } else if (upload.status == UPLOAD_FILE_END) {
      Update.end(true);
    }
  });

  server.begin();
}

// ============================================================================
// 6. OEM PWM SAMPLER & DIRECTIONAL 6-STEP SCROLL TRIGGER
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

// Ring order: 1 = Solar (Amber) -> 2 = Polar (Blue) -> 3 = Neutral (White) -> 1
// 6 steps forward within 5s  -> Custom RGBW + Soft Green Breath Wave + Web UI ON
// 6 steps backward within 5s -> Stealth OEM Mode + Web UI OFF
void checkDirectionalScrollTrigger(uint8_t oemColourCode) {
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

    // 6 STEPS FORWARD -> Activate Custom Mode + Soft Green Breath Wave + Web UI
    if (stepCount >= 6) {
      stepCount = 0;
      savedCustomAnim = (state.anim == 4) ? 0 : state.anim;
      state.mode = 1;
      state.anim = 4;
      unlockWaveActive = true;
      unlockWaveStartMs = now;

      startWifiTuner();
      saveState();
      broadcastSync();
    }
    // 6 STEPS BACKWARD -> Return to Stealth OEM Mode + Deactivate Web UI
    else if (stepCount <= -6) {
      stepCount = 0;
      unlockWaveActive = false;
      state.mode = 0;
      state.anim = savedCustomAnim;

      stopWifiTuner();
      saveState();
      broadcastSync();
    }
  }
}

void setup() {
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  LittleFS.begin(true);
  loadState(); // Starts up in previous saved state (Stealth OEM or Custom RGBW)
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

  BLEDevice::init("MB-Ambient-BLE");
  BLEServer *pServer = BLEDevice::createServer();
  BLEService *pService = pServer->createService(SERVICE_UUID);
  BLECharacteristic *pChar = pService->createCharacteristic(
    CHAR_UUID,
    BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR
  );
  pChar->setCallbacks(new ColorBleCallback());
  pService->start();
  BLEDevice::getAdvertising()->start();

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
    server.handleClient();
    if (wifiAutoCloseMs > 0 && millis() > wifiAutoCloseMs) {
      stopWifiTuner();
    }
  }

  // End the ~3.4s soft green breath wave and resume previous custom state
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
  checkDirectionalScrollTrigger(oemCode);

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
