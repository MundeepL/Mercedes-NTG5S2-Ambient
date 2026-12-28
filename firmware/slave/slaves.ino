#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Adafruit_NeoPixel.h>

// ============================================================================
// 1. DOOR SELECTION — UNCOMMENT ONE LINE PER NODE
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

// Front doors: strip, bowl, pocket (3). Rear doors: strip, bowl (2).
#define PX_STRIP                 0
#define PX_BOWL                  1
#define PX_POCKET                2
#define DOOR_LED_COUNT           (IS_REAR_DOOR ? 2 : 3)

// ============================================================================
// 2. HARDWARE & TIMING CONFIG
// ============================================================================
#define LED_PIN                  4
#define PIN_BLUE_SENSE           2
#define PIN_AMBER_SENSE          3

#define WIFI_CHANNEL             1
#define OEM_FALLBACK_MS          10000UL
#define EVENT_FRESH_MS           200UL     // ignore an event if no packet has arrived for this long
#define PWM_POLL_MS              120UL
#define PWM_SAMPLE_WINDOW_US     5000UL
#define WELCOME_DURATION_MS      3200UL
#define PULSE_DURATION_MS        2200UL
#define EVENT_MIN_DIM            0.25f

#define AJAR_COLOUR_DIM_PCT      20        // must match master.ino
#define AJAR_BLEND_STEP          0.08f

#define UNLOCK_R                 255
#define UNLOCK_G                 140
#define UNLOCK_B                 15
#define UNLOCK_W                 160

// Event types (must match master.ino)
#define EV_NONE                  0
#define EV_WELCOME               1
#define EV_PULSE                 2

#define SYNC_MAGIC               0xA6

Adafruit_NeoPixel strip(DOOR_LED_COUNT, LED_PIN, NEO_GRBW + NEO_KHZ800);

// ============================================================================
// 3. SHARED ESP-NOW SYNC PACKET (MUST MATCH master.ino)
// ============================================================================
struct __attribute__((packed)) SyncPacket {
  uint8_t  magic;            // 0xA6
  uint8_t  mode;             // 0 = Stealth, 1 = Custom
  uint8_t  anim;             // 0 = Static, 2 = Wave, 3 = Drift
  uint8_t  r1, g1, b1, w1;
  uint8_t  r2, g2, b2, w2;
  uint8_t  masterBright;
  uint8_t  waterfallLvl;     // centre console frame (not used by door nodes)
  uint8_t  frontDoorLvl;
  uint8_t  rearDoorLvl;
  uint8_t  handlePct;        // front door pocket LED
  uint8_t  waveSpeed;
  uint8_t  waveDepth;
  uint8_t  phaseStep;
  uint8_t  doorMask;         // doors open; always 0 in Stealth
  uint8_t  ovR, ovG, ovB, ovW; // door-ajar colour (white)
  uint8_t  eventType;
  uint16_t eventElapsedMs;
};

volatile bool packetReady = false;
SyncPacket latestPacket;
SyncPacket cfg = {
  SYNC_MAGIC, 0, 0,
  0, 145, 255, 35,
  0, 229, 255, 0,
  200, 100, 100, 100, 75,
  30, 40, 64,
  0x00,
  0, 0, 0, 255,
  EV_NONE, 0
};

unsigned long lastPacketMs = 0;
unsigned long cfgRecvMs = 0;
unsigned long lastPwmPollMs = 0;
float cachedBlueDuty = 0.0f;
float cachedAmberDuty = 0.0f;
float cachedOemDimmer = 0.0f;
uint8_t cachedOemCode = 0;

float overrideBlend = 0.0f;   // 0 = normal, 1 = door-ajar colour

static inline bool timeReached(unsigned long now, unsigned long target) {
  return (long)(now - target) >= 0;
}

static inline uint8_t clampU8(int v) {
  if (v < 0) return 0;
  if (v > 255) return 255;
  return (uint8_t)v;
}

// ============================================================================
// 4. SHARED COLOUR HELPERS (identical in master.ino and slaves.ino)
// ============================================================================
float calcBreathEnv(float elapsedMs, float delayMs) {
  float t = elapsedMs - delayMs;
  if (t <= 0.0f || t >= 2200.0f) return 0.0f;
  float s = sinf((t / 2200.0f) * PI);
  return s * s * 0.85f;
}

void oemColour(uint8_t code, float f, float &r, float &g, float &b, float &w) {
  r = 0; g = 0; b = 0; w = 0;
  if (code == 3)      { b = 25 * f; w = 255 * f; }
  else if (code == 1) { r = 255 * f; g = 85 * f; w = 15 * f; }
  else if (code == 2) { g = 135 * f; b = 255 * f; w = 55 * f; }
}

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
// 5. OEM PWM SAMPLER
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

