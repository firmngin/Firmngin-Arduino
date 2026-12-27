/*
 * Firmngin Terminal QR Example
 *
 * Request or cancel a QRIS payment using complete serial input lines.
 *
 * Setup:
 * 1. Download keys.h for your device from the Firmngin dashboard and put it in this sketch folder
 * 2. Update WiFi credentials below
 * 3. Bind the device to a merchant and set Business Mode = Terminal
 * 4. Upload and select Newline or Both NL & CR in Serial Monitor
 *
 * Flow:
 * 1. Connect WiFi + Firmngin
 * 2. Type an IDR amount (e.g. 2000) then Enter to request a QR
 * 3. Type 'c' + Enter to cancel the QR this device has open
 * 4. The /qr response clears the display on paid / expired / canceled / idle
 *
 * website: https://firmngin.dev
 * author: (Arif) Firmngin.dev
 */

#include <Arduino.h>
#include <firmngin.h>
#include "TerminalInput.h"

#include <WiFi.h>

const char *ssid = "YOUR_SSID";
const char *password = "YOUR_PASSWORD";

Firmngin fngin(DEVICE_ID, DEVICE_KEY);

ON_INIT(init){
  Serial.print("Terminal mode: ");
  Serial.println(init.isTerminalMode() ? "yes" : "no");

  Serial.println();
  Serial.println("Enter the Amount (in IDR) to create a QR, 'c' to cancel.");
}

void setup(){
  Serial.begin(115200);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED){
    delay(500);
    Serial.print(".");
  }

  fngin.onTerminalQR([](TerminalQR &qr){
    if (qr.isPending() && qr.qrString.length() > 0){
      Serial.println("--- QRIS ---");
      Serial.print("QR: ");
      Serial.println(qr.qrString);
      Serial.print("Amount: ");
      Serial.println(qr.amount);
      Serial.print("Order ID:");
      Serial.println(qr.orderCode);
    } else if (qr.hasError()){
      Serial.print("Rejected: ");
      Serial.println(qr.status);
    } else if (qr.isPaid() || qr.isFailed() || qr.isIdle()){
      Serial.print("Status ");
      Serial.println(qr.status);
    }
  });

  fngin.setDebug(true);
  fngin.begin();
}

void loop()
{
  fngin.loop();
  static TerminalInput input;
  auto result = TerminalInput::Pending;
  for (int remaining = Serial.available(); remaining > 0 && result == TerminalInput::Pending; --remaining) {
    const int byteRead = Serial.read();
    if (byteRead < 0)
      return;
    result = input.push(static_cast<char>(byteRead));
  }
  if (result == TerminalInput::Pending)
    return;
  if (result == TerminalInput::Rejected) {
    Serial.println("Invalid or oversized line. Enter the amount again.");
    return;
  }
  FngText line(input.text());
  line.trim();
  if (line.isEmpty())
    return;
  if (line == "c"){
    Serial.println(fngin.cancelTerminalQR() ? "Cancel requested" : "Cancel failed");
    return;
  }
  const char *error = fngin.setAmountTerminalQR(line);
  Serial.println(error ? error : "QR requested");
}
