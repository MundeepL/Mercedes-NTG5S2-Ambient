#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Adafruit_NeoPixel.h>

// ============================================================================
// 1. DOOR SELECTION — UNCOMMENT ONE LINE PER SLAVE
// ============================================================================
#define DOOR_FL
// #define DOOR_FR
// #define DOOR_RL
// #define DOOR_RR

#if defined(DOOR_FL)
  #define DOOR_POS_INDEX         0
  #define DOOR_MASK_BIT          0x01
  #define IS_REAR_DOOR           0
#elif defined(DOOR_FR)
  #define DOOR_POS_INDEX         1
  #define DOOR_MASK_BIT          0x02
  #define IS_REAR_DOOR           0
#elif defined(DOOR_RL)
  #define DOOR_POS_INDEX         2
  #define DOOR_MASK_BIT          0x04
  #define IS_REAR_DOOR           1
#elif defined(DOOR_RR)
  #define DOOR_POS_INDEX         3
  #define DOOR_MASK_BIT          0x08
  #define IS_REAR_DOOR           1
#else
  #error "Uncomment one door define: DOOR_FL, DOOR_FR, DOOR_RL, or DOOR_RR"
#endif

// ============================================================================
// 2. HARDWARE & TIMING CONFIG
// ============================================================================
#define LED_PIN                  4
#define PIN_BLUE_SENSE           2
#define PIN_AMBER_SENSE          3

#define BOWL_LEDS                6
#define TRIM_LEDS                18
#define HANDLE_POCKET_LEDS       6
#define TOTAL_LEDS               (BOWL_LEDS + TRIM_LEDS + HANDLE_POCKET_LEDS)

#define WIFI_CHANNEL             1
#define OEM_FALLBACK_MS          10000UL
#define PWM_POLL_MS              120UL
#define PWM_SAMPLE_WINDOW_US     5000UL
#define WELCOME_DURATION_MS      3200UL

#define WELCOME_R                255
#define WELCOME_G                140
#define WELCOME_B                15
#define WELCOME_W                160

Adafruit_NeoPixel strip(TOTAL_LEDS, LED_PIN, NEO_GRBW + NEO_KHZ800);

// ============================================================================
// 3. SHARED ESP-NOW SYNC PACKET (MUST MATCH MASTER)
// ============================================================================
struct __attribute__((packed)) SyncPacket {
  uint8_t  magic;          // 0xA5
  uint8_t  mode;           // 0 = OEM Follow, 1 = Custom RGBW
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

volatile bool packetReady = false;
SyncPacket latestPacket;
SyncPacket cfg = {
  0xA5, 0, 0,
  0, 145, 255, 35,
  0, 229, 255, 0,
  200, 100, 100, 100, 100, 75,
  30, 40, 64,
  0x00,
  0, 0, 0, 255
};

unsigned long lastPacketMs = 0;
unsigned long lastPwmPollMs = 0;
float cachedBlueDuty = 0.0f;
float cachedAmberDuty = 0.0f;
float cachedOemDimmer = 0.0f;
uint8_t cachedOemCode = 0;

bool welcomeLocalActive = false;
unsigned long welcomeLocalStartMs = 0;
float overrideBlend = 0.0f;

static inline bool timeReached(unsigned long now, unsigned long target) {
  return (long)(now - target) >= 0;
}

static inline uint8_t clampU8(int v) {
  if (v < 0) return 0;
  if (v > 255) return 255;
  return (uint8_t)v;
}

float calcBreathEnv(float elapsedMs, float delayMs) {
  float t = elapsedMs - delayMs;
  if (t <= 0.0f || t >= 2200.0f) return 0.0f;
  float s = sinf((t / 2200.0f) * PI);
  return s * s * 0.85f;
}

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
  if (lastPwmPollMs != 0 && !timeReached(now, lastPwmPollMs + PWM_POLL_MS)) return;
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

void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  (void)info;
  if (len != sizeof(SyncPacket)) return;
  SyncPacket incoming;
  memcpy(&incoming, data, sizeof(SyncPacket));
  if (incoming.magic != 0xA5) return;

  memcpy(&latestPacket, &incoming, sizeof(SyncPacket));
  packetReady = true;
}

void setup() {
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  strip.begin();
  strip.clear();
  strip.show();

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);

  if (esp_now_init() == ESP_OK) {
    esp_now_register_recv_cb(onDataRecv);
  }
}

