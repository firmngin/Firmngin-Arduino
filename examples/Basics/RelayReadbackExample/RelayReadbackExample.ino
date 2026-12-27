/*
 * Firmngin Relay Readback Example
 *
 * Report two active LOW relay outputs after commands and reconnects.
 *
 * Setup:
 * 1. Download keys.h for your device from the Firmngin dashboard and put it in this sketch folder
 * 2. Update the WiFi credentials below and check the pin assignments for your board
 * 3. Configure digital outputs 4 and 5 in the dashboard, then upload the sketch
 *
 * Notes:
 * The sketch starts both outputs OFF. GPIO readback cannot verify relay contacts.
 * To compare modes, switch a relay ON and restart the board. With restore
 * enabled, the relay can turn ON again if the dashboard sends ON in INIT.
 *
 * website: https://firmngin.dev
 * author: (Arif) Firmngin.dev
 */

#include <firmngin.h>
#include <WiFi.h>

constexpr bool RESTORE_FROM_DASHBOARD = false;
constexpr int RELAY1_PIN = 4;
constexpr int RELAY2_PIN = 5;
Firmngin device(DEVICE_ID, DEVICE_KEY);
Entity relay1(4);
Entity relay2(5);

ON_ENTITY(relay1, [](EntityCommand &cmd) {
  digitalWrite(RELAY1_PIN, cmd.value() == "1" ? LOW : HIGH);
});

ON_ENTITY_READ(relay1, []() {
  return digitalRead(RELAY1_PIN) == LOW;
});

ON_ENTITY(relay2, [](EntityCommand &cmd) {
  digitalWrite(RELAY2_PIN, cmd.value() == "1" ? LOW : HIGH);
});

void setup()
{
  pinMode(RELAY1_PIN, OUTPUT);
  digitalWrite(RELAY1_PIN, HIGH);
  pinMode(RELAY2_PIN, OUTPUT);
  digitalWrite(RELAY2_PIN, HIGH);

  // Same registration as ON_ENTITY_READ, scoped to this device.
  device.onEntityRead("5", []() -> bool {
    return digitalRead(RELAY2_PIN) == LOW;
  });

  WiFi.begin("YOUR_SSID", "YOUR_PASSWORD");
  while (WiFi.status() != WL_CONNECTED) delay(500);
  // false reports both local levels in one batch on reconnect.
  // true applies the server's INIT and can turn the relays on.
  device.setSyncOnConnect(RESTORE_FROM_DASHBOARD);
  device.begin();
}

void loop()
{
  device.loop();
}
