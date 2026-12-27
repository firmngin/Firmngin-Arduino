/*
 * Firmngin Batch State Example
 *
 * Shows pushBatchEntities() to send multiple entity states at once.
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

const char *entityKeys[] = {"10", "20", "pressure", "light", "status"};
String lastPushed[5];
bool initReceived = false;
bool initialPush = true;

ON_INIT(init) {
  if (!init.isValid()) return;
  initReceived = true;
  initialPush = true;
}

void setup()
{
  Serial.begin(115200);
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

  fngin.begin();
}

void loop()
{
  fngin.loop();

  if (!initReceived) return;

    // Simulate sensor readings
    int temperature = random(20, 30);
    int humidity = random(40, 80);
    int pressure = random(980, 1020);
    int light = analogRead(A0);

    bool sent = fngin.pushBatchEntities()
      .add(10, temperature)     // int key, int value
      .add(20, humidity)        // int key, int value
      .add("pressure", pressure) // string key, int value
      .add("light", light)      // string key, int value
      .add("status", "ONLINE")  // string key, string value
      .send();                  // true when the batch was accepted

    if (sent) {
      Serial.println("Batch state sent successfully!");
    }
  }

    delay(1000);

    fngin.pushBatchEntities()
      .add(10, "ON")           // vpin 10
      .add(20, "25.5")          // vpin 20
      .add(30, "OFF")           // vpin 30
      .add(40, "100")           // vpin 40
      .send();

    delay(1000);

    fngin.pushBatchEntities()
      .add("gpio_1", "1")       // string key, string value
      .add("gpio_2", "0")       // string key, string value
      .add(50, 128)             // int key, int value (auto convert)
      .add(60, 25.5)            // int key, decimal value
      .add("temp", temperature) // string key, int value (auto convert)
      .send();

    Serial.println("\nWaiting for next batch push...");
  }

  delay(100);
}
