/*
 * slaves.ino: door node (ESP32-C3 SuperMini), one sketch for each door.
 *
 * Before flashing, uncomment EXACTLY ONE door below. The node then takes that door's position.
 * Drives:  strip and handle LEDs (plus a pocket LED on front doors) on one data chain.
 * Reads:   its own car PWM (blue and amber, for OEM follow), and packets from the master.
 * Falls back to OEM follow if no packet from the master arrives for OEM_FALLBACK_MS.
 *
 * Shared definitions live in the MBAmbient library (mbambient_common.h). See FIRMWARE.md and INSTALL.md.
 */

#include <mbambient_common.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Adafruit_NeoPixel.h>

// ============================================================================
// 1. DOOR SELECTION: UNCOMMENT EXACTLY ONE LINE BEFORE FLASHING EACH NODE
// ============================================================================
#define DOOR_FL
// #define DOOR_FR
// #define DOOR_RL
// #define DOOR_RR

// Bench check. When 1, the node flashes its position colour for about 1.5 s on power-up:
//   FL = red, FR = green, RL = blue, RR = white.
// Set to 0 for the final flash, so the door doesn't flash every time the car starts.
#define SHOW_DOOR_ID_ON_BOOT     1

#if defined(DOOR_FL)
  #define DOOR_CORNER            CORNER_FL
  #define DOOR_MASK_BIT          MASK_DOOR_FL
  #define IS_REAR_DOOR           0
#elif defined(DOOR_FR)
  #define DOOR_CORNER            CORNER_FR
  #define DOOR_MASK_BIT          MASK_DOOR_FR
  #define IS_REAR_DOOR           0
#elif defined(DOOR_RL)
  #define DOOR_CORNER            CORNER_RL
  #define DOOR_MASK_BIT          MASK_DOOR_RL
  #define IS_REAR_DOOR           1
#elif defined(DOOR_RR)
  #define DOOR_CORNER            CORNER_RR
  #define DOOR_MASK_BIT          MASK_DOOR_RR
  #define IS_REAR_DOOR           1
#else
  #error "Uncomment exactly one door define: DOOR_FL, DOOR_FR, DOOR_RL or DOOR_RR"
#endif

// ============================================================================
// 2. CONFIGURATION
// ============================================================================

// ----- Pins -----
#define PIN_LED_DATA             4
#define PIN_OEM_BLUE             2       // ADC1, through the divider
#define PIN_OEM_AMBER            3       // ADC1, through the divider

// ----- LED chain -----
// Index is the position along the data line from PIN_LED_DATA.
// Front doors: strip, handle, pocket (3 LEDs). Rear doors: strip, handle (2 LEDs).
#define PX_HANDLE                1
#define PX_POCKET                2
#define DOOR_LED_COUNT           (IS_REAR_DOOR ? 2 : 3)

// ----- Custom-mode trims (calibrate with an A/B test after fitting; 100 = uniform) -----
#define HANDLE_LEVEL_PCT         100     // the handle sits in a recess, so it may need dimming
#define POCKET_LEVEL_PCT         100     // the pocket may create a hotspot

// ----- Network and timing -----
#define WIFI_CHANNEL             1
#define OEM_FALLBACK_MS          2000UL   // no packet from the master for this long: revert to OEM
#define EVENT_FRESH_MS           200UL   // drop an event if no packet has arrived for this long
#define PWM_POLL_MS              120UL
#define CPU_MHZ                  80      // 80 MHz instead of 160 MHz: lower current
#define DOOR_MODEM_SLEEP         1       // 1 = WiFi minimum modem sleep. Check packet loss on the car; 0 disables.
#define BOOT_LED_HOLD_MS         250UL   // LEDs off this long at boot, so the input capacitor charges first
#define WATCHDOG_TIMEOUT_MS      5000UL

// ============================================================================
// 3. RUNTIME STATE
// ============================================================================
Adafruit_NeoPixel strip(DOOR_LED_COUNT, PIN_LED_DATA, NEO_GRBW + NEO_KHZ800);

