/*
 * Firmngin Basic Example
 *
 * Shows basic usage of the DeviceState.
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

// WiFi credentials
const char *ssid = "YOUR_SSID";
const char *password = "YOUR_PASSWORD";

Firmngin fngin(DEVICE_ID, DEVICE_KEY);

// Entity objects as key references
Entity relay1(1);

const uint8_t RELAY1_PIN = 2;

// Register callbacks for entity objects
ON_ENTITY(relay1, [](EntityCommand &cmd) {
  digitalWrite(RELAY1_PIN, cmd.value() == "1" ? HIGH : LOW);
});

void setup()
{
  Serial.begin(115200);

  pinMode(RELAY1_PIN, OUTPUT);

  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("\nWiFi connected!");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());

  // Enable debug output
  fngin.setDebug(true);

  fngin.setFirmwareInfo("1.0.0", "ESP32", "esp32:esp32:esp32");

  
  // Entity command echo is on by default (disable with setReportEntityCommands(false)).

  // Initialize connection
  fngin.begin();
}

void loop()
{
  fngin.loop();
}
