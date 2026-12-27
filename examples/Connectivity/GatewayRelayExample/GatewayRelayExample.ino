/*
 * Firmngin Gateway Relay Example
 *
 * Connects a sub device through this gateway: its readings go to the dashboard
 * and dashboard commands come back to it. The sub device is simulated here.
 *
 * Setup:
 * 1. Download keys.h for your device from the Firmngin dashboard and put it in this sketch folder
 * 2. Update the WiFi credentials below
 * 3. Follow the Dashboard section, then upload and run
 *
 * Dashboard:
 * - Create this device with Device type Gateway
 * - Use an existing test route and replace greenhouse-1 below with its local ID.
 *   To pair new boards, use EspNowGateway and EspNowSubDevice first.
 * - Give the sub device two entities: GPIO Pin 1 (Analog Input) for the
 *   temperature and GPIO Pin 4 (Digital Output) for the pump
 *
 * Notes:
 * Pin numbers belong to the sub device in the dashboard, not to this board.
 * Replace the two simulated functions with ESP-NOW, LoRa, RS485 or any other link.
 *
 * website: https://firmngin.dev
 * author: (Arif) Firmngin.dev
 */

#include <WiFi.h>
#include <firmngin.h>

const char *ssid = "YOUR_SSID";
const char *password = "YOUR_PASSWORD";

Firmngin fngin(DEVICE_ID, DEVICE_KEY);

ChildNode greenhouse(fngin, "greenhouse-1"); // Existing test route only
Entity temperature(1);
Entity pump(4);

// Simulated: read the sub device over your local link.
float readTemperature()
{
  return 25.0 + random(0, 50) / 10.0;
}

// Simulated: send the command and return true only when the sub device did it.
bool switchPump(bool on)
{
  Serial.printf("Pump %s\n", on ? "ON" : "OFF");
  return true;
}

void setup()
{
  Serial.begin(115200);

  greenhouse.onEntity(pump, [](ChildCommand &cmd) {
    return switchPump(cmd.isOn());
  });

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) delay(500);

  fngin.begin();
}

void loop()
{
  fngin.loop();

  static unsigned long lastReading = 0;
  if (millis() - lastReading >= 5000) {
    lastReading = millis();
    greenhouse.pushEntity(temperature, readTemperature());
  }
}
