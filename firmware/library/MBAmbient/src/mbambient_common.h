/*
 * mbambient_common.h
 *
 * Definitions shared by master.ino and slaves.ino.
 * Installed once as the MBAmbient Arduino library (see INSTALL.md, section 6.2),
 * so the master and the door nodes always build against the same copy.
 * The static_assert below catches a packet layout change that breaks the size.
 *
 * Naming conventions (see FIRMWARE.md):
 *   CONSTANTS and #defines   UPPER_SNAKE_CASE
 *   variables and fields     lowerCamelCase
 *   types                    UpperCamelCase
 *   pixel indices            PX_*    corner indices  CORNER_*    door bits  MASK_*
 *   events                   EV_*    modes           MODE_*      animations ANIM_*
 */
#ifndef MBAMBIENT_COMMON_H
#define MBAMBIENT_COMMON_H

#include <Arduino.h>
#include <esp_task_wdt.h>

// ============================================================================
// 1. PROTOCOL
// ============================================================================
#define MB_PROTOCOL_MAGIC        0xA6    // bump this when the packet layout changes
#define MB_PACKET_BYTES          30      // must equal sizeof(SyncPacket)

// Modes
#define MODE_OEM                 0       // follow the car's stock 3-colour lighting
#define MODE_CUSTOM              1       // presets, animations and sliders

// Animations
#define ANIM_STATIC              0
#define ANIM_WAVE                2       // swings between colour A and colour B
#define ANIM_DRIFT               3       // blends A to B over a fixed 4 s cycle

// Event types (what the master is currently playing over the base colour)
#define EV_NONE                  0
#define EV_MODE_SWITCH           1       // champagne breath
#define EV_DRIVE                 2       // drive-mode change: ramp, hold, ramp

// The sync packet. Every field is a full-state value, so one packet resynchronises a node.
// Byte offsets are listed in FIRMWARE.md. Keep them in step with that table.
struct __attribute__((packed)) SyncPacket {
  uint8_t  magic;            //  0  MB_PROTOCOL_MAGIC; anything else is ignored
  uint8_t  mode;             //  1  MODE_OEM or MODE_CUSTOM
  uint8_t  anim;             //  2  ANIM_*
  uint8_t  r1, g1, b1, w1;   //  3-6  colour A (during an event: the event colour)
  uint8_t  r2, g2, b2, w2;   //  7-10 colour B (wave and drift)
  uint8_t  masterBright;     // 11  0-255, global brightness (custom only)
  uint8_t  consoleLvl;       // 12  0-100 %, console frame zone (master uses it)
  uint8_t  doorLvl;          // 13  0-100 %, door zone (door nodes use it)
  uint8_t  footwellLvl;      // 14  0-100 %, footwell zone (master uses it)
  uint8_t  waveSpeed;        // 15  wave frequency = waveSpeed / 25 Hz
  uint8_t  waveDepth;        // 16  0-100 %, how far the wave swings between A and B
  uint8_t  phaseStep;        // 17  phase per corner = phaseStep / 255 x 180 degrees
  uint8_t  doorMask;         // 18  one bit per open door (MASK_DOOR_*); 0 in OEM
  uint8_t  ovR, ovG, ovB, ovW; // 19-22  door-ajar courtesy colour
  uint8_t  eventType;        // 23  EV_*
  uint16_t eventElapsedMs;   // 24-25  ms since the event started (little-endian)
  uint32_t syncMs;           // 26-29  master clock in ms, used for shared animation phase
};
static_assert(sizeof(SyncPacket) == MB_PACKET_BYTES,
              "SyncPacket layout changed: update MB_PACKET_BYTES and FIRMWARE.md, and reflash every node");

// Door bits (match the car's door-status byte once confirmed, see ADVANCED_SETUP.md)
#define MASK_DOOR_FL             0x01
#define MASK_DOOR_FR             0x02
#define MASK_DOOR_RL             0x04
#define MASK_DOOR_RR             0x08

// Corners: shared index for front-left, front-right, rear-left, rear-right
#define CORNER_FL                0
#define CORNER_FR                1
#define CORNER_RL                2
#define CORNER_RR                3

// ============================================================================
// 2. CALIBRATION (see FIRMWARE.md for how each value is set)
// ============================================================================

