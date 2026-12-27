#include <WiFi.h>
#include <esp_now.h>
#include <Preferences.h>
#include <Adafruit_NeoPixel.h>

#define PIN_BLUE   2
#define PIN_AMBER  3
#define PIN_LED    4
#define NUM_LEDS   2
#define DOOR_INDEX 0  // Set per door before flashing: 0=FL, 1=FR, 2=RL, 3=RR

Adafruit_NeoPixel strip(NUM_LEDS, PIN_LED, NEO_GRB + NEO_KHZ800);
Preferences prefs;

struct __attribute__((packed)) SyncPacket {
  uint8_t mode, anim;
  uint8_t r1, g1, b1, r2, g2, b2;
  uint8_t dashLvl, waterfallLvl, frontDoorLvl, rearDoorLvl, handlePct;
  uint8_t waveSpeed, waveDepth, phaseStep;
  uint8_t doorAjarMask, reverseDim;
  uint32_t syncEpoch;
};

SyncPacket state = {0, 2, 255, 0, 2, 180, 0, 18, 28, 150, 140, 135, 45, 10, 12, 6, 0, 0, 0};

void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len == sizeof(SyncPacket)) {
    memcpy(&state, data, sizeof(SyncPacket));
    prefs.putBytes("poc3", &state, sizeof(SyncPacket));
  }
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

  WiFi.mode(WIFI_STA);
  esp_now_init();
  esp_now_register_recv_cb(onDataRecv);
}

void loop() {
  float bluePwm  = readPwmDuty(PIN_BLUE);
  float amberPwm = readPwmDuty(PIN_AMBER);
  float masterDim = (bluePwm > 0.15f && amberPwm > 0.15f) ? min(1.0f, bluePwm + amberPwm) : max(bluePwm, amberPwm);

  // Courtesy warm-white highlight when this specific door opens
  if (state.doorAjarMask & (1 << DOOR_INDEX)) {
    strip.setPixelColor(0, strip.Color(255, 220, 180));
    strip.setPixelColor(1, strip.Color(255, 220, 180));
    strip.show();
    delay(20);
    return;
  }

  if (state.mode == 0) {
    uint8_t r = (bluePwm>0.15f && amberPwm>0.15f)?255:(bluePwm>0.15f?40:255);
    uint8_t g = (bluePwm>0.15f && amberPwm>0.15f)?210:(bluePwm>0.15f?170:95);
    uint8_t b = (bluePwm>0.15f && amberPwm>0.15f)?160:(bluePwm>0.15f?255:0);
    if (bluePwm <= 0.15f && amberPwm <= 0.15f) r = g = b = 0;
    strip.setPixelColor(0, strip.Color(r, g, b));
    strip.setPixelColor(1, strip.Color(r * 0.5f, g * 0.5f, b * 0.5f));
  } else {
    int zoneIdx = (DOOR_INDEX < 2) ? 2 : 3;
    uint8_t doorLvl = (DOOR_INDEX < 2) ? state.frontDoorLvl : state.rearDoorLvl;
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

    float stripScale  = masterDim * revMult * mult * (doorLvl / 255.0f);
    float handleScale = stripScale * (state.handlePct / 100.0f);

    strip.setPixelColor(0, strip.Color(r * stripScale,  g * stripScale,  b * stripScale));
    strip.setPixelColor(1, strip.Color(r * handleScale, g * handleScale, b * handleScale));
  }
  strip.show();
  delay(20);
}
