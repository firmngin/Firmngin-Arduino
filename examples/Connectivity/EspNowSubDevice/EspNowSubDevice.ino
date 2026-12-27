/*
 * Firmngin ESP-NOW Sub Device Example
 *
 * Sends simulated temperature and acknowledges LED commands from EspNowGateway.
 *
 * Setup:
 * 1. Download keys.h for your device from the Firmngin dashboard and put it in this sketch folder
 * 2. Use the child's own keys.h (DEVICE_ID and DEVICE_KEY only). No certificates or WiFi login are needed.
 * 3. The node scans local WiFi channels until a gateway authenticates. Open Serial Monitor at 115200.
 * 4. Select this device's number in the gateway Serial Monitor, then hold BOOT (GPIO 0) here for one second within 60 seconds.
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
#include <FirmnginNode.h>

constexpr size_t frameSize = fng_radio::capacity;
constexpr uint32_t reportInterval = 5000;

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
  // Stay on the gateway channel briefly after sending a proof so the
  // next hello can complete the normal authenticated handshake.
  static bool waiting = false;
  static uint32_t proofSent = 0;
  if (strncmp(frame, "+D ", 3) == 0) {
    waiting = true;
    proofSent = millis();
  }
  if (waiting && millis() - proofSent >= 4500UL) waiting = false;
  if (!waiting && (strncmp(frame, "H ", 2) == 0 || strncmp(frame, "+J ", 3) == 0)) {
    static uint8_t channel = 0;
    wifi_country_t country = {};
    if (esp_wifi_get_country(&country) != ESP_OK || !country.nchan) return false;
    if (channel < country.schan || ++channel >= country.schan + country.nchan) channel = country.schan;
    if (esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE) != ESP_OK) return false;
  }
  return esp_now_send(broadcastMac, (const uint8_t *)frame, strlen(frame)) == ESP_OK;
}

constexpr int ledPin = 4;
Entity temperature(1), led(ledPin);
FirmnginNode node(DEVICE_ID, DEVICE_KEY);

constexpr int pairPin = 0; // Classic ESP32 BOOT. Adjust for your board.
fng_radio::PairButton pairButton;

void setup() {
  pinMode(pairPin, INPUT_PULLUP);
  Serial.begin(115200);
  Serial.println();
  Serial.println("Firmngin ESP-NOW Sub Device");
  Serial.print("Device ID: ");
  Serial.println(DEVICE_ID);
  pinMode(ledPin, OUTPUT);
  digitalWrite(ledPin, LOW);
  startLink();
  node.onPaired([]() {
    Serial.println("Gateway authenticated");
  });
  node.onUnpaired([]() {
    Serial.println("Gateway lease expired, searching");
  });
  node.onPairingAnswer([]() {
    Serial.println("Pairing answer sent, waiting for gateway...");
  });
  node.onEntity(led, [](EntityCommand &cmd) {
    const bool on = cmd.isOn();
    digitalWrite(ledPin, on ? HIGH : LOW);
    Serial.println(on ? "LED ON" : "LED OFF");
    return true;
  });
  if (!node.begin(sendFrame, 1500)) {
    Serial.println("Node init failed");
    abort();
  }
  Serial.println("Scanning WiFi channels for a gateway...");
  Serial.println("Hold BOOT (GPIO 0) 1 s on this board when the gateway asks to pair.");
}

void loop() {
  if (pairButton.pressed(digitalRead(pairPin) == LOW, millis())) {
    if (node.isPaired()) Serial.println("Already paired. Unpair it from the dashboard first.");
    else if (node.openPairing()) Serial.println("Pairing mode open for 60 s. Select this device on the gateway.");
  }
  node.loop();
  char frame[frameSize];
  if (readFrame(frame)) node.receive(frame);
  static bool pairingWasActive = false;
  const bool pairingActive = node.pairingActive();
  if (pairingWasActive && !pairingActive && !node.isPaired())
    Serial.println("Pairing window closed. Hold BOOT 1 s to try again.");
  pairingWasActive = pairingActive;
  static uint32_t last = 0;
  if (node.isPaired() && millis() - last >= reportInterval) {
    last = millis();
    const float value = random(250, 300) / 10.0;
    if (!node.pushEntity(temperature, value)) {
      Serial.println("Reading send failed");
    } else {
      Serial.print("Temperature: ");
      Serial.println(value, 1);
    }
  }
  delay(5);
}
