#ifndef FNG_COMPAT_H
#define FNG_COMPAT_H

// Naming: library functions, namespaces and variables use the fng_* prefix;
// internal macros (include guards, queue/OTA/E2EE/audio/buffer/error-code
// constants) use FNG_*. Firmngin* classes and file names keep their names.
// FIRMNGIN_* macros a user can set stay: keys.h, sketch, -D build flags,
// CMake/Kconfig (SERVER_ADDR, SERVER_PORT, NO_TLS,
// DEV_NO_TLS, API_BASE_URL, OTA_BASE_URL, AUDIO_STREAM_BASE_URL,
// FIRMWARE_VERSION, FIRMWARE_TARGET_BOARD, FIRMWARE_TARGET_MODEL,
// HAS_OTA_FIRMWARE_PUBLIC_KEY, FACTORY_SERIAL, VERSION) and any other tunable
// guarded by #if !defined (DISPENSE_MAX_ITEMS, MQTT_CLIENT_DEFAULT_BUFFER_SIZE).
// Old FMSG_ERR_* and FIRMNGIN_I2S_* names remain as compatibility aliases.
// Events are FngEvent members and topic suffixes FNG_PATH_*. Their old unprefixed
// names (PAYMENTS, INIT, PATH_PAYMENT, ...) stay available to existing sketches;
// define FIRMNGIN_NO_LEGACY_NAMES to drop them when one collides.

// Framework compat layer: one source tree compiles under Arduino-ESP32 (core 2.x
// on IDF 4.4, core 3.x on IDF 5.1+) and under pure ESP-IDF 5.x, with a small
// host (native test) fallback.
//
//   ARDUINO defined        -> Arduino build
//   ESP_PLATFORM defined   -> ESP build (IDF constants/features enabled)
//   neither defined        -> host build for native unit tests
//
// Text is FngText (fng_text.h) in all three. Core code calls the fng_* helpers
// below rather than its Arduino-shaped methods, which exist for sketches.

#include <stdarg.h>
#include "fng_text.h"

// Documented name from before FngText existed.
using FString = FngText;

inline int fng_toInt(const FngText &s) { return static_cast<int>(s.toInt()); }
inline float fng_toFloat(const FngText &s) { return s.toFloat(); }
inline int fng_indexOf(const FngText &s, const char *needle, int from = 0)
{
    return needle == nullptr || from < 0 ? -1 : s.indexOf(needle, static_cast<size_t>(from));
}
inline int fng_indexOf(const FngText &s, char needle, int from = 0)
{
    return from < 0 ? -1 : s.indexOf(needle, static_cast<size_t>(from));
}
inline int fng_lastIndexOf(const FngText &s, char needle) { return s.lastIndexOf(needle); }
inline FngText fng_substring(const FngText &s, int from, int to = -1)
{
    if (from < 0)
        from = 0;
    if (to < 0)
        return s.substring(static_cast<size_t>(from));
    return from >= to ? FngText() : s.substring(static_cast<size_t>(from), static_cast<size_t>(to));
}
inline bool fng_startsWith(const FngText &s, const char *prefix)
{
    return prefix != nullptr && strncmp(s.c_str(), prefix, strlen(prefix)) == 0;
}
inline bool fng_endsWith(const FngText &s, const char *suffix) { return s.endsWith(suffix); }
inline bool fng_equalsIgnoreCase(const FngText &a, const FngText &b) { return a.equalsIgnoreCase(b); }
inline FngText fng_trim(const FngText &s)
{
    FngText out = s;
    out.trim();
    return out;
}
inline FngText fng_toUpperCase(const FngText &s)
{
    FngText out = s;
    out.toUpperCase();
    return out;
}
inline char fng_charAt(const FngText &s, size_t i) { return s.charAt(i); }
inline bool fng_append(FngText &s, const char *data, size_t len) { return s.append(data, len); }
inline FngText fng_replace_all(const FngText &s, const char *from, const char *to)
{
    if (from == nullptr || to == nullptr || from[0] == '\0')
        return s;
    FngText out;
    out.reserve(s.length());
    const size_t fromLen = strlen(from);
    size_t start = 0;
    int found;
    while ((found = s.indexOf(from, start)) >= 0)
    {
        out.append(s.c_str() + start, static_cast<size_t>(found) - start);
        out.append(to, strlen(to));
        start = static_cast<size_t>(found) + fromLen;
    }
    out.append(s.c_str() + start, s.length() - start);
    return out;
}

