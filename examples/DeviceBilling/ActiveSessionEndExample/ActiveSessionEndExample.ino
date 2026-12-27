/*
 * Firmngin Active Session End Example
 *
 * Simple device-local session end using fngin.on(FngEvent::ActiveSession, ...).
 *
 * Setup:
 * 1. Download keys.h for your device from the Firmngin dashboard and put it in this sketch folder
 * 2. Update WiFi credentials below
 * 3. Upload and run
 *
 * website: https://firmngin.dev
 * author: (Arif) Firmngin.dev
 */

#include <firmngin.h>

#include <WiFi.h>

const char *ssid = "YOUR_SSID";
const char *password = "YOUR_PASSWORD";

Entity energyKwh("energy_kwh");

Firmngin fngin(DEVICE_ID, DEVICE_KEY);

void setup()
{
  Serial.begin(115200);
  delay(1000);

  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("\nWiFi connected!");

  fngin.setDebug(true);
  fngin.on(FngEvent::ActiveSession, [](ActiveSession &s) {
    if (s.entity(energyKwh).toFloat() >= 10.0) {
      s.endSession();
    }
  });

  fngin.begin();
}

void loop()
{
  fngin.loop();
}
