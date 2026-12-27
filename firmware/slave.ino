#include <WiFi.h>
#include <esp_now.h>
#include <Adafruit_NeoPixel.h>

// ============================================================================
// 1. UNCOMMENT ONE DOOR POSITION BEFORE FLASHING
// ============================================================================
#define DOOR_FL   // Front Left
// #define DOOR_FR   // Front Right
// #define DOOR_RL   // Rear Left
// #define DOOR_RR   // Rear Right

// ============================================================================
// 2. COMPILE-TIME DOOR VALIDATION & BITMASK MAPPING
// ============================================================================
#if (defined(DOOR_FL) + defined(DOOR_FR) + defined(DOOR_RL) + defined(DOOR_RR)) != 1
  #error "Uncomment EXACTLY ONE door position (DOOR_FL, DOOR_FR, DOOR_RL, or DOOR_RR) before compiling!"
#endif

#if defined(DOOR_FL)
  #define IS_FRONT_DOOR true
  #define THIS_DOOR_BIT 0x01
#elif defined(DOOR_FR)
  #define IS_FRONT_DOOR true
  #define THIS_DOOR_BIT 0x02
#elif defined(DOOR_RL)
  #define IS_FRONT_DOOR false
  #define THIS_DOOR_BIT 0x04
#elif defined(DOOR_RR)
  #define IS_FRONT_DOOR false
  #define THIS_DOOR_BIT 0x08
#endif

// ============================================================================
// 3. DOOR HARDWARE & SK6812 RGBW LED LAYOUT
// ============================================================================
#define LED_PIN         4
#define PIN_BLUE_SENSE  2
#define PIN_AMBER_SENSE 3

#define ZONE1_COUNT     1   // Upper door trim light guide pixel(s)
#define ZONE2_COUNT     2   // Handle recess + lower map pocket pixel(s)
#define TOTAL_LEDS      (ZONE1_COUNT + ZONE2_COUNT)

Adafruit_NeoPixel strip(TOTAL_LEDS, LED_PIN, NEO_GRBW + NEO_KHZ800);

// ============================================================================
// 4. SHARED ESP-NOW SYNC PACKET (25 Bytes — Must match master.ino exactly)
// ============================================================================
struct __attribute__((packed)) SyncPacket {
  uint8_t  magic;         // 0xA5 validation byte
  uint8_t  mode;          // 0 = OEM Follow (Stealth), 1 = Custom RGBW
  uint8_t  anim;          // 0 = Static, 1 = Welcome, 2 = Wave, 3 = Drift, 4 = Soft Green Unlock Breath
  uint8_t  r1, g1, b1, w1;
  uint8_t  r2, g2, b2, w2;
  uint8_t  masterBright;  // 0..255 overall brightness
  uint8_t  dashLvl;       // 0..100 %
  uint8_t  waterfallLvl;  // 0..100 %
  uint8_t  frontDoorLvl;  // 0..100 %
  uint8_t  rearDoorLvl;   // 0..100 %
  uint8_t  handlePct;     // 0..100 % relative to door trim level
  uint8_t  waveSpeed;     // 1..100
  uint8_t  waveDepth;     // 0..100 %
  uint8_t  phaseStep;     // 0..255 front-to-rear offset
  uint8_t  doorMask;      // Bitmask: 0x01=FL, 0x02=FR, 0x04=RL, 0x08=RR (1 = override active)
  uint8_t  ovR, ovG, ovB, ovW; // Override colour (e.g. door-open courtesy white or warning pulse)
};

volatile SyncPacket currentState = {
  0xA5, 0, 0,
  0, 0, 0, 255,
  0, 90, 255, 180,
  200, 100, 100, 100, 100, 75,
  30, 40, 64,
  0x00,
  0, 0, 0, 255
};

volatile unsigned long lastPacketMs = 0;
unsigned long bootMs = 0;
unsigned long unlockWaveStartMs = 0;
uint8_t lastAnimSeen = 0;
float overrideBlend = 0.0f; // Smooth 0.0 -> 1.0 fade for per-door courtesy override