// WebSocket scheme validation/normalization for the audio stream gateway.
// These only classify URLs supplied by provisioning/server policy; no client
// here opens an insecure socket. Semgrep sees bare "ws://" literals, hence the
// scoped suppression.
inline bool fng_isPlainWsScheme(const FngText &s) { return fng_startsWith(s, "ws://"); } // nosemgrep: javascript.lang.security
inline bool fng_isSecureWsScheme(const FngText &s) { return fng_startsWith(s, "wss://"); }
inline bool fng_isWsScheme(const FngText &s) { return fng_isSecureWsScheme(s) || fng_isPlainWsScheme(s); }
inline bool fng_isSecureWsSchemeC(const char *u) { return u != nullptr && strncmp(u, "wss://", 6) == 0; }
inline bool fng_isPlainWsSchemeC(const char *u) { return u != nullptr && strncmp(u, "ws://", 5) == 0; } // nosemgrep: javascript.lang.security
inline bool fng_isWsSchemeC(const char *u) { return fng_isSecureWsSchemeC(u) || fng_isPlainWsSchemeC(u); }
inline FngText fng_streamScheme(bool secure) { return secure ? FngText("wss://") : FngText("ws://"); } // nosemgrep: javascript.lang.security

#if defined(ARDUINO)

inline unsigned long fng_now_ms() { return millis(); }
inline void fng_delay_ms(unsigned long ms) { delay(ms); }
inline void fng_restart() { ESP.restart(); }

class FngSerialBridge
{
public:
    static void print(const char *v) { Serial.print(v); }
    static void print(const FngText &v) { Serial.print(v); }
    static void print(int v) { Serial.print(v); }
    static void print(unsigned int v) { Serial.print(v); }
    static void print(long v) { Serial.print(v); }
    static void print(unsigned long v) { Serial.print(v); }
    static void print(float v) { Serial.print(v); }
    static void print(double v) { Serial.print(v); }
    static void print(char v) { Serial.print(v); }
    static void println(const char *v) { Serial.println(v); }
    static void println(const FngText &v) { Serial.println(v); }
    static void println(int v) { Serial.println(v); }
    static void println(unsigned int v) { Serial.println(v); }
    static void println(long v) { Serial.println(v); }
    static void println(unsigned long v) { Serial.println(v); }
    static void println(float v) { Serial.println(v); }
    static void println(double v) { Serial.println(v); }
    static void println(char v) { Serial.println(v); }
    static void println() { Serial.println(); }
    // LIMITATION: 256-byte printf cap, raise it if a debug line is cut off
    static void printf(const char *fmt, ...)
    {
        va_list args;
        va_start(args, fmt);
        char buf[256];
        vsnprintf(buf, sizeof(buf), fmt, args);
        va_end(args);
        Serial.print(buf);
    }
};

// Serial-free logging facade: Arduino routes to HardwareSerial, IDF prints to
// the default console (same shapes the core calls).
constexpr FngSerialBridge Console{}; // stateless; constexpr keeps it C++11 (inline variables need C++17)

#elif defined(ESP_PLATFORM) // ESP timers/tasks exist only here

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_timer.h>
#include <esp_system.h>

inline unsigned long fng_now_ms() { return static_cast<unsigned long>(esp_timer_get_time() / 1000ULL); }
inline void fng_delay_ms(unsigned long ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }
inline void fng_restart() { esp_restart(); }

