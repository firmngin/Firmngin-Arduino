#pragma once
#include "fng_compat.h"
#include "json.h"
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>

// Global registrations are copied on begin(). Instance registrations win.
class FngEntityReaders
{
    using Reader = std::function<bool(FngText &)>;
    std::map<FngText, Reader> readers;
    FngText cursor;
    uint32_t session = 0;
    uint32_t since = 0;
    bool pending = false;
    bool waitingForInit = false;
    bool sampled = false;
    unsigned failures = 0;

    // ArrayBuilder reserves two bytes per character for escaping. Exclude
    // controls requiring six-byte escapes or unsupported by older cores.
    static bool safeText(const FngText &text)
    {
        for (size_t i = 0; i < text.length(); ++i) {
            const unsigned char c = text[i];
            if (c < 32 && c != '\n' && c != '\r' && c != '\t') return false;
        }
        return true;
    }

    static bool encode(bool value, FngText &out)
    {
        out = value ? "1" : "0";
        return true;
    }

    static bool encode(const char *value, FngText &out)
    {
        if (!value) return false;
        out = value;
        return true;
    }

    static bool encode(double value, FngText &out)
    {
        if (!std::isfinite(value)) return false;
        out = FngText(value, 4);
        return true;
    }

    static bool encode(float value, FngText &out) { return encode(double(value), out); }

    template<class T>
    static bool encode(const T &value, FngText &out)
    {
        out = FngText(value);
        return true;
    }

public:
    static FngEntityReaders &defaults()
    {
        static FngEntityReaders registry;
        return registry;
    }

    void loadDefaults()
    {
        const auto &entries = defaults().readers;
        readers.insert(entries.begin(), entries.end());
    }

    template<class Callback>
    void onEntityRead(const char *key, Callback callback)
    {
        if (!key || !*key) return;
        readers[FngText(key)] = [callback](FngText &out) mutable {
            return encode(callback(), out);
        };
    }

    void connected(uint32_t current, uint32_t now)
    {
        session = current;
        since = now;
        cursor = "";
        pending = !readers.empty();
        waitingForInit = true;
        sampled = false;
        failures = 0;
    }

    void initialized(uint32_t current)
    {
        if (current != session || !waitingForInit) return;
        waitingForInit = false;
        // A late init handler may have changed outputs after the fallback.
        if (sampled) {
            cursor = "";
            pending = true;
        }
    }

    bool due(uint32_t current, uint32_t now) const
    {
        return pending && session == current &&
               (sampled ? now - since >= 1100U : !waitingForInit || now - since >= 5000U);
    }

    // Read only registered providers. A full packet defers the next key to
    // the next telemetry window. Never replay serialized values after a retry.
    template<size_t Capacity, class Remember, class Publish>
    void batch(uint32_t current, uint32_t now, uint64_t timestamp, Remember remember, Publish publish)
    {
        // Firmware info may already have used the first telemetry window.
        if (!due(current, now) || now - since < 1100U) return;
        char packet[Capacity];
        const int prefix = snprintf(packet, Capacity, "{\"t\":%llu,\"readback\":true,\"items\":",
                                    static_cast<unsigned long long>(timestamp));
        if (prefix < 0 || static_cast<size_t>(prefix) + 4 >= Capacity) return;
        fng_json::ArrayBuilder items(packet + prefix, Capacity - prefix - 1);
        items.reset();
        const FngText start = cursor;
        since = now;
        sampled = true;
        auto it = readers.upper_bound(cursor);
        for (; it != readers.end(); ++it) {
            FngText value;
            if (it->second(value) && safeText(it->first) && safeText(value)) {
                if (items.add(it->first.c_str(), value.c_str())) {
                    remember(it->first, value);
                } else if (items.count()) {
                    break;
                }
                // An item too large for an empty packet cannot block later keys.
            }
            cursor = it->first;
        }
        pending = it != readers.end();
        if (!items.count()) return;
        items.build();
        const size_t end = strlen(packet);
        packet[end] = '}';
        packet[end + 1] = '\0';
        if (!publish(packet) && ++failures < 3) {
            cursor = start;
            pending = true;
        } else {
            failures = 0;
        }
    }

    // Server restore mode continues to confirm each output separately.
    bool next(uint32_t current, uint32_t now, FngText &key, FngText &value)
    {
        if (!due(current, now)) return false;
        auto it = readers.upper_bound(cursor);
        if (it == readers.end()) {
            pending = false;
            return false;
        }
        since = now;
        sampled = true;
        cursor = it->first;
        key = cursor;
        return it->second(value);
    }

    bool has(const FngText &key) const { return readers.count(key) != 0; }

    bool afterCommand(const FngText &key, const FngText &requested, FngText &out) const
    {
        // Never substitute the request for a failed hardware reading.
        if (has(key)) return read(key, out);
        out = requested;
        return true;
    }

    bool read(const FngText &key, FngText &out) const
    {
        auto it = readers.find(key);
        return it != readers.end() && it->second(out);
    }
};

#define FNG_READ_JOIN_IMPL(a, b) a##b
#define FNG_READ_JOIN(a, b) FNG_READ_JOIN_IMPL(a, b)
#define ON_ENTITY_READ(entity, ...) \
    static const bool FNG_READ_JOIN(_fngin_reader_, __LINE__) = ([]() { \
        FngEntityReaders::defaults().onEntityRead((entity).key().c_str(), __VA_ARGS__); \
        return true; })();