// ============================================================================
// 5. ESP-NOW RECEIVE CALLBACK (Compatible with ESP32 Core 2.x & 3.x)
// ============================================================================
#if ESP_IDF_VERSION_MAJOR >= 5
void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
#else
void onDataRecv(const uint8_t *mac, const uint8_t *data, int len) {
#endif
  if (len == sizeof(SyncPacket) && data[0] == 0xA5) {
    memcpy((void *)&currentState, data, sizeof(SyncPacket));
    lastPacketMs = millis();
  }
}

// ============================================================================
// 6. OEM PWM DUTY CYCLE SAMPLER
// ============================================================================
float readPwmDuty(uint8_t pin) {
  const uint32_t windowUs = 20000;
  uint32_t start = micros();
  uint32_t sumMv = 0;
  uint32_t samples = 0;

  while (micros() - start < windowUs) {
    sumMv += analogReadMilliVolts(pin);
    samples++;
  }
  if (samples == 0) return 0.0f;

  float avgMv = (float)sumMv / samples;
  if (avgMv < 150.0f) return 0.0f;
  float duty = (avgMv - 150.0f) / 2850.0f;
  return constrain(duty, 0.0f, 1.0f);
}

void computeOemRgbw(float blueDuty, float amberDuty, uint8_t &r, uint8_t &g, uint8_t &b, uint8_t &w) {
  float peak = max(blueDuty, amberDuty);
  if (peak < 0.03f) {
    r = g = b = w = 0;
    return;
  }

  if (blueDuty > 0.08f && amberDuty > 0.08f) {
    r = 0;
    g = 0;
    b = (uint8_t)(25.0f * peak);
    w = (uint8_t)(255.0f * peak);
  } else if (amberDuty >= blueDuty) {
    r = (uint8_t)(255.0f * peak);
    g = (uint8_t)(85.0f * peak);
    b = 0;
    w = (uint8_t)(15.0f * peak);
  } else {
    r = 0;
    g = (uint8_t)(135.0f * peak);
    b = (uint8_t)(255.0f * peak);
    w = (uint8_t)(55.0f * peak);
  }
}

void setup() {
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  strip.begin();
  strip.clear();
  strip.show();

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();

  if (esp_now_init() == ESP_OK) {
    esp_now_register_recv_cb(onDataRecv);
  }
  bootMs = millis();
}