// Packets arrive in the ESP-NOW callback. The callback copies into rxBuffer and sets rxReady.
// loop() then copies rxBuffer into rx, which is the configuration in use.
volatile bool rxReady = false;
SyncPacket rxBuffer;
SyncPacket rx = {
  MB_PROTOCOL_MAGIC, MODE_OEM, ANIM_STATIC,
  0, 145, 255, 35,
  0, 229, 255, 0,
  255, 100, 100, 100,
  5, 40, 64,
  0x00,
  0, 0, 0, 255,
  EV_NONE, 0, 0
};

unsigned long lastPacketMs = 0;        // the only receive timestamp: link, event freshness and clock
unsigned long lastPwmPollMs = 0;
unsigned long lastBlendMs = 0;

float groundOffsetMv = 0.0f;
float pwmBlueDuty = 0.0f;
float pwmAmberDuty = 0.0f;
float oemBrightness = 0.0f;          // 0.0-1.0, from the car level (0 = off)
uint8_t oemLevel = 0;                // 0-6, as on the car dimmer
uint8_t oemCode = OEM_CODE_NONE;

float doorAjarBlend = 0.0f;            // 0 = normal, 1 = courtesy colour

// ============================================================================
// 4. ESP-NOW RECEIVE
// ============================================================================
void handlePacket(const uint8_t *data, int len) {
  if (len != (int)sizeof(SyncPacket)) return;
  SyncPacket incoming;
  memcpy(&incoming, data, sizeof(SyncPacket));
  if (incoming.magic != MB_PROTOCOL_MAGIC) return;

  memcpy(&rxBuffer, &incoming, sizeof(SyncPacket));
  rxReady = true;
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
// 5. OEM READINGS
// ============================================================================
void updateOemReadings(unsigned long now) {
  if (lastPwmPollMs != 0 && !timeReached(now, lastPwmPollMs + PWM_POLL_MS)) return;
  lastPwmPollMs = now;

  groundOffsetMv = 0.0f;   // the brown wire is this node's ground, so there is no offset to measure
  pwmBlueDuty = readPwmDuty(PIN_OEM_BLUE, PWM_WINDOW_US, groundOffsetMv);
  pwmAmberDuty = readPwmDuty(PIN_OEM_AMBER, PWM_WINDOW_US, groundOffsetMv);
  oemLevel = oemLevelFromDuty(max(pwmBlueDuty, pwmAmberDuty));
  oemBrightness = oemLevelBrightness(oemLevel);
  oemCode = oemCodeFromDuty(pwmBlueDuty, pwmAmberDuty);
}

// ============================================================================
// 6. BOOT IDENTITY (bench check)
// ============================================================================
void showDoorIdentity() {
  uint8_t r = 0, g = 0, b = 0, w = 0;
#if defined(DOOR_FL)
  r = 255;
#elif defined(DOOR_FR)
  g = 255;
#elif defined(DOOR_RL)
  b = 255;
#else
  w = 255;
#endif
  for (int i = 0; i < DOOR_LED_COUNT; i++) {
    strip.setPixelColor(i, strip.Color(r, g, b, w));
  }
  strip.show();
  delay(1500);
  strip.clear();
  strip.show();
}

// ============================================================================
// 7. SETUP
// ============================================================================
void setup() {
  setCpuFrequencyMhz(CPU_MHZ);
  mbWatchdogInit(WATCHDOG_TIMEOUT_MS);

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  strip.begin();
  strip.clear();
  strip.show();

  // Let the reservoir capacitor charge through the NTC inrush limiter before the radio draws current
  delay(BOOT_LED_HOLD_MS);

#if SHOW_DOOR_ID_ON_BOOT
  showDoorIdentity();
#endif

  WiFi.mode(WIFI_STA);
#if DOOR_MODEM_SLEEP
  esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
#else
  WiFi.setSleep(false);
#endif
  esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);

  if (esp_now_init() == ESP_OK) {
    esp_now_register_recv_cb(onDataRecv);
  }
  lastBlendMs = millis();
}