// OEM detection. Duty is 0.0-1.0 after the divider, measured on the car.
#define OEM_OFF_DUTY             0.03f   // below this, the car's lighting is off
#define OEM_CHANNEL_ON_DUTY      0.08f   // a channel counts as "on" above this
#define PWM_FLOOR_MV             150.0f  // a window whose highest reading is below this has no signal
#define PWM_FLAT_MV              150.0f  // a window with less swing than this is a steady line (0 or 100 %)
#define GROUND_SENSE_SCALE       2.0f    // brown-wire voltage = ADC reading x 2 (10 kΩ / 10 kΩ divider)
// PWM sampling window, shared by the master and the door nodes. Set in code from the car's measured
// frequency (INSTALL.md, section 10.2): at least 4 PWM cycles per window, and never below 3 ms.
#define PWM_WINDOW_US            8000UL

// Configuration version. Bump this when a code default changes. A unit whose saved configuration
// has a different version loads the code defaults instead, so no manual flash erase is needed.
#define MB_CONFIG_VERSION        1

// OEM output colours (RGBW). Provisional: verify against the car at all six levels.
#define OEM_AMBER_R              255
#define OEM_AMBER_G              85
#define OEM_AMBER_B              0
#define OEM_AMBER_W              15
#define OEM_ICE_R                0
#define OEM_ICE_G                135
#define OEM_ICE_B                255
#define OEM_ICE_W                55
#define OEM_NEUTRAL_R            0
#define OEM_NEUTRAL_G            0
#define OEM_NEUTRAL_B            25
#define OEM_NEUTRAL_W            255

// Door ajar
#define AJAR_RAMP_MS             500UL   // ramp time to the courtesy colour and back
#define AJAR_COLOUR_DIM_PCT      20      // coloured channels drop to this % while open

// Timings
#define MODE_SWITCH_DURATION_MS  3200UL  // champagne breath
#define DRIVE_RAMP_MS            300UL   // drive-mode ramp up and down
#define DRIVE_HOLD_MS            5000UL  // drive-mode hold
#define DRIVE_DURATION_MS        (DRIVE_RAMP_MS + DRIVE_HOLD_MS + DRIVE_RAMP_MS)
#define DRIFT_PERIOD_MS          4000.0f // fixed by design: one A-to-B-and-back cycle

// ============================================================================
// 3. COLOUR AND ENVELOPE HELPERS
// ============================================================================
struct Rgbw {
  float r, g, b, w;
};

static inline Rgbw rgbw(float r, float g, float b, float w) {
  Rgbw c = {r, g, b, w};
  return c;
}

static inline Rgbw scaleRgbw(Rgbw c, float k) {
  return rgbw(c.r * k, c.g * k, c.b * k, c.w * k);
}

static inline Rgbw addRgbw(Rgbw a, Rgbw b) {
  return rgbw(a.r + b.r, a.g + b.g, a.b + b.b, a.w + b.w);
}

// Linear mix: t = 0 gives a, t = 1 gives b
static inline Rgbw mixRgbw(Rgbw a, Rgbw b, float t) {
  return rgbw(a.r + (b.r - a.r) * t,
              a.g + (b.g - a.g) * t,
              a.b + (b.b - a.b) * t,
              a.w + (b.w - a.w) * t);
}

static inline uint8_t u8(float v) {
  if (v <= 0.0f) return 0;
  if (v >= 255.0f) return 255;
  return (uint8_t)(v + 0.5f);
}

