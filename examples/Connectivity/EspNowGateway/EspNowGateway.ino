/*
 * Firmngin ESP-NOW Gateway Example
 *
 * Relays simulated temperature and LED commands between Firmngin and EspNowSubDevice.
 *
 * Setup:
 * 1. Download keys.h for your device from the Firmngin dashboard and put it in this sketch folder
 * 2. Use the gateway credentials and update the WiFi name and password below.
 * 3. Start EspNowSubDevice and wait for the gateway to connect.
 * 4. Hold BOOT (GPIO 0) on this gateway for one second, then hold BOOT (GPIO 0) on the child within 60 seconds.
 *
 * Dashboard:
 * - Create a Gateway and Sub Device in the same workspace and mode.
 * - On the Sub Device create Analog Input 1 and Digital Output 4.
 *
 * Notes:
 * - Authenticated cleartext. Use a test LED with a resistor on child GPIO 4.
 * - Use matching pairing firmware on both ends. One outstanding command per child.
 *
 * website: https://firmngin.dev
 * author: (Arif) Firmngin.dev
 */

#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <firmngin.h>
#include <FirmnginRadioGateway.h>

const char *ssid = "YOUR_SSID";
const char *password = "YOUR_PASSWORD";

constexpr size_t frameSize = fng_radio::capacity;

const uint8_t broadcastMac[6] = {255,255,255,255,255,255};
QueueHandle_t inbox;

#if ESP_ARDUINO_VERSION_MAJOR >= 3
void receivePacket(const esp_now_recv_info_t *, const uint8_t *data, int len)
#else
void receivePacket(const uint8_t *, const uint8_t *data, int len)
#endif
{
  if (len <= 0 || len >= (int)frameSize || memchr(data, 0, len)) return;
  char line[frameSize] = {};
  memcpy(line, data, len);
  xQueueSend(inbox, line, 0);
}

void startLink() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  inbox = xQueueCreate(8, frameSize);
  if (!inbox) abort();
  ESP_ERROR_CHECK(esp_now_init());
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, broadcastMac, 6);
  peer.ifidx = WIFI_IF_STA;
  ESP_ERROR_CHECK(esp_now_add_peer(&peer));
  ESP_ERROR_CHECK(esp_now_register_recv_cb(receivePacket));
}

bool readFrame(char *frame) {
  return xQueueReceive(inbox, frame, 0) == pdTRUE;
}

bool sendFrame(const char *frame) {
  return esp_now_send(broadcastMac, (const uint8_t *)frame, strlen(frame)) == ESP_OK;
}

Firmngin fngin(DEVICE_ID, DEVICE_KEY);
FirmnginRadioGateway radio(fngin);

constexpr int pairPin = 0; // Classic ESP32 BOOT. Adjust for your board.
fng_radio::PairButton pairButton;

void setup() {
  pinMode(pairPin, INPUT_PULLUP);
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected!");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());
  startLink();
  radio.begin(sendFrame);
  fngin.begin();
}

void loop() {
  if (pairButton.pressed(digitalRead(pairPin) == LOW, millis()) && radio.openPairing()) {
    Serial.println("Pairing window open for 60 s. Hold BOOT 1 s on the child now.");
  }
  fngin.loop();
  radio.loop();
  char frame[frameSize];
  if (readFrame(frame)) radio.receive(frame);
}