// ============================================================================
// 8. LOOP
// Order: watchdog, packet, link state, OEM reading, door-ajar blend, colour, render
// ============================================================================
void loop() {
  mbWatchdogFeed();
  unsigned long now = millis();

  if (rxReady) {
    noInterrupts();
    rx = rxBuffer;
    rxReady = false;
    interrupts();
    lastPacketMs = now;
  }

  updateOemReadings(now);

  // Link: no packet from the master for OEM_FALLBACK_MS means OEM follow, without any help from the master
  bool linked = (lastPacketMs != 0) && !timeReached(now, lastPacketMs + OEM_FALLBACK_MS);
  bool customActive = linked && (rx.mode == MODE_CUSTOM);

  // Event time and animation clock both extrapolate from the last packet
  unsigned long sinceRx = now - lastPacketMs;
  uint8_t eventType = (linked && sinceRx < EVENT_FRESH_MS) ? rx.eventType : EV_NONE;
  float eventElapsedMs = (float)rx.eventElapsedMs + (float)sinceRx;
  unsigned long clockMs = linked ? (unsigned long)(rx.syncMs + sinceRx) : now;

  // Door-ajar blend: time-based, and only this node's own door bit counts
  float dtFrac = constrain((float)(now - lastBlendMs) / (float)AJAR_RAMP_MS, 0.0f, 1.0f);
  lastBlendMs = now;
  bool ajarNow = customActive && ((rx.doorMask & DOOR_MASK_BIT) != 0);
  doorAjarBlend = constrain(doorAjarBlend + (ajarNow ? dtFrac : -dtFrac), 0.0f, 1.0f);

  float bright = rx.masterBright / 255.0f;
  float doorZone = rx.doorLvl / 100.0f;

  // Base colour: OEM follow, or custom
  Rgbw base;
  if (!customActive) {
    base = oemColour(oemCode, oemBrightness);
  } else {
    float phaseRad = DOOR_CORNER * (rx.phaseStep / 255.0f) * PI;
    float driftRad = IS_REAR_DOOR ? (PI * 0.5f) : 0.0f;
    base = computeAnim(rx, phaseRad, driftRad, clockMs);
    base = scaleRgbw(base, bright * doorZone * oemBrightness);
  }

  // Event crossfade over the base colour
  float eventEnv = 0.0f;
  if (eventType == EV_DRIVE)            eventEnv = driveEnvelope(eventElapsedMs);
  else if (eventType == EV_MODE_SWITCH) eventEnv = modeSwitchEnvelope(eventElapsedMs);

  if (eventEnv > 0.0f) {
    Rgbw eventColour = scaleRgbw(rgbw(rx.r1, rx.g1, rx.b1, rx.w1), bright * oemBrightness);
    base = mixRgbw(base, eventColour, eventEnv);
  }

  // Door ajar: coloured channels drop to AJAR_COLOUR_DIM_PCT, and the courtesy colour is added
  float keep = 1.0f - doorAjarBlend * (1.0f - AJAR_COLOUR_DIM_PCT / 100.0f);
  Rgbw courtesy = rgbw(rx.ovR, rx.ovG, rx.ovB, rx.ovW);
  Rgbw doorColour = addRgbw(scaleRgbw(base, keep), scaleRgbw(courtesy, doorAjarBlend));

  // Per-LED trims apply in custom mode only. OEM stays uniform, as stock.
  float handleTrim = customActive ? (HANDLE_LEVEL_PCT / 100.0f) : 1.0f;
  float pocketTrim = customActive ? (POCKET_LEVEL_PCT / 100.0f) : 1.0f;

  for (int i = 0; i < DOOR_LED_COUNT; i++) {
    float trim = 1.0f;
    if (i == PX_HANDLE) trim = handleTrim;
    if (i == PX_POCKET) trim = pocketTrim;
    Rgbw out = scaleRgbw(doorColour, trim);
    strip.setPixelColor(i, strip.Color(u8(out.r), u8(out.g), u8(out.b), u8(out.w)));
  }

  strip.show();
  delay(16);
}