// ============================================================================
// 6. ESP-NOW RECEIVE
// ============================================================================
void handlePacket(const uint8_t *data, int len) {
  if (len != sizeof(SyncPacket)) return;
  SyncPacket incoming;
  memcpy(&incoming, data, sizeof(SyncPacket));
  if (incoming.magic != SYNC_MAGIC) return;

  memcpy(&latestPacket, &incoming, sizeof(SyncPacket));
  packetReady = true;
}

#if defined(ESP_IDF_VERSION_MAJOR) && ESP_IDF_VERSION_MAJOR >= 5
void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  (void)info;
  handlePacket(data, len);
}
#else
void onDataRecv(const uint8_t *mac, const uint8_t *data, int len) {
  (void)mac;
  handlePacket(data, len);
}
#endif

// ============================================================================
// 7. SETUP & LOOP
// ============================================================================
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

    cfg = incoming;
    lastPacketMs = now;
    cfgRecvMs = now;
  }

  updatePwmCache(now);

  bool linkAlive = (lastPacketMs != 0) && !timeReached(now, lastPacketMs + OEM_FALLBACK_MS);
  uint8_t effectiveMode = linkAlive ? cfg.mode : 0;

  // Event time is the elapsed value from the last packet plus time since it arrived.
  // Repeated packets update this value rather than restarting the event.
  unsigned long sinceRecv = now - cfgRecvMs;
  bool eventFresh = linkAlive && (sinceRecv < EVENT_FRESH_MS);
  uint8_t ev = eventFresh ? cfg.eventType : EV_NONE;
  float elapsed = (float)cfg.eventElapsedMs + (float)sinceRecv;

  // Door-ajar blend (cfg.doorMask is zero in stealth, so this only runs in custom)
  bool ajar = linkAlive && ((cfg.doorMask & DOOR_MASK_BIT) != 0);
  overrideBlend += ajar ? AJAR_BLEND_STEP : -AJAR_BLEND_STEP;
  overrideBlend = constrain(overrideBlend, 0.0f, 1.0f);

  float zoneLvl = IS_REAR_DOOR ? (cfg.rearDoorLvl / 100.0f) : (cfg.frontDoorLvl / 100.0f);
  float bright = cfg.masterBright / 255.0f;
  float dimmer = max(cachedOemDimmer, EVENT_MIN_DIM);

  float r = 0, g = 0, b = 0, w = 0;

  if (ev == EV_WELCOME && elapsed < WELCOME_DURATION_MS) {
    // Champagne sweep: staggered so rear doors start later than front doors
    float delayMs = IS_REAR_DOOR ? 700.0f : 350.0f;
    float env = calcBreathEnv(elapsed, delayMs);
    float s = bright * dimmer * env;
    r = UNLOCK_R * s; g = UNLOCK_G * s; b = UNLOCK_B * s; w = UNLOCK_W * s;
  } else if (ev == EV_PULSE && elapsed < PULSE_DURATION_MS) {
    // Drive-mode pulse: one sine sweep in the colour the master sent
    float env = sinf((elapsed / PULSE_DURATION_MS) * PI);
    float s = bright * dimmer * env;
    r = cfg.r1 * s; g = cfg.g1 * s; b = cfg.b1 * s; w = cfg.w1 * s;
  } else if (effectiveMode == 0) {
    oemColour(cachedOemCode, cachedOemDimmer, r, g, b, w);
  } else {
    float wavePhase = DOOR_POS_INDEX * (cfg.phaseStep / 255.0f) * PI;
    float driftOffset = IS_REAR_DOOR ? (PI * 0.5f) : 0.0f;
    computeAnim(cfg, wavePhase, driftOffset, now, r, g, b, w);
    float s = bright * zoneLvl * dimmer;
    r *= s; g *= s; b *= s; w *= s;
  }

  // Door ajar: coloured channels drop to AJAR_COLOUR_DIM_PCT and the courtesy colour is added
  float keep = 1.0f - overrideBlend * (1.0f - AJAR_COLOUR_DIM_PCT / 100.0f);
  float oR = r * keep + cfg.ovR * overrideBlend;
  float oG = g * keep + cfg.ovG * overrideBlend;
  float oB = b * keep + cfg.ovB * overrideBlend;
  float oW = w * keep + cfg.ovW * overrideBlend;

  // Pocket LED follows handlePct in custom mode; stealth shows the stock level
  float pocketScale = (effectiveMode == 1) ? (cfg.handlePct / 100.0f) : 1.0f;

  for (int i = 0; i < DOOR_LED_COUNT; i++) {
    float k = (i == PX_POCKET) ? pocketScale : 1.0f;
    strip.setPixelColor(i, strip.Color(
      clampU8((int)(oR * k)),
      clampU8((int)(oG * k)),
      clampU8((int)(oB * k)),
      clampU8((int)(oW * k))
    ));
  }

  strip.show();
  delay(16);
}
