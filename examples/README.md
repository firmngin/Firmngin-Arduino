# Firmngin Examples

This folder contains examples for using the Firmngin library.

Entity examples publish an initial snapshot after `ON_INIT`, then only values that differ from the last successful push. The backend keeps the last entity state, so periodic heartbeats are unnecessary and cost usage. Sensor sampling and image capture intervals do not require publishing unchanged entity values.

## Setup

1. **Use the shared library**: Include `<firmngin.h>` from the root `src/` folder; do not copy library files into each example
2. **Put keys.h**: Download `keys.h` for your device from the Firmngin dashboard and put it in the sketch folder
3. **Configure WiFi**: Update WiFi credentials in the example
4. **Upload and test**: Use PlatformIO or Arduino IDE to compile and upload

## MQTT

Platform MQTT (`begin()` / `loop()`) and the optional second broker (`mqttClient()`) use the ESP-MQTT client built into the ESP32 Arduino core; no extra MQTT library is needed.

## MQTT only (without Firmngin)

If you only need MQTT to your own broker (without `DEVICE_ID`, `DEVICE_KEY`, `begin()`, entities, or payments), call `esp_mqtt_client` directly:

```cpp
#include <mqtt_client.h>

esp_mqtt_client_config_t cfg = {};
cfg.broker.address.hostname = "mqtt.example.com";
cfg.broker.address.port = 1883;
esp_mqtt_client_handle_t client = esp_mqtt_client_start(
    esp_mqtt_client_init(&cfg));
```

- Do **not** `#include <firmngin.h>` and do not construct `Firmngin`.
- See **MqttOnlyExample** for a complete sketch.

## Examples

Sketches are grouped by category folder: `examples/<Group>/<Sketch>/<Sketch>.ino`, so Arduino IDE shows them as `File > Examples > Firmngin > <Group> > <Sketch>`.

### Basics

- **BasicExample**: Shows basic DeviceState usage, simple MQTT message handling. Good starting point for beginners.
- **BatchStateExample**: Push a batch of state entities in one call.
- **PushStateExample**: Push state entities to the platform.
- [ReceiveStateExample](Basics/ReceiveStateExample/ReceiveStateExample.ino) controls two active HIGH relays and reports the applied PWM brightness.
- [RelayReadbackExample](Basics/RelayReadbackExample/RelayReadbackExample.ino) uses two active LOW relays. Change `RESTORE_FROM_DASHBOARD` to compare local startup levels with server restore on reconnect.
- **SensorExample**: DHT22 sensor: `pushEntity()` and `pushBatchEntities()`.

### Connectivity

- [GatewayDiscovery](Connectivity/GatewayDiscovery/GatewayDiscovery.ino) runs a gateway with an ESP-NOW discovery menu. Start EspNowSubDevice, then send `help`, `scan`/`start`, `list`, `bound`, `sync`, `stop`/`pause` or `clear` at 115200 baud with a newline. Nearby IDs are listed as numbers such as `[1]`; type a number to pair that device. If the child is not pairing yet, hold BOOT (GPIO 0) 1 s on the child within 60 s. The dashboard can unpair them.

- **MqttOnlyExample**: Standalone MQTT via ESP-MQTT from the ESP32 core (no `Firmngin`, no device credentials). WiFi + TLS (`setInsecure` demo), connect + LWT, QoS 1 subscribe, publish, manual reconnect.
- **MqttClientExample**: Firmngin platform MQTT (`begin` / `loop`) plus a second broker via `mqttClient()` on the same ESP-MQTT stack; covers `mqttClientPrepare`, buffer size, insecure, transport, LWT, QoS subscribe, `mqttClientLoop`, manual reconnect, and `mqttClientDisconnect`.
- **EthernetExample**: Runs Firmngin over SPI Ethernet instead of WiFi.
- [GatewayRelayExample](Connectivity/GatewayRelayExample/GatewayRelayExample.ino): Connects a sub device through this gateway with `ChildNode`: readings, commands and online status. The sub device is simulated.
- [EspNowGateway](Connectivity/EspNowGateway/EspNowGateway.ino) and [EspNowSubDevice](Connectivity/EspNowSubDevice/EspNowSubDevice.ino) use two ESP32 boards. The child scans the channels allowed by its configured country.

#### Checking an ESP-NOW pair

