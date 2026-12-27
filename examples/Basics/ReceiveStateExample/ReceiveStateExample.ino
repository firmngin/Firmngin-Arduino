/*
 * Firmngin Receive Entity Example
 *
 * Control two active HIGH relays and a PWM LED. Report the applied levels
 *
 * Setup:
 * 1. Download keys.h for your device from the Firmngin dashboard and put it in this sketch folder
 * 2. Update WiFi credentials below
 * 3. Configure digital outputs 2 and 4 and analog output 5 in the dashboard
 * 4. Check your board pin assignments before uploading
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

// Dashboard GPIO commands use decimal pin numbers.
Entity relay1(2);
Entity relay2(4);
Entity led(5);
int brightness = 0;

ON_ENTITY(relay1, [](EntityCommand &cmd) {
  digitalWrite(2, cmd.value() == "1" ? HIGH : LOW);
});

ON_ENTITY_READ(relay1, []() {
  return digitalRead(2) == HIGH;
});

ON_ENTITY(relay2, [](EntityCommand &cmd) {
  digitalWrite(4, cmd.value() == "1" ? HIGH : LOW);
});

ON_ENTITY(led, [](EntityCommand &cmd) {
  brightness = constrain(cmd.value().toInt(), 0, 255);
  analogWrite(5, brightness);
});

// Report the applied PWM setting, not measured light intensity.
ON_ENTITY_READ(led, []() { return brightness; });

// Custom callback for complex logic (using string key)
ON_ENTITY_S("status", [](EntityCommand &cmd)
            {
  Serial.print("Status entity received: ");
  Serial.println(cmd.value()); });

void setup()
{
  Serial.begin(115200);
  pinMode(2, OUTPUT);
  pinMode(4, OUTPUT);
  digitalWrite(2, LOW);
  digitalWrite(4, LOW);
  analogWrite(5, brightness);

  // Instance registration is an alternative to ON_ENTITY_READ.
  fngin.onEntityRead("4", []() { return digitalRead(4) == HIGH; });

  // Connect to WiFi
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");

  while (WiFi.status() != WL_CONNECTED)
  {
    delay(500);
    Serial.print(".");
  }

  Serial.println("\nWiFi connected!");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());

  // Keep local levels on reconnect. Set true to apply INIT to all three outputs.
  fngin.setSyncOnConnect(false);
  fngin.begin();
}

void loop()
{
  fngin.loop();
}
