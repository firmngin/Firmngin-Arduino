# AGENTS — Firmngin Arduino Library

## Sub-Agent Delegation (wajib)
- **Selalu spawn sub-agent** untuk setiap task; agent utama = orchestrator + reviewer.
- Agent utama selalu **validasi hasil sub-agent terhadap goal** sebelum menyatakan task selesai.

## Example header standard (wajib untuk semua file di `examples/*/*/*.ino`)

Setiap example diawali SATU block comment `/* ... */` (bukan banner `/**** ... ****/`) dengan urutan:

1. Baris pertama: `* Firmngin <Nama> Example`
2. Deskripsi singkat 1–3 baris tentang apa yang ditunjukkan example.
3. Bagian `Setup:` berupa daftar bernomor. Kecuali example yang memang tidak memakai `keys.h`
   (`BasicFleetFactory` alur factory, `MqttOnlyExample` MQTT standalone), langkah 1 WAJIB persis:
   ` * 1. Download keys.h for your device from the Firmngin dashboard and put it in this sketch folder`
   lalu langkah WiFi/credential/spesifik example.
4. Bagian tambahan (opsional) SETELAH `Setup:` dengan format ` * <Section>:` datar:
   `Dashboard`, `Hardware`, `Wiring`, `Board Settings`, `Flow`, `Notes`.
5. Dua baris penutup WAJIB:
   ```
    * website: https://firmngin.dev
    * author: (Arif) Firmngin.dev
    */
   ```

Aturan isi example:

- Jangan tampilkan `fngin.setTimezone(...)` di example. Timezone dibaca library dari `keys.h`
  (`FIRMNGIN_TIMEZONE`, offset jam GMT bulat dari timezone user, fallback 7); override hanya
  kalau pengguna menulis `fngin.setTimezone(...)` sendiri di kode.
- Jangan tampilkan langkah manual "create keys.h" / "set DEVICE_ID / DEVICE_KEY in keys.h";
  `keys.h` dari dashboard sudah berisi identity, broker (`FIRMNGIN_SERVER_ADDR/PORT`),
  timezone, mTLS certs, Service CA, dan OTA verifier key.
- Jangan `#include "keys.h"` eksplisit di example — `<firmngin.h>` sudah meng-include `keys.h`
  lewat `__has_include`.
- Dokumentasi MQTT memakai ESP-MQTT bawaan core ESP32 (`esp_mqtt_client` / `mqttClient()`),
  bukan PubSubClient.
- `examples/README.md` mengikuti daftar folder example yang benar-benar ada.

Copy terinstall (`~/Documents/Arduino/libraries/firmngin`) disamakan untuk file `src/` dan
`examples/` yang diubah.