class FngSerialBridge
{
public:
    static void print(const char *v) { printf("%s", v ? v : ""); }
    static void print(const FngText &v) { printf("%s", v.c_str()); }
    static void print(int v) { printf("%d", v); }
    static void print(unsigned int v) { printf("%u", v); }
    static void print(long v) { printf("%ld", v); }
    static void print(unsigned long v) { printf("%lu", v); }
    static void print(float v) { printf("%g", static_cast<double>(v)); }
    static void print(double v) { printf("%g", v); }
    static void print(char v) { printf("%c", v); }
    static void println(const char *v) { printf("%s\n", v ? v : ""); }
    static void println(const FngText &v) { printf("%s\n", v.c_str()); }
    static void println(int v) { printf("%d\n", v); }
    static void println(unsigned int v) { printf("%u\n", v); }
    static void println(long v) { printf("%ld\n", v); }
    static void println(unsigned long v) { printf("%lu\n", v); }
    static void println(float v) { printf("%g\n", static_cast<double>(v)); }
    static void println(double v) { printf("%g\n", v); }
    static void println(char v) { printf("%c\n", v); }
    static void println() { printf("\n"); }
    static void printf(const char *fmt, ...)
    {
        va_list args;
        va_start(args, fmt);
        ::vprintf(fmt, args); // uncapped, same shape Serial.printf has on Arduino
        va_end(args);
    }
};

// Serial-free logging facade: Arduino routes to HardwareSerial, IDF prints to
// the default console (same shapes the core calls).
constexpr FngSerialBridge Console{}; // stateless; constexpr keeps it C++11 (inline variables need C++17)

#else // host build for native unit tests

inline unsigned long fng_now_ms() { return 0UL; }
inline void fng_delay_ms(unsigned long) {}
inline void fng_restart() {}

// Native tests exercise logic, not the serial line — route Console to stdout
// (same shapes as the IDF branch) so headers that log compile unchanged.
class FngSerialBridge
{
public:
    static void print(const char *v) { printf("%s", v ? v : ""); }
    static void print(const FngText &v) { printf("%s", v.c_str()); }
    static void print(int v) { printf("%d", v); }
    static void print(unsigned int v) { printf("%u", v); }
    static void print(long v) { printf("%ld", v); }
    static void print(unsigned long v) { printf("%lu", v); }
    static void print(float v) { printf("%g", static_cast<double>(v)); }
    static void print(double v) { printf("%g", v); }
    static void print(char v) { printf("%c", v); }
    static void println(const char *v) { printf("%s\n", v ? v : ""); }
    static void println(const FngText &v) { printf("%s\n", v.c_str()); }
    static void println(int v) { printf("%d\n", v); }
    static void println(unsigned int v) { printf("%u\n", v); }
    static void println(long v) { printf("%ld\n", v); }
    static void println(unsigned long v) { printf("%lu\n", v); }
    static void println(float v) { printf("%g\n", static_cast<double>(v)); }
    static void println(double v) { printf("%g\n", v); }
    static void println(char v) { printf("%c\n", v); }
    static void println() { printf("\n"); }
    static void printf(const char *fmt, ...)
    {
        va_list args;
        va_start(args, fmt);
        ::vprintf(fmt, args);
        va_end(args);
    }
};
constexpr FngSerialBridge Console{}; // stateless; constexpr keeps it C++11 (inline variables need C++17)

#endif // ARDUINO

#if defined(ESP_PLATFORM) // shared HTTP transport config (Arduino + pure IDF)

#include <esp_http_client.h>
inline bool fng_http_insecure_supported()
{
#if defined(CONFIG_ESP_TLS_SKIP_SERVER_CERT_VERIFY) && CONFIG_ESP_TLS_SKIP_SERVER_CERT_VERIFY
    return true;
#else
    return false;
#endif
}

// Callers validate insecure mode against the SDK before constructing a client.
inline esp_http_client_config_t fng_http_config(const char *url,
                                                const char *activeServiceCA,
                                                const char *clientCert,
                                                const char *privateKey,
                                                bool insecure,
                                                int bufferBytes = 2048)
{
    esp_http_client_config_t config = {};
    config.url = url;
    config.cert_pem = insecure ? nullptr : activeServiceCA;
    config.skip_cert_common_name_check = insecure;
    config.client_cert_pem = clientCert;
    config.client_key_pem = privateKey;
    config.buffer_size = bufferBytes;
    config.buffer_size_tx = 1024;
    config.timeout_ms = 10000;
    return config;
}

#endif // ESP_PLATFORM

#endif // FNG_COMPAT_H
