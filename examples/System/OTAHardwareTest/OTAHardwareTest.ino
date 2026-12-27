/*
 * Firmngin OTA Hardware Test Example
 *
 * One sketch for testing OTA on a real board: a good image, an image whose
 * health check never passes, and an image that crashes before confirmation.
 * Everything needed to judge a test case is printed on Serial.
 *
 * Setup:
 * 1. Download keys.h for your device from the Firmngin dashboard and put it in this sketch folder
 * 2. Update WiFi credentials below
 * 3. Set TARGET_BOARD / TARGET_MODEL to the board and model registered for the device
 * 4. Build with TEST_MODE and TEST_FIRMWARE_VERSION, flash TEST_MODE 0 over USB first
 *
 * Board Settings:
 *   - Core esp32:esp32 3.x, partition scheme "Minimal SPIFFS (1.9MB APP with OTA)"
 *
 * Flow:
 *   - TEST_MODE 0: healthy once WiFi is up and the server INIT has arrived
 *   - TEST_MODE 1: health check always returns false
 *   - TEST_MODE 2: abort() after CRASH_AFTER_MS, before the 60 s grace period
 *
 * Serial commands (115200):
 *   - u: pull an update through the signed manifest (performOTA)
 *   - r: restart
 *
 * Notes:
 *   - Test boards only. Never flash TEST_MODE 2 over USB: it crash-loops, and
 *     there is no previous image to return to.
 *   - The library provides verifyRollbackLater() so the Arduino core leaves a
 *     pending image unconfirmed; after 10 minutes without confirmation the
 *     library reverts it when rollback is possible, even if loop() never runs.
 *   - A false health check withholds confirmation. Resetting before confirmation
 *     makes the bootloader revert; otherwise the library reverts at the deadline.
 *
 * website: https://firmngin.dev
 * author: (Arif) Firmngin.dev
 */

#include <Arduino.h>
#include <firmngin.h>

#include <WiFi.h>
#include <esp_ota_ops.h>
#include <esp_system.h>

#ifndef TEST_MODE
#define TEST_MODE 0
#endif
#if TEST_MODE < 0 || TEST_MODE > 2
#error "TEST_MODE must be 0 (good), 1 (health check fails) or 2 (crash)"
#endif

#ifndef TEST_FIRMWARE_VERSION
#define TEST_FIRMWARE_VERSION "1.0.0"
#endif

// Compared byte for byte with the signed manifest, which carries the values
// registered for the device. The dashboard registers Arduino boards as "arduino".
#ifndef TARGET_BOARD
#define TARGET_BOARD "arduino"
#endif
#ifndef TARGET_MODEL
#define TARGET_MODEL "esp32:esp32:esp32"
#endif

// Late enough for boot_pending to reach the server, well before the 60 s grace.
#ifndef CRASH_AFTER_MS
#define CRASH_AFTER_MS 15000UL
#endif

const char *ssid     = "YOUR_SSID";
const char *password = "YOUR_PASSWORD";

Firmngin fngin(DEVICE_ID, DEVICE_KEY);

static bool serverReady = false;

static const char *imageStateName() {
  esp_ota_img_states_t state;
  if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) != ESP_OK) return "UNKNOWN";
  switch (state) {
    case ESP_OTA_IMG_NEW:            return "NEW";
    case ESP_OTA_IMG_PENDING_VERIFY: return "PENDING_VERIFY";
    case ESP_OTA_IMG_VALID:          return "VALID";
    case ESP_OTA_IMG_INVALID:        return "INVALID";
    case ESP_OTA_IMG_ABORTED:        return "ABORTED";
    default:                         return "UNDEFINED";  // flashed over USB
  }
}

static const char *resetReasonName() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:   return "POWERON";
    case ESP_RST_EXT:       return "EXTERNAL";
    case ESP_RST_SW:        return "SOFTWARE";
    case ESP_RST_PANIC:     return "PANIC";
    case ESP_RST_INT_WDT:   return "INT_WDT";
    case ESP_RST_TASK_WDT:  return "TASK_WDT";
    case ESP_RST_WDT:       return "WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:  return "BROWNOUT";
    default:                return "OTHER";
  }
}

static void printStatus() {
  const esp_partition_t *running = esp_ota_get_running_partition();
  Serial.printf("[TEST] version=%s mode=%d partition=%s image=%s reset=%s uptime=%lus server=%d\n",
                TEST_FIRMWARE_VERSION, TEST_MODE, running != nullptr ? running->label : "?",
                imageStateName(), resetReasonName(), millis() / 1000UL, serverReady ? 1 : 0);
}

static bool healthCheck(void *) {
#if TEST_MODE == 1
  Serial.println("[TEST] health check: false (forced)");
  return false;
#else
  // INIT proves the MQTT session worked at least once in this boot.
  const bool healthy = WiFi.status() == WL_CONNECTED && serverReady;
  Serial.printf("[TEST] health check: %s\n", healthy ? "true" : "false");
  return healthy;
#endif
}

static void crashIfDue() {
#if TEST_MODE == 2
  if (millis() < CRASH_AFTER_MS) return;
  Serial.println("[TEST] crashing now");
  Serial.flush();
  abort();
#endif
}

void setup() {
  Serial.begin(115200);
  delay(200);
  printStatus();

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    crashIfDue();
    delay(100);
  }
  Serial.println("[TEST] WiFi connected");

  fngin.setDebug(true);
  fngin.setFirmwareInfo(TEST_FIRMWARE_VERSION, TARGET_BOARD, TARGET_MODEL);
  fngin.setOtaHealthCheck(healthCheck);
  fngin.on(FngEvent::Init, [](Inits &) { serverReady = true; });
  fngin.onOTAStatus([](const char *status, const char *message) {
    Serial.printf("[OTA] %s: %s\n", status, message);
  });

  fngin.begin();
}

void loop() {
  fngin.loop();
  crashIfDue();

  static unsigned long lastPrint = 0;
  if (millis() - lastPrint >= 10000UL) {
    lastPrint = millis();
    printStatus();
  }

  switch (Serial.read()) {
    case 'u':
      Serial.printf("[TEST] performOTA accepted=%d\n", fngin.performOTA() ? 1 : 0);
      break;
    case 'r':
      ESP.restart();
      break;
    default:
      break;
  }
}
