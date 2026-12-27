#include <WiFi.h>
#include <WebServer.h>
#include <esp_now.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <Preferences.h>
#include <Adafruit_NeoPixel.h>
#include "driver/twai.h"

#define PIN_BLUE   2
#define PIN_AMBER  3
#define PIN_LED    4
#define CAN_TX     GPIO_NUM_5
#define CAN_RX     GPIO_NUM_6
#define NUM_LEDS   82  // Pixels 0-1: Waterfall (Zone 1), Pixels 2-81: Under-Dash (Zone 0)

// --- CAPTURED W205 CAN B IDs (Verify with can_sniffer.ino) ---
#define CAN_ID_DOORS      0x236
#define CAN_ID_GEAR       0x240
#define CAN_ID_COMAND_BTN 0x1E5

#define BLE_SERVICE_UUID "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define BLE_CHAR_UUID    "beb5483e-36e1-4688-b7f5-ea07361b26a8"

Adafruit_NeoPixel strip(NUM_LEDS, PIN_LED, NEO_GRB + NEO_KHZ800);
WebServer server(80);
Preferences prefs;

struct __attribute__((packed)) SyncPacket {
  uint8_t mode;          // 0 = OEM Follow, 1 = Custom Mode
  uint8_t anim;          // 0 = Static, 1 = Welcome Cascade, 2 = Wave, 3 = Two-Tone Drift
  uint8_t r1, g1, b1;    // Primary Color (Default Deep Crimson: 255, 0, 2)
  uint8_t r2, g2, b2;    // Secondary Drift Color (Warm Ruby: 180, 0, 18)
  uint8_t dashLvl;       // Zone 0: Under-Dash Accent
  uint8_t waterfallLvl;  // Zone 1: Centre Waterfall
  uint8_t frontDoorLvl;  // Zone 2: Front Doors
  uint8_t rearDoorLvl;   // Zone 3: Rear Doors
  uint8_t handlePct;     // Handle bowl % relative to door contour (0-100)
  uint8_t waveSpeed;     // Cycle speed (1-50)
  uint8_t waveDepth;     // Modulation depth % (0-50)
  uint8_t phaseStep;     // Spatial phase offset x10 (0-25 -> 0.0 to 2.5 rad)
  uint8_t doorAjarMask;  // Bit 0=FL, 1=FR, 2=RL, 3=RR
  uint8_t reverseDim;    // 1 = In Reverse (Dims cabin to 15%)
  uint32_t syncEpoch;
};

SyncPacket state = {0, 2, 255, 0, 2, 180, 0, 18, 28, 150, 140, 135, 45, 10, 12, 6, 0, 0, 0};
uint8_t broadcastAddr[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

bool wifiActive = false;
int lastComandColor = -1, flipCount = 0;
unsigned long firstFlipTime = 0, btnHoldStart = 0;

void broadcastState(bool saveFlash = false) {
  state.syncEpoch = millis();
  esp_now_send(broadcastAddr, (uint8_t *)&state, sizeof(SyncPacket));
  if (saveFlash) prefs.putBytes("poc3", &state, sizeof(SyncPacket));
}

class BleCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pChar) {
    String val = pChar->getValue().c_str();
    int r, g, b;
    if (sscanf(val.c_str(), "%d,%d,%d", &r, &g, &b) == 3) {
      state.r1 = constrain(r, 0, 255);
      state.g1 = constrain(g, 0, 255);
      state.b1 = constrain(b, 0, 255);
      state.mode = 1;
      broadcastState(false);
    }
  }
};

