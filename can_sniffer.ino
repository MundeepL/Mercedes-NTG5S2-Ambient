#include "driver/twai.h"

#define CAN_TX GPIO_NUM_5
#define CAN_RX GPIO_NUM_6

struct CanCache {
  uint32_t id;
  uint8_t data[8];
  bool seen;
};

CanCache cache[128];
int cacheCount = 0;
unsigned long startTime;

void setup() {
  Serial.begin(115200);
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(CAN_TX, CAN_RX, TWAI_MODE_LISTEN_ONLY);
  twai_timing_config_t t  = TWAI_TIMING_CONFIG_125KBITS(); // W205 Interior CAN B (125 kbps)
  twai_filter_config_t f  = TWAI_FILTER_CONFIG_ACCEPT_ALL();

  if (twai_driver_install(&g, &t, &f) == ESP_OK) {
    twai_start();
  }
  startTime = millis();
  Serial.println("Learning baseline CAN traffic for 3 seconds... Do not touch anything.");
}

void loop() {
  twai_message_t msg;
  while (twai_receive(&msg, 0) == ESP_OK) {
    if (msg.extd || msg.rtr) continue;

    int idx = -1;
    for (int i = 0; i < cacheCount; i++) {
      if (cache[i].id == msg.identifier) {
        idx = i;
        break;
      }
    }

    if (idx == -1 && cacheCount < 128) {
      idx = cacheCount++;
      cache[idx].id = msg.identifier;
      memcpy(cache[idx].data, msg.data, 8);
      cache[idx].seen = true;
      continue;
    }

    if (idx != -1 && memcmp(cache[idx].data, msg.data, msg.data_length_code) != 0) {
      if (millis() - startTime > 3000) {
        Serial.printf("ID: 0x%03X | Data:", msg.identifier);
        for (int b = 0; b < msg.data_length_code; b++) {
          Serial.printf(" %02X", msg.data[b]);
        }
        Serial.println();
      }
      memcpy(cache[idx].data, msg.data, msg.data_length_code);
    }
  }
}
