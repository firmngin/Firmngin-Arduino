# Firmngin Arduino Library

<p align="center">
  <img src="https://github.com/firmngin/Firmngin-Arduino/blob/main/logo.png?raw=true" alt="Firmngin" width="96">
</p>

Connect an ESP32 to [Firmngin](https://firmngin.dev) over Wi-Fi or Ethernet with mTLS. Send readings, handle dashboard commands, update firmware over the air, and use it as a gateway that relays sub devices.

## Install

- **Arduino IDE**: Search for **firmngin** in Library Manager or install the [release ZIP](https://github.com/firmngin/Firmngin-Arduino/releases) via **Sketch → Include Library → Add .ZIP Library**.
- **PlatformIO**: Add `firmngin/firmngin` to `lib_deps` in `platformio.ini`.

The Core 3 audio examples use a [4 MB partition table](partitions.csv) with two 1,792 KiB OTA slots and 384 KiB for LittleFS. If your device uses the smaller default slots, back up LittleFS and flash the new table and firmware over USB. An OTA update alone cannot resize the slots.

## Quick start

1. Open [BasicExample](examples/Basics/BasicExample/BasicExample.ino) or copy the sketch below.
2. In the dashboard, go to **Devices → Device Registry**, select your device, and open **Secrets → Keys (keys.h) → Download File**.
3. Place `keys.h` beside the sketch. The library includes it automatically. **Keep it out of version control** because it contains the device private key.
4. Set your Wi-Fi credentials. Match entity key `1` and GPIO `2` to your dashboard and wiring.
5. Upload the sketch and open Serial Monitor at **115200 baud**. Once connected, send `1` from the dashboard to set the output HIGH or `0` to set it LOW.

### Basic example

```cpp
#include <Arduino.h>
#include <firmngin.h>
#include <WiFi.h>

const char *ssid = "YOUR_SSID";
const char *password = "YOUR_PASSWORD";

Firmngin fngin(DEVICE_ID, DEVICE_KEY);
Entity relay1(1);
const uint8_t RELAY1_PIN = 2;

ON_ENTITY(relay1, [](EntityCommand &cmd) {
  digitalWrite(RELAY1_PIN, cmd.value() == "1" ? HIGH : LOW);
});

void setup() {
  Serial.begin(115200);
  pinMode(RELAY1_PIN, OUTPUT);

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
  }

  fngin.setDebug(true);
  fngin.setFirmwareInfo("1.0.0", "ESP32", "esp32:esp32:esp32");
  fngin.begin();
}

void loop() {
  fngin.loop();
}
```

## Documentation

- [Firmngin Arduino docs](https://firmngin.dev/docs/libraries/arduino) · [Example sketches](examples/README.md)
- [Developer guide and API reference](docs/arduino.md): provisioning, diagnostics, entities, media, OTA, and Device Billing
- [Relay state on reconnect](docs/entity-readback.md) · [Gateway and sub devices](docs/gateway-relay.md)

[MIT License](LICENSE)