static inline int clampInt(int v, int lo, int hi) {
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

static inline bool timeReached(unsigned long now, unsigned long target) {
  return (long)(now - target) >= 0;
}

static inline float smoothstep01(float s) {
  if (s <= 0.0f) return 0.0f;
  if (s >= 1.0f) return 1.0f;
  return s * s * (3.0f - 2.0f * s);
}

// Mode switch: one smooth breath, 0 -> 1 -> 0 over MODE_SWITCH_DURATION_MS
static inline float modeSwitchEnvelope(float elapsedMs) {
  if (elapsedMs <= 0.0f || elapsedMs >= (float)MODE_SWITCH_DURATION_MS) return 0.0f;
  float s = sinf((elapsedMs / (float)MODE_SWITCH_DURATION_MS) * PI);
  return s * s;
}

// Drive-mode change: smooth ramp up, hold, smooth ramp down
static inline float driveEnvelope(float elapsedMs) {
  if (elapsedMs <= 0.0f) return 0.0f;
  if (elapsedMs < (float)DRIVE_RAMP_MS) {
    return smoothstep01(elapsedMs / (float)DRIVE_RAMP_MS);
  }
  if (elapsedMs < (float)(DRIVE_RAMP_MS + DRIVE_HOLD_MS)) return 1.0f;
  if (elapsedMs < (float)DRIVE_DURATION_MS) {
    return smoothstep01(((float)DRIVE_DURATION_MS - elapsedMs) / (float)DRIVE_RAMP_MS);
  }
  return 0.0f;
}

// ============================================================================
// 4. OEM (STOCK) LIGHTING
// ============================================================================
#define OEM_CODE_NONE            0
#define OEM_CODE_AMBER           1
#define OEM_CODE_ICE             2
#define OEM_CODE_NEUTRAL         3

// Classify the car's stock colour from the blue and amber duty cycles
static inline uint8_t oemCodeFromDuty(float blueDuty, float amberDuty) {
  float dimmer = max(blueDuty, amberDuty);
  if (dimmer < OEM_OFF_DUTY) return OEM_CODE_NONE;
  if (blueDuty > OEM_CHANNEL_ON_DUTY && amberDuty > OEM_CHANNEL_ON_DUTY) return OEM_CODE_NEUTRAL;
  return (amberDuty >= blueDuty) ? OEM_CODE_AMBER : OEM_CODE_ICE;
}

// Stock colour at a given brightness f (0.0-1.0, from the car's dimmer)
static inline Rgbw oemColour(uint8_t code, float f) {
  switch (code) {
    case OEM_CODE_AMBER:   return scaleRgbw(rgbw(OEM_AMBER_R, OEM_AMBER_G, OEM_AMBER_B, OEM_AMBER_W), f);
    case OEM_CODE_ICE:     return scaleRgbw(rgbw(OEM_ICE_R, OEM_ICE_G, OEM_ICE_B, OEM_ICE_W), f);
    case OEM_CODE_NEUTRAL: return scaleRgbw(rgbw(OEM_NEUTRAL_R, OEM_NEUTRAL_G, OEM_NEUTRAL_B, OEM_NEUTRAL_W), f);
    default:               return rgbw(0, 0, 0, 0);
  }
}

// The car's dimmer has seven levels, 0 to 6. Level 0 is off and level 6 is maximum.
// Levels 1 to 5 are calibrated by eye against the car. Brightness is per level, not a formula.
#define OEM_LEVEL_MAX            6

// Brightness (%) for each level 0-6. Defaults are an even spread until calibrated.
static const uint8_t kOemLevelBrightPct[OEM_LEVEL_MAX + 1] = {0, 10, 28, 46, 64, 82, 100};

// Measured duty cycle (%) for each level 0-6. The defaults assume a linear car signal.
// Measure each level with /api/oem and replace these values.
static const uint8_t kOemLevelDutyPct[OEM_LEVEL_MAX + 1] = {0, 17, 33, 50, 67, 83, 100};

// Nearest car level (0-6) for a duty cycle (0.0-1.0)
static inline uint8_t oemLevelFromDuty(float dutyFraction) {
  if (dutyFraction < OEM_OFF_DUTY) return 0;
  float pct = dutyFraction * 100.0f;
  uint8_t best = 1;
  float bestError = 1e9f;
  for (uint8_t level = 1; level <= OEM_LEVEL_MAX; level++) {
    float error = fabsf(pct - (float)kOemLevelDutyPct[level]);
    if (error < bestError) {
      bestError = error;
      best = level;
    }
  }
  return best;
}

// Brightness (0.0-1.0) for a car level, from kOemLevelBrightPct
static inline float oemLevelBrightness(uint8_t level) {
  if (level > OEM_LEVEL_MAX) level = OEM_LEVEL_MAX;
  return kOemLevelBrightPct[level] / 100.0f;
}

// Offset (mV) of the car's ground (brown wire) above this node's ground, averaged over a window.
// The brown wire is read through a 10 kΩ / 10 kΩ divider into the ADC. Zero on door nodes, whose ground is the brown wire.
static inline float readGroundOffsetMv(uint8_t pin, uint32_t windowUs) {
  uint32_t start = micros();
  uint32_t sumMv = 0;
  uint32_t samples = 0;
  while ((micros() - start) < windowUs) {
    sumMv += analogReadMilliVolts(pin);
    samples++;
  }
  if (samples == 0) return 0.0f;
  return ((float)sumMv / (float)samples) * GROUND_SENSE_SCALE;
}

// One reading of a PWM line over a window (blocking).
//   duty:   0.0-1.0, from the window's own low and high readings (independent of battery voltage)
//   freqHz: estimate from rising edges. 0 if fewer than two edges were seen in the window.
// The window must span several PWM cycles. Compare freqHz with the window length before trusting duty.
#define PWM_MAX_SAMPLES          1024
struct PwmSample {
  float    duty;
  float    freqHz;
  uint16_t highMv;
  uint16_t lowMv;
  uint16_t edges;
};

// groundOffsetMv is subtracted before the no-signal test, so a raised ground cannot read as a steady line.
static inline PwmSample readPwmSample(uint8_t pin, uint32_t windowUs, float groundOffsetMv) {
  static uint16_t buf[PWM_MAX_SAMPLES];
  PwmSample out = {0.0f, 0.0f, 0, 0, 0};
  uint32_t start = micros();
  uint16_t n = 0;
  uint32_t sumMv = 0;
  uint16_t lowMv = 65535;
  uint16_t highMv = 0;
  while ((micros() - start) < windowUs && n < PWM_MAX_SAMPLES) {
    uint16_t mv = (uint16_t)analogReadMilliVolts(pin);
    buf[n++] = mv;
    sumMv += mv;
    if (mv < lowMv) lowMv = mv;
    if (mv > highMv) highMv = mv;
  }
  uint32_t elapsedUs = micros() - start;
  if (n == 0) return out;
  out.highMv = highMv;
  out.lowMv = lowMv;

  if ((float)highMv - groundOffsetMv < PWM_FLOOR_MV) return out;      // no signal: duty 0
  if ((float)(highMv - lowMv) < PWM_FLAT_MV) {                       // steady high: duty 1
    out.duty = 1.0f;
    return out;
  }

  float avgMv = (float)sumMv / (float)n;
  out.duty = constrain((avgMv - (float)lowMv) / (float)(highMv - lowMv), 0.0f, 1.0f);

  // Rising edges with hysteresis (35 % and 65 % of the swing), so noise is not counted
  float swing = (float)(highMv - lowMv);
  float lowerMv = (float)lowMv + 0.35f * swing;
  float upperMv = (float)lowMv + 0.65f * swing;
  bool isHigh = (float)buf[0] > upperMv;
  uint16_t edges = 0;
  for (uint16_t i = 1; i < n; i++) {
    float v = (float)buf[i];
    if (!isHigh && v > upperMv) {
      isHigh = true;
      edges++;
    } else if (isHigh && v < lowerMv) {
      isHigh = false;
    }
  }
  out.edges = edges;
  if (edges >= 2 && elapsedUs > 0) {
    out.freqHz = (float)edges / ((float)elapsedUs * 1e-6f);
  }
  return out;
}

// Duty only, for the door nodes and any caller that does not need frequency
static inline float readPwmDuty(uint8_t pin, uint32_t windowUs, float groundOffsetMv) {
  return readPwmSample(pin, windowUs, groundOffsetMv).duty;
}

// ============================================================================
// 5. CUSTOM ANIMATIONS
// ============================================================================

// Colour before brightness scaling.
//   Static: colour A.
//   Wave:   mixes A and B with a sine. waveDepth sets the swing (0 = midpoint, 100 = full A to B).
//           phaseOffsetRad places this corner along the cycle.
//   Drift:  mixes A and B over DRIFT_PERIOD_MS. driftOffsetRad places this corner in the cycle.
// clockMs is the shared animation clock (the master's clock, see FIRMWARE.md).
static inline Rgbw computeAnim(const SyncPacket &p, float phaseOffsetRad, float driftOffsetRad,
                               unsigned long clockMs) {
  Rgbw a = rgbw(p.r1, p.g1, p.b1, p.w1);
  Rgbw b = rgbw(p.r2, p.g2, p.b2, p.w2);
  if (p.anim == ANIM_WAVE) {
    float speedHz = max(0.1f, p.waveSpeed / 25.0f);
    float osc = sinf(((float)clockMs * 0.001f) * speedHz * TWO_PI - phaseOffsetRad);
    float t = 0.5f + 0.5f * (p.waveDepth / 100.0f) * osc;
    return mixRgbw(a, b, t);
  }
  if (p.anim == ANIM_DRIFT) {
    float t = 0.5f + 0.5f * sinf(((float)clockMs / DRIFT_PERIOD_MS) * TWO_PI - driftOffsetRad);
    return mixRgbw(a, b, t);
  }
  return a;
}

// ============================================================================
// 6. WATCHDOG
// ============================================================================
// A hung sketch resets rather than freezing its LEDs. Call mbWatchdogInit() once in setup().
static inline void mbWatchdogInit(uint32_t timeoutMs) {
#if defined(ESP_IDF_VERSION_MAJOR) && ESP_IDF_VERSION_MAJOR >= 5
  esp_task_wdt_config_t wdtConfig = {};
  wdtConfig.timeout_ms = timeoutMs;
  wdtConfig.idle_core_mask = 0;
  wdtConfig.trigger_panic = true;
  esp_task_wdt_init(&wdtConfig);
#else
  esp_task_wdt_init(timeoutMs / 1000, true);
#endif
  esp_task_wdt_add(NULL);
}

static inline void mbWatchdogFeed() {
  esp_task_wdt_reset();
}

#endif  // MBAMBIENT_COMMON_H