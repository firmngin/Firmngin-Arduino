/*
 * Firmngin Device Billing Example
 *
 * Handles payment callbacks (pending, success, postpaid, and prepaid orders).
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

void setupStates()
{
  // Payment flow: handles both pending and success
  fngin.on(FngEvent::Payments, [](Payments &p) {
    if (p.isPending()) {
      Serial.println("Payment pending...");
    }
    if (p.isSuccess()) {
      Serial.println("Payment success!");
    }
    if (p.isPostPaid()) {
        Serial.println("Postpaid order ready!");
    }

    if (p.isPrePaid()) {
        Serial.println("Prepaid order update!");
    }
    Serial.print("Item:  "); Serial.println(p.itemTitle());
    Serial.print("Price: "); Serial.println(p.price());
    Serial.print("Order: "); Serial.println(p.orderId());
    Serial.print("Quantity: "); Serial.println(p.quantity());
  });

  // Device status handler
  fngin.on(FngEvent::DeviceStatus, [](DeviceState state) {
    Serial.println("Device status received");
    Serial.println(state.getPayload());
  });

  // Pending payment handler (raw)
  fngin.on(FngEvent::PendingPayment, [](DeviceState state) {
    Serial.println("Payment pending received");
    Serial.println(state.getPayload());
  });
}

void setup()
{
  Serial.begin(115200);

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

  // Setup state handlers BEFORE begin()
  setupStates();

  // Enable debug output
  fngin.setDebug(true);

  
  // Initialize connection
  fngin.begin();
}

void loop()
{
  fngin.loop();
}