void handleRoot() {
  String h = "<html><head><meta name='viewport' content='width=device-width,initial-scale=1'></head>"
             "<body style='font-family:sans-serif;background:#121212;color:#eee;padding:16px'>"
             "<h3>W205 POC Ambient Lab</h3><form action='/set'>"
             "<b>Color A (Primary):</b> R<input type='number' name='r1' value='"+String(state.r1)+"' style='width:55px'> "
             "G<input type='number' name='g1' value='"+String(state.g1)+"' style='width:55px'> "
             "B<input type='number' name='b1' value='"+String(state.b1)+"' style='width:55px'><br><br>"
             "<b>Color B (Drift Target):</b> R<input type='number' name='r2' value='"+String(state.r2)+"' style='width:55px'> "
             "G<input type='number' name='g2' value='"+String(state.g2)+"' style='width:55px'> "
             "B<input type='number' name='b2' value='"+String(state.b2)+"' style='width:55px'><br><br>"
             "<b>Zone Brightness Caps:</b><br>"
             "Under-Dash: <input type='range' name='z0' min='0' max='160' value='"+String(state.dashLvl)+"'><br>"
             "Waterfall: <input type='range' name='z1' min='0' max='255' value='"+String(state.waterfallLvl)+"'><br>"
             "Front Doors: <input type='range' name='z2' min='0' max='255' value='"+String(state.frontDoorLvl)+"'><br>"
             "Rear Doors: <input type='range' name='z3' min='0' max='255' value='"+String(state.rearDoorLvl)+"'><br>"
             "Handle Bowls %: <input type='range' name='hp' min='0' max='100' value='"+String(state.handlePct)+"'><br><br>"
             "<b>Animation Mode:</b> <select name='anim'>"
             "<option value='0'"+String(state.anim==0?" selected":"")+">0: Static Glow</option>"
             "<option value='1'"+String(state.anim==1?" selected":"")+">1: Welcome Cascade</option>"
             "<option value='2'"+String(state.anim==2?" selected":"")+">2: Front-to-Back Wave</option>"
             "<option value='3'"+String(state.anim==3?" selected":"")+">3: Two-Tone Spatial Drift</option></select><br><br>"
             "Speed: <input type='range' name='spd' min='1' max='50' value='"+String(state.waveSpeed)+"'><br>"
             "Depth %: <input type='range' name='dep' min='0' max='50' value='"+String(state.waveDepth)+"'><br>"
             "Phase Lag: <input type='range' name='phs' min='0' max='25' value='"+String(state.phaseStep)+"'><br><br>"
             "<button name='save' value='0' style='padding:10px'>Preview Live</button> "
             "<button name='save' value='1' style='padding:10px;background:#900;color:#fff;border:none'>Save & Close Wi-Fi</button>"
             "</form></body></html>";
  server.send(200, "text/html", h);
}

void handleSet() {
  if (server.hasArg("r1")) state.r1 = server.arg("r1").toInt();
  if (server.hasArg("g1")) state.g1 = server.arg("g1").toInt();
  if (server.hasArg("b1")) state.b1 = server.arg("b1").toInt();
  if (server.hasArg("r2")) state.r2 = server.arg("r2").toInt();
  if (server.hasArg("g2")) state.g2 = server.arg("g2").toInt();
  if (server.hasArg("b2")) state.b2 = server.arg("b2").toInt();
  if (server.hasArg("z0")) state.dashLvl      = server.arg("z0").toInt();
  if (server.hasArg("z1")) state.waterfallLvl = server.arg("z1").toInt();
  if (server.hasArg("z2")) state.frontDoorLvl = server.arg("z2").toInt();
  if (server.hasArg("z3")) state.rearDoorLvl  = server.arg("z3").toInt();
  if (server.hasArg("hp")) state.handlePct    = server.arg("hp").toInt();
  if (server.hasArg("anim")) state.anim       = server.arg("anim").toInt();
  if (server.hasArg("spd")) state.waveSpeed   = server.arg("spd").toInt();
  if (server.hasArg("dep")) state.waveDepth   = server.arg("dep").toInt();
  if (server.hasArg("phs")) state.phaseStep   = server.arg("phs").toInt();
  state.mode = 1;
  bool commit = (server.arg("save") == "1");
  broadcastState(commit);
  if (commit) {
    server.send(200, "text/plain", "Saved to flash & synced! Closing hotspot...");
    delay(800);
    WiFi.softAPdisconnect(true);
    wifiActive = false;
  } else {
    server.sendHeader("Location", "/");
    server.send(303);
  }
}

void pollCanBus() {
  twai_message_t msg;
  bool changed = false;
  while (twai_receive(&msg, 0) == ESP_OK) {
    if (msg.identifier == CAN_ID_DOORS) {
      uint8_t newMask = msg.data[1] & 0x0F;
      if (newMask != state.doorAjarMask) { state.doorAjarMask = newMask; changed = true; }
    } else if (msg.identifier == CAN_ID_GEAR) {
      uint8_t isRev = (msg.data[0] == 0x02) ? 1 : 0;
      if (isRev != state.reverseDim) { state.reverseDim = isRev; changed = true; }
    } else if (msg.identifier == CAN_ID_COMAND_BTN) {
      bool backPressed = (msg.data[2] & 0x04);
      if (backPressed && btnHoldStart == 0) btnHoldStart = millis();
      else if (!backPressed) btnHoldStart = 0;
      else if (backPressed && millis() - btnHoldStart > 2000) {
        state.mode = !state.mode;
        btnHoldStart = millis() + 10000;
        changed = true;
      }
    }
  }
  if (changed) broadcastState(false);
}

float readPwmDuty(int pin) {
  unsigned long h = pulseIn(pin, HIGH, 12000);
  unsigned long l = pulseIn(pin, LOW, 12000);
  if (h + l == 0) return digitalRead(pin) ? 1.0f : 0.0f;
  return (float)h / (float)(h + l);
}

