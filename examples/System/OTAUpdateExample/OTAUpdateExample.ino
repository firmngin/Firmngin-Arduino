/*
 * Firmngin OTA Update Example
 *
 * Server-triggered update: press the OTA button on the dashboard, the trigger
 * is pushed over MQTT, the library downloads, verifies, and installs the
 * firmware, then the device reboots. No polling code is needed — the callback
 * below only reports progress.
 *
 * Setup:
 * 1. Download keys.h for your device from the Firmngin dashboard and put it in this sketch folder
 * 2. Update WiFi credentials below
 * 3. Upload and run
 *
 * Prerequisites (supplied by the provisioning bundle, or set manually in keys.h):
 *   - OTA_FIRMWARE_PUBLIC_KEY  RSA public key used to verify the firmware signature
 *   - SERVICE_CA_CERT          CA used for the HTTPS OTA endpoint
 * Missing either one makes the library report "failed" and skip the download.
 *
 * website: https://firmngin.dev
 * author: (Arif) Firmngin.dev
 */

#include <Arduino.h>
#include <firmngin.h>

#include <WiFi.h>

const char *ssid     = "YOUR_SSID";
const char *password = "YOUR_PASSWORD";

Firmngin fngin(DEVICE_ID, DEVICE_KEY);

void setup() {
  Serial.begin(115200);

  // Connect WiFi
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) delay(500);
  Serial.println("WiFi connected");


  // Set firmware info (version, board, model).
  // target_board is auto-detected; target_model must match what the backend has
  // registered for this device, otherwise no update is ever offered.
  fngin.setFirmwareInfo("1.0.0", "ESP32", "esp32:esp32:esp32");

  // Observing only. The install is started by the trigger pushed from the
  // dashboard: triggered -> downloading -> installing -> installed -> rebooting.
  fngin.onOTAStatus([](const char *status, const char *message) {
    Serial.print("[OTA] ");
    Serial.print(status);
    Serial.print(": ");
    Serial.println(message);
  });

  // Optional OTA health check (commented example): confirm the new image only
  // when this callback returns true after the 60 s grace period. Set the flag
  // once WiFi and the MQTT session are up (server INIT arrives), and clear it
  // on any error. False keeps the image pending so the bootloader can revert.
  // Leaving it unset keeps the default 60 s-uptime confirmation.
  // static bool otaHealthy = false;
  // fngin.setOtaHealthCheck([](void *ctx) {
  //   return *static_cast<bool *>(ctx);
  // }, &otaHealthy);
  // fngin.on(FngEvent::Init, [](Inits &) { otaHealthy = true; });
  // // On a runtime error: otaHealthy = false;

  fngin.begin();
}

void loop() {
  // Required: the download, verification and install all run from here.
  fngin.loop();
}