void loop() {
  unsigned long now = millis();

  if (packetReady) {
    noInterrupts();
    SyncPacket incoming = latestPacket;
    packetReady = false;
    interrupts();

    uint8_t prevMode = cfg.mode;
    cfg = incoming;
    lastPacketMs = now;

    if ((prevMode == 0 && cfg.mode == 1) || cfg.anim == 1) {
      welcomeLocalActive = true;
      welcomeLocalStartMs = now;
    } else if (cfg.mode == 0) {
      welcomeLocalActive = false;
    }
  }

  if (welcomeLocalActive && timeReached(now, welcomeLocalStartMs + WELCOME_DURATION_MS)) {
    welcomeLocalActive = false;
  }

  updatePwmCache(now);

  bool linkAlive = (lastPacketMs != 0) && !timeReached(now, lastPacketMs + OEM_FALLBACK_MS);
  uint8_t effectiveMode = linkAlive ? cfg.mode : 0;

  bool doorAjar = (cfg.doorMask & DOOR_MASK_BIT) != 0;
  overrideBlend += doorAjar ? 0.08f : -0.06f;
  overrideBlend = constrain(overrideBlend, 0.0f, 1.0f);

  float zoneLvl = IS_REAR_DOOR ? (cfg.rearDoorLvl / 100.0f) : (cfg.frontDoorLvl / 100.0f);
  float masterScale = (cfg.masterBright / 255.0f) * zoneLvl;

  float r = 0, g = 0, b = 0, w = 0;

  if (effectiveMode == 0) {
    float f = cachedOemDimmer;
    if (cachedOemCode == 3)      { r = 0;       g = 0;       b = 25 * f;  w = 255 * f; }
    else if (cachedOemCode == 1) { r = 255 * f; g = 85 * f;  b = 0;       w = 15 * f; }
    else if (cachedOemCode == 2) { r = 0;       g = 135 * f; b = 255 * f; w = 55 * f; }
  } else if (welcomeLocalActive) {
    float delayMs = IS_REAR_DOOR ? 700.0f : 350.0f;
    float env = calcBreathEnv((float)(now - welcomeLocalStartMs), delayMs);
    float s = masterScale * max(cachedOemDimmer, 0.35f) * env;
    r = WELCOME_R * s;
    g = WELCOME_G * s;
    b = WELCOME_B * s;
    w = WELCOME_W * s;
  } else if (cfg.anim == 2) {
    float speedHz = max(0.1f, cfg.waveSpeed / 25.0f);
    float phaseRad = DOOR_POS_INDEX * (cfg.phaseStep / 255.0f) * PI;
    float wave = 0.5f + 0.5f * sinf((now * 0.001f) * speedHz * TWO_PI - phaseRad);
    float depth = cfg.waveDepth / 100.0f;
    float mod = (1.0f - depth) + depth * wave;
    float s = masterScale * max(cachedOemDimmer, 0.25f) * mod;
    r = cfg.r1 * s; g = cfg.g1 * s; b = cfg.b1 * s; w = cfg.w1 * s;
  } else if (cfg.anim == 3) {
    float rearOffset = IS_REAR_DOOR ? (PI * 0.5f) : 0.0f;
    float t = 0.5f + 0.5f * sinf((now / 4000.0f) * TWO_PI - rearOffset);
    float s = masterScale * max(cachedOemDimmer, 0.25f);
    r = ((cfg.r1 * (1.0f - t)) + (cfg.r2 * t)) * s;
    g = ((cfg.g1 * (1.0f - t)) + (cfg.g2 * t)) * s;
    b = ((cfg.b1 * (1.0f - t)) + (cfg.b2 * t)) * s;
    w = ((cfg.w1 * (1.0f - t)) + (cfg.w2 * t)) * s;
  } else {
    float s = masterScale * max(cachedOemDimmer, 0.25f);
    r = cfg.r1 * s; g = cfg.g1 * s; b = cfg.b1 * s; w = cfg.w1 * s;
  }

  float finalR = (r * (1.0f - overrideBlend)) + (cfg.ovR * overrideBlend);
  float finalG = (g * (1.0f - overrideBlend)) + (cfg.ovG * overrideBlend);
  float finalB = (b * (1.0f - overrideBlend)) + (cfg.ovB * overrideBlend);
  float finalW = (w * (1.0f - overrideBlend)) + (cfg.ovW * overrideBlend);

  float handleScale = (effectiveMode == 0) ? 0.75f : (cfg.handlePct / 100.0f);

  for (int i = 0; i < BOWL_LEDS + TRIM_LEDS; i++) {
    strip.setPixelColor(i, strip.Color(clampU8((int)finalR), clampU8((int)finalG), clampU8((int)finalB), clampU8((int)finalW)));
  }
  for (int i = BOWL_LEDS + TRIM_LEDS; i < TOTAL_LEDS; i++) {
    strip.setPixelColor(i, strip.Color(
      clampU8((int)(finalR * handleScale)),
      clampU8((int)(finalG * handleScale)),
      clampU8((int)(finalB * handleScale)),
      clampU8((int)(finalW * handleScale))
    ));
  }

  strip.show();
  delay(16);
}
