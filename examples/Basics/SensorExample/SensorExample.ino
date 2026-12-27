/*
 * Firmngin Sensor Example (DHT22)
 *
 * Shows pushEntity() and pushBatchEntities() with a DHT22 sensor.
 *
 * Setup:
 * 1. Download keys.h for your device from the Firmngin dashboard and put it in this sketch folder
 * 2. Update WiFi credentials below
 * 3. Wire the DHT22 data pin to GPIO 4
 * 4. Upload and run
 *
 * website: https://firmngin.dev
 * author: (Arif) Firmngin.dev
 */

#include <firmngin.h>
#include <DHT.h>

#include <WiFi.h>

// WiFi credentials
const char *ssid = "YOUR_SSID";
const char *password = "YOUR_PASSWORD";

// DHT22 sensor
#define DHT_PIN 4
#define DHT_TYPE DHT22
DHT dht(DHT_PIN, DHT_TYPE);

Firmngin fngin(DEVICE_ID, DEVICE_KEY);

unsigned long lastBatchPush = 0;

void setup()
{
  Serial.begin(115200);
  delay(1000);

  Serial.println("=== Sensor Example (DHT22) ===");

  // Initialize DHT sensor
  dht.begin();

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
  fngin.begin();
}

void loop()
{
  fngin.loop();

  // Read DHT22 sensor
  float temp = dht.readTemperature();
  float hum = dht.readHumidity();

  // Check if read failed
  if (isnan(temp) || isnan(hum)) {
    Serial.println("Failed to read from DHT sensor!");
    delay(2000);
    return;
  }

  // Calculate heat index
  float hi = dht.computeHeatIndex(temp, hum, false);

  // Push as a batch every 5 seconds
  // Batch push is more efficient than individual pushes, especially for multiple entities.
  // Counted 1 message for every batch push, instead of 3 messages for individual pushes.
  if (millis() - lastBatchPush >= 5000) {
    lastBatchPush = millis();
    bool sent = fngin.pushBatchEntities()
      .add("temperature", temp)
      .add("humidity", hum)
      .add("heat_index", hi)
      .send();

    if (sent) {
      Serial.println("Batch pushed: temperature, humidity, heat_index");
    }
  }
}