void setup() {
  pinMode(PIN_BLUE, INPUT);
  pinMode(PIN_AMBER, INPUT);
  strip.begin();
  strip.show();

  prefs.begin("w205", false);
  prefs.getBytes("poc3", &state, sizeof(SyncPacket));
  state.doorAjarMask = 0; state.reverseDim = 0;

  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(CAN_TX, CAN_RX, TWAI_MODE_LISTEN_ONLY);
  twai_timing_config_t t  = TWAI_TIMING_CONFIG_125KBITS();
  twai_filter_config_t f  = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  if (twai_driver_install(&g, &t, &f) == ESP_OK) twai_start();

  WiFi.mode(WIFI_STA);
  esp_now_init();
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, broadcastAddr, 6);
  esp_now_add_peer(&peer);
  broadcastState(false);

  BLEDevice::init("W205-Ambient-BLE");
  BLEServer *pServer = BLEDevice::createServer();
  BLEService *pService = pServer->createService(BLE_SERVICE_UUID);
  BLECharacteristic *pChar = pService->createCharacteristic(BLE_CHAR_UUID, BLECharacteristic::PROPERTY_WRITE);
  pChar->setCallbacks(new BleCallbacks());
  pService->start();
  BLEDevice::getAdvertising()->start();
}

void renderZone(int startLed, int endLed, int zoneIdx, uint8_t zoneLvl, float masterDim) {
  float revMult = state.reverseDim ? 0.15f : 1.0f;
  float phaseOffset = zoneIdx * (state.phaseStep / 10.0f);
  float t = (millis() - state.syncEpoch) / 1000.0f;
  float wave = 0.5f + 0.5f * sin(t * (state.waveSpeed / 10.0f) - phaseOffset);

  float r = state.r1, g = state.g1, b = state.b1, mult = 1.0f;
  if (state.anim == 1) mult = constrain((t - zoneIdx * 0.35f) / 1.0f, 0.0f, 1.0f);
  else if (state.anim == 2) mult = (1.0f - (state.waveDepth / 100.0f)) + ((state.waveDepth / 100.0f) * wave);
  else if (state.anim == 3) {
    r = state.r1 + (state.r2 - state.r1) * wave;
    g = state.g1 + (state.g2 - state.g1) * wave;
    b = state.b1 + (state.b2 - state.b1) * wave;
  }

  float scale = masterDim * revMult * mult * (zoneLvl / 255.0f);
  for (int i = startLed; i < endLed; i++) strip.setPixelColor(i, strip.Color(r * scale, g * scale, b * scale));
}

void loop() {
  if (wifiActive) server.handleClient();
  pollCanBus();

  float bluePwm  = readPwmDuty(PIN_BLUE);
  float amberPwm = readPwmDuty(PIN_AMBER);
  int curColor = (bluePwm > 0.15f && amberPwm > 0.15f) ? 3 : (bluePwm > 0.15f ? 1 : (amberPwm > 0.15f ? 2 : 0));

  if (curColor != 0 && curColor != lastComandColor && lastComandColor != -1) {
    flipCount = (millis() - firstFlipTime > 5000) ? 1 : flipCount + 1;
    if (flipCount == 1) firstFlipTime = millis();
    if (flipCount == 3) { state.mode = !state.mode; broadcastState(true); }
    else if (flipCount >= 5 && !wifiActive) {
      WiFi.mode(WIFI_AP_STA);
      WiFi.softAP("W205-POC-Tuner");
      server.on("/", handleRoot);
      server.on("/set", handleSet);
      server.begin();
      wifiActive = true;
      flipCount = 0;
    }
  }
  if (curColor != 0) lastComandColor = curColor;

  float masterDim = (curColor == 3) ? min(1.0f, bluePwm + amberPwm) : max(bluePwm, amberPwm);
  if (state.mode == 0) {
    uint8_t r = (curColor==3)?255:(curColor==1?40:255);
    uint8_t g = (curColor==3)?210:(curColor==1?170:95);
    uint8_t b = (curColor==3)?160:(curColor==1?255:0);
    if (curColor == 0) r = g = b = 0;
    for (int i = 0; i < 2; i++) strip.setPixelColor(i, strip.Color(r, g, b));
    for (int i = 2; i < NUM_LEDS; i++) strip.setPixelColor(i, strip.Color(r*0.2f, g*0.2f, b*0.2f));
  } else {
    renderZone(0, 2, 1, state.waterfallLvl, masterDim);
    renderZone(2, NUM_LEDS, 0, state.dashLvl, masterDim);
  }
  strip.show();
  delay(20);
}