1. Create a Gateway and an unassigned Sub Device in the same workspace and mode. Add Analog Input 1 and Digital Output 4 to the child.
2. Put the gateway's `keys.h` in its sketch folder and the child's own `keys.h` (only `DEVICE_ID` and `DEVICE_KEY`) in the child sketch folder. Only the gateway needs WiFi. Hardware pairing uses the child’s `DEVICE_ID`.
3. Open both serial monitors at 115200. After the gateway connects, hold BOOT on each board for one second within the same 60-second window. Adjust GPIO 0 for boards with a different button. Discovery alone must not authorize a child. Wait for `Gateway authenticated` on the child, then check for 25.0–29.9 °C readings every 5 seconds.
4. Toggle output 4 once. Check the child LED and serial output, then look for `Child ACK received` on the gateway. The ACK reports a GPIO write and does not measure the physical LED.
5. Disconnect the child and repeat while the route is still online. Expect a send failure or a timeout after four seconds. If already offline, the backend may reject the command before delivery. No new confirmation should appear.
6. Choose **Unpair**, then check that the old route stops forwarding readings. The node returns to discovery on a signed disconnect or after 75 seconds without a heartbeat response. Reboot the node and check that it still requires a fresh handshake. Pair to another gateway in the same workspace and mode, then verify only the new gateway relays readings.

These sketches require pairing-enabled firmware at both ends and a backend that supports hardware pairing challenges. They authenticate cleartext messages with a fresh session and sequence counters. Use a test LED only. An ACK proves the sketch applied the GPIO write. One command per child can be pending. These examples use numeric pins and printable ASCII values that fit a single frame.

### Media

- **AudioStreamExample**: Audio stream over the WSS stream path (vendored websocket client on core 3.x).
- **AudioInputStreamExample**: Button-controlled audio input stream.
- **CameraUploadExample**: Camera capture + upload.
- **GenericCameraExample**: Generic camera integration.

### System

- **OTAUpdateExample**: OTA firmware update with `checkOTA()` / `performOTA()`, async download progress via `onOTAStatus()`, manual trigger via button or backend entity command, periodic auto-check.
- **CloudLogExample**: Cloud logging.
- **GPSTrackerExample**: GPS tracking with TinyGPS++ and `pushLocation()`; sends `lat`/`lon` every 10 s, optional `accuracy()`, `alt()`, `speed()`. Compatible with NEO-6M, NEO-8M, and similar GPS modules.

### DeviceBilling
- **DeviceBillingExample**: Device billing / payment flow.
- **VendingMachineExample**: Serial-debug vending flow only (no entities, no GPIO): `ON_INIT` prints service vs vending mode, `ON_DISPENSES` prints the SKU array from `/dp`, `ON_PAYMENTS` logs payment events. Requires device Business Mode = Vending.
- **DisplayPINExample**: PIN display example.
- **TerminalQR**: Terminal QR payment flow.
- **ActiveSessionEndExample**: Simple `ON_ACTIVE_SESSION` usage; also available as `fngin.on(FngEvent::ActiveSession, ...)`. Ends current session with `s.endSession()` using device-side entity logic.

### Factory

- **BasicFleetFactory**: Generic firmware for mass production (factory line / fleet batch). No `keys.h`; identity injected via `firmngin-factory unit provision`. Build with `-DFIRMNGIN_FACTORY_SERIAL=1` (`platformio.ini` or Arduino IDE `build_opt.h`). Factory serial protocol v3 advertises `service_ca` and `service_endpoint` through the `FNGIN_HELLO` handshake; rebuild the merged factory image after updating the library. Upload `.bin` as Master Fleet Firmware, then flash + provision each unit.

## keys.h setup

Download `keys.h` for the device from the Firmngin dashboard and put it in the sketch folder. The generated file carries `DEVICE_ID` / `DEVICE_KEY`, `FIRMNGIN_SERVER_ADDR` / `FIRMNGIN_SERVER_PORT`, `FIRMNGIN_TIMEZONE` (whole-hour GMT offset from the device owner's profile timezone, default 7), the client certificate/private key, `CA_CERT`, `SERVICE_CA_CERT`, and the OTA firmware verifier key. It is ready to compile; do not edit validation mode manually.

For manual development without the dashboard, start from `src/keys.h.template` (placeholders plus optional defines such as `FIRMNGIN_TIMEZONE`).

Without `keys.h`, the library will show an error and refuse to connect.
