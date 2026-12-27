/*
 * Firmngin Cloud Debug Log Example
 *
 * fngin.print / fngin.println / fngin.printf work like Serial.print /
 * Serial.println / Serial.printf AFTER fngin.begin(): every line is echoed
 * to Serial for local debugging AND buffered, then shipped to the cloud over
 * the platform MQTT connection from loop(). Lines printed BEFORE begin()
 * are intentionally no-ops — early setup messages belong to Serial, print
 * those with Serial.print as usual.
 *
 * Setup:
 * 1. Download keys.h for your device from the Firmngin dashboard and put it in this sketch folder
 * 2. Update WiFi credentials below
 * 3. Upload and run
 *
 * website: https://firmngin.dev
 * author: (Arif) Firmngin.dev
 */

#include <Arduino.h>
#include <firmngin.h>

#include <WiFi.h>

const char *ssid = "YOUR_SSID";
const char *password = "YOUR_PASSWORD";

Firmngin fngin(DEVICE_ID, DEVICE_KEY);

const uint8_t LED_PIN = 2;

void setup()
{
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);

  // Before begin(): fngin.print is a no-op — use Serial for early setup logs.
  Serial.println("early setup (Serial only)...");

  fngin.setFirmwareInfo("1.0.0", "ESP32", "esp32:esp32:esp32");
  fngin.begin();

  // From here on every call goes to Serial AND the cloud (buffered until the
  // MQTT session is up, order kept; ring drops beyond capacity).
  fngin.printf("booted, version=%s\n", FIRMNGIN_VERSION);

  WiFi.begin(ssid, password);
  fngin.print("connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    fngin.print(".");
  }
  fngin.printf(" connected, ip=%s\n", WiFi.localIP().toString().c_str());
}

unsigned long lastBeat = 0;

void loop()
{
  fngin.loop();

  unsigned long now = millis();
  if (now - lastBeat >= 10000UL) {
    lastBeat = now;
    fngin.printf("heartbeat uptime=%lu dropped=%u\n", (unsigned long)now,
                 (unsigned)fngin.cloudLogDropped());
  }
}
