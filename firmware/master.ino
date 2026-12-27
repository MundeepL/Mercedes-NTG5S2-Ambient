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

Adafruit_NeoPixel strip(TOTAL_LEDS, LED_PIN, NEO_GRBW + NEO_KHZ800);
WebServer server(80);
Preferences prefs;

// ============================================================================
// 2. SHARED ESP-NOW SYNC PACKET
// ============================================================================
struct __attribute__((packed)) SyncPacket {
  uint8_t  magic;
  uint8_t  mode;          // 0 = OEM Follow, 1 = Custom RGBW
  uint8_t  anim;          // 0 = Static, 1 = Welcome, 2 = Wave, 3 = Drift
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
};

SyncPacket state = {
  0xA5, 0, 0,
  0, 0, 0, 255,
  0, 90, 255, 180,
  200, 100, 100, 100, 100, 75,
  30, 40, 64
};

uint8_t broadcastAddr[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
bool wifiTunerActive = false;
unsigned long lastSyncMs = 0;
unsigned long bootMs = 0;

// ============================================================================
// 3. NVS PERSISTENCE & ESP-NOW BROADCAST
// ============================================================================
void saveState() {
  prefs.begin("mb-ambient", false);
  prefs.putBytes("cfg", &state, sizeof(SyncPacket));
  prefs.end();
}

void loadState() {
  prefs.begin("mb-ambient", true);
  if (prefs.getBytesLength("cfg") == sizeof(SyncPacket)) {
    SyncPacket saved;
    prefs.getBytes("cfg", &saved, sizeof(SyncPacket));
    if (saved.magic == 0xA5) state = saved;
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
        // Auto-extract white channel from legacy 3-byte RGB writes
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
// 5. WI-FI TUNER & JSON API (192.168.4.1)
// ============================================================================
void startWifiTuner() {
  if (wifiTunerActive) return;
  WiFi.softAP("W205-Ambient-Tuner");
  wifiTunerActive = true;
}

void stopWifiTuner() {
  if (!wifiTunerActive) return;
  WiFi.softAPdisconnect(true);
  wifiTunerActive = false;
}

void handleGetState() {
  JsonDocument doc;
  doc["mode"] = state.mode;
  doc["anim"] = state.anim;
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
      server.send(200, "text/plain", "Upload index.html to LittleFS or POST /api/state");
    }
  });

  server.on("/api/state", HTTP_GET, handleGetState);
  server.on("/api/state", HTTP_POST, handlePostState);
  server.on("/api/wifi-close", HTTP_POST, []() {
    saveState();
    server.send(200, "application/json", "{\"ok\":true}");
    delay(150);
    stopWifiTuner();
  });

  // OTA endpoint so index.html can be updated without removing centre console trim
  server.on("/update", HTTP_POST, []() {
    server.send(200, "text/plain", Update.hasError() ? "FAIL" : "OK");
    delay(200);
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
// 6. OEM PWM SAMPLER & COMAND SCROLL-WHEEL TRIGGER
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

// Detects 3 rapid OEM colour flips within 4s to toggle Wi-Fi Tuner AP
void checkScrollTrigger(uint8_t oemColourCode) {
  static uint8_t lastCode = 255;
  static uint8_t flipCount = 0;
  static unsigned long firstFlipMs = 0;

  if (oemColourCode == 0 || oemColourCode == lastCode) return;
  lastCode = oemColourCode;

  unsigned long now = millis();
  if (flipCount == 0 || (now - firstFlipMs > 4000)) {
    flipCount = 1;
    firstFlipMs = now;
  } else {
    flipCount++;
    if (flipCount >= 3) {
      flipCount = 0;
      if (wifiTunerActive) stopWifiTuner();
      else startWifiTuner();
    }
  }
}

void setup() {
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  LittleFS.begin(true);
  loadState();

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
  broadcastSync();
  bootMs = millis();
}

void loop() {
  if (wifiTunerActive) {
    server.handleClient();
  }

  float blueDuty  = readPwmDuty(PIN_BLUE_SENSE);
  float amberDuty = readPwmDuty(PIN_AMBER_SENSE);
  float oemDimmer = max(blueDuty, amberDuty);

  // Classify OEM colour: 0=Off, 1=Amber(Solar), 2=Blue(Polar), 3=White(Neutral)
  uint8_t oemCode = 0;
  if (oemDimmer >= 0.03f) {
    if (blueDuty > 0.08f && amberDuty > 0.08f) oemCode = 3;
    else if (amberDuty >= blueDuty) oemCode = 1;
    else oemCode = 2;
  }
  checkScrollTrigger(oemCode);

  // Periodic heartbeat broadcast every 500 ms so late-waking doors sync instantly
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
  } else {
    float scale = (state.masterBright / 255.0f) * oemDimmer;
    r = (uint8_t)constrain(state.r1 * scale, 0, 255);
    g = (uint8_t)constrain(state.g1 * scale, 0, 255);
    b = (uint8_t)constrain(state.b1 * scale, 0, 255);
    w = (uint8_t)constrain(state.w1 * scale, 0, 255);
  }

  float wfScale = (state.mode == 0) ? 1.0f : (state.waterfallLvl / 100.0f);
  for (int i = 0; i < WATERFALL_LEDS; i++) {
    strip.setPixelColor(i, strip.Color(r * wfScale, g * wfScale, b * wfScale, w * wfScale));
  }
  for (int i = WATERFALL_LEDS; i < TOTAL_LEDS; i++) {
    strip.setPixelColor(i, strip.Color(r, g, b, w));
  }

  strip.show();
  delay(16);
}
