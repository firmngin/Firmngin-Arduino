/*
 * Firmngin GPS Tracker Example
 *
 * Minimal GPS tracker sending lat/lon via pushLocation().
 *
 * Setup:
 * 1. Download keys.h for your device from the Firmngin dashboard and put it in this sketch folder
 * 2. Update WiFi credentials below
 * 3. Wire the GPS module on Serial2 (NEO-6M, NEO-8M, etc.)
 * 4. Upload and run
 *
 * Hardware: ESP32 + GPS module (NEO-6M, NEO-8M, etc.) on Serial2
 * Dependencies: TinyGPS++ by Mikal Hart (PlatformIO: mikalhart/TinyGPSPlus)
 *
 * website: https://firmngin.dev
 * author: (Arif) Firmngin.dev
 */

#include <firmngin.h>

#include <WiFi.h>
#define GPS_BAUD 9600
#define gpsSerial Serial2

#include <TinyGPS++.h>

// WiFi credentials
const char *ssid = "YOUR_SSID";
const char *password = "YOUR_PASSWORD";

TinyGPSPlus gps;

Firmngin fngin(DEVICE_ID, DEVICE_KEY);

unsigned long lastPublish = 0;
const unsigned long publishInterval = 10000;  // 10 seconds

void setup() {
  Serial.begin(115200);
  gpsSerial.begin(GPS_BAUD);
  delay(1000);

  // Connect to WiFi
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("\nWiFi connected!");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());

  fngin.setDebug(true);

  fngin.setFirmwareInfo("0.0.0", "ESP32", "esp32:esp32:esp32");
  fngin.begin();

  Serial.println("Waiting for GPS...");
}

void loop() {
  fngin.loop();

  // Feed GPS data
  while (gpsSerial.available())
    gps.encode(gpsSerial.read());

  if (!initReceived || !gps.location.isValid()) return;

  // Compare the same six decimals that are sent to the backend.
  String lat(gps.location.lat(), 6);
  String lon(gps.location.lng(), 6);
  char buffer[192];
  firmngin_json::ArrayBuilder batch(buffer, sizeof(buffer));
  batch.reset();

  // The backend keeps the last entity state. Periodic heartbeats cost usage.
  if (lat != lastPushedLat && !batch.add("lat", lat.c_str())) return;
  if (lon != lastPushedLon && !batch.add("lon", lon.c_str())) return;
  if (batch.count() > 0 && fngin.updateEntities(batch.build())) {
    lastPushedLat = lat;
    lastPushedLon = lon;
    Serial.print("Location sent: ");
    Serial.print(lat);
    Serial.print(", ");
    Serial.println(lon);
  }
}