void loop() {
  SyncPacket cfg;
  noInterrupts();
  memcpy(&cfg, (const void *)&currentState, sizeof(SyncPacket));
  interrupts();

  // Latch start time when master triggers Soft Unlock Green Breath (anim == 4)
  if (cfg.anim == 4 && lastAnimSeen != 4) {
    unlockWaveStartMs = millis();
  }
  lastAnimSeen = cfg.anim;

  // Smooth fade-in / fade-out when this specific door is targeted by doorMask
  bool thisDoorTargeted = (cfg.doorMask & THIS_DOOR_BIT) != 0;
  if (thisDoorTargeted) {
    overrideBlend = min(1.0f, overrideBlend + 0.06f); // ~260 ms smooth fade in
  } else {
    overrideBlend = max(0.0f, overrideBlend - 0.05f); // ~320 ms smooth fade out
  }

  float blueDuty  = readPwmDuty(PIN_BLUE_SENSE);
  float amberDuty = readPwmDuty(PIN_AMBER_SENSE);
  float oemDimmer = max(blueDuty, amberDuty);

  // Shut LEDs off when Door Control Module cuts power (unless door courtesy override is active)
  if (oemDimmer < 0.03f && overrideBlend <= 0.01f) {
    strip.clear();
    strip.show();
    delay(25);
    return;
  }

  uint8_t r = 0, g = 0, b = 0, w = 0;
  bool isFront = IS_FRONT_DOOR;
  float doorScale = (isFront ? cfg.frontDoorLvl : cfg.rearDoorLvl) / 100.0f;

  // Base ambient layer (OEM Follow or Custom RGBW)
  if (cfg.mode == 0 || (millis() - lastPacketMs > 10000 && lastPacketMs != 0)) {
    computeOemRgbw(blueDuty, amberDuty, r, g, b, w);
    doorScale = 1.0f;
  } else if (cfg.anim == 4) {
    // Soft ~3.4s Emerald Green Breath: Console (0ms) -> Front Doors (450ms) -> Rear Doors (900ms)
    float delayMs = isFront ? 450.0f : 900.0f;
    float breathDurationMs = 2400.0f;
    float t = (float)(millis() - unlockWaveStartMs) - delayMs;
    float breath = 0.0f;

    if (t > 0.0f && t < breathDurationMs) {
      float s = sinf((t / breathDurationMs) * PI);
      breath = s * s * 0.85f;
    }

    float scale = (cfg.masterBright / 255.0f) * doorScale * breath * oemDimmer;
    r = 0;
    g = (uint8_t)constrain(255.0f * scale, 0, 255);
    b = (uint8_t)constrain(40.0f * scale, 0, 255);
    w = (uint8_t)constrain(20.0f * scale, 0, 255);
  } else {
    float mix = 0.0f;
    float waveMod = 1.0f;
    uint32_t now = millis();

    if (cfg.anim == 1) { // Welcome Cascade
      float elapsed = (now - bootMs) / 1000.0f;
      float delaySec = isFront ? 0.0f : 0.35f;
      waveMod = constrain((elapsed - delaySec) / 1.2f, 0.0f, 1.0f);
    } else if (cfg.anim == 2) { // Front-to-Back Wave
      float phase = isFront ? 0.0f : (cfg.phaseStep / 255.0f) * TWO_PI;
      float freq = 0.2f + (cfg.waveSpeed / 100.0f) * 2.5f;
      float s = 0.5f * (1.0f + sinf((now / 1000.0f) * freq * TWO_PI - phase));
      float depth = cfg.waveDepth / 100.0f;
      waveMod = 1.0f - depth * (1.0f - s);
    } else if (cfg.anim == 3) { // Two-Tone Spatial Drift
      float phase = isFront ? 0.0f : PI * 0.5f;
      mix = 0.5f * (1.0f + sinf((now / 4000.0f) * TWO_PI + phase));
    }

    float scale = (cfg.masterBright / 255.0f) * doorScale * waveMod * oemDimmer;
    r = (uint8_t)constrain(((1.0f - mix) * cfg.r1 + mix * cfg.r2) * scale, 0, 255);
    g = (uint8_t)constrain(((1.0f - mix) * cfg.g1 + mix * cfg.g2) * scale, 0, 255);
    b = (uint8_t)constrain(((1.0f - mix) * cfg.b1 + mix * cfg.b2) * scale, 0, 255);
    w = (uint8_t)constrain(((1.0f - mix) * cfg.w1 + mix * cfg.w2) * scale, 0, 255);
  }

  // Blend in per-door courtesy / event override (bypasses OEM dimmer so door-open lights up brightly)
  if (overrideBlend > 0.0f) {
    r = (uint8_t)((1.0f - overrideBlend) * r + overrideBlend * cfg.ovR);
    g = (uint8_t)((1.0f - overrideBlend) * g + overrideBlend * cfg.ovG);
    b = (uint8_t)((1.0f - overrideBlend) * b + overrideBlend * cfg.ovB);
    w = (uint8_t)((1.0f - overrideBlend) * w + overrideBlend * cfg.ovW);
  }

  // Zone 1: Upper Door Trim Light Guide
  for (int i = 0; i < ZONE1_COUNT; i++) {
    strip.setPixelColor(i, strip.Color(r, g, b, w));
  }

  // Zone 2: Handle Recess & Map Pocket (full brightness during door-open override, handlePct otherwise)
  float z2 = (1.0f - overrideBlend) * (cfg.handlePct / 100.0f) + overrideBlend * 1.0f;
  for (int i = ZONE1_COUNT; i < TOTAL_LEDS; i++) {
    strip.setPixelColor(i, strip.Color(
      (uint8_t)(r * z2),
      (uint8_t)(g * z2),
      (uint8_t)(b * z2),
      (uint8_t)(w * z2)
    ));
  }

  strip.show();
  delay(16); // ~60 FPS
}
