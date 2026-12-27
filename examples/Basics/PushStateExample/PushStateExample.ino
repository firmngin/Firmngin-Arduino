/*
 * Firmngin Push State Example
 *
 * Shows pushEntity() and pushBatchEntities() to send entity data to the server.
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

// WiFi credentials
const char *ssid = "YOUR_SSID";
const char *password = "YOUR_PASSWORD";

Firmngin fngin(DEVICE_ID, DEVICE_KEY);

String status = "READY";
String lastPushedStatus;
int lastPushedSensor = 0;
bool statusPushed = false;
bool sensorPushed = false;
bool initReceived = false;

ON_INIT(init) {
  if (!init.isValid()) return;
  initReceived = true;
  statusPushed = false;
  sensorPushed = false;
}

void setup()
{
  Serial.begin(115200);
  delay(1000);

  Serial.println("=== Push State Example ===");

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

  if (!initReceived) return;

  // Method 1: Direct pushEntity (every 10 seconds)
  if (millis() - lastManualPush >= 10000) {
    lastManualPush = millis();
    fngin.pushEntity("uptime", millis() / 1000);
    Serial.println("Manual push: uptime");
  }

  // Method 2: Batch push (every 5 seconds)
  if (millis() - lastBatchPush >= 5000) {
    lastBatchPush = millis();
    bool sent = fngin.pushBatchEntities()
      .add("sensor_a", valueA)
      .add("sensor_b", valueB)
      .add("sensor_c", valueC)
      .send();

    if (sent) {
      Serial.println("Batch pushed: sensor_a, sensor_b, sensor_c");
    }
  }

  int valueA = analogRead(A0);
  if (!sensorPushed || valueA != lastPushedSensor) {
    if (fngin.pushEntity("sensor_a", valueA)) {
      lastPushedSensor = valueA;
      sensorPushed = true;
    }
  }

  delay(500); // Sensor sampling pace; unchanged values are never published.
}
