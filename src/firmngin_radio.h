#pragma once
#include "fng_compat.h"
#include <esp_random.h>
#include <esp_system.h>
#include <mbedtls/md.h>

// Pairing v1 authenticates cleartext frames. A route key is scoped to one
// gateway and binding revision. Each handshake adds fresh nonces from both peers.
namespace fng_radio {
using Sender = bool (*)(const char *);
constexpr size_t capacity = 224;

inline bool validField(const char *s, bool pin) {
    if (!s || !*s) return false;
    for (; *s; ++s) {
        if (pin ? (*s < '0' || *s > '9') : (*s < 32 || *s > 126)) return false;
    }
    return true;
}

inline FngText nonce() {
    char buf[25];
    snprintf(buf, sizeof(buf), "%08lx%08lx%08lx", (unsigned long)esp_random(),
             (unsigned long)esp_random(), (unsigned long)esp_random());
    return FngText(buf);
}

inline FngText mac(const FngText &key, const FngText &body) {
    const auto *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    uint8_t bytes[32];
    if (!md || !key.length() || !body.length() ||
        mbedtls_md_hmac(md, (const uint8_t *)key.c_str(), key.length(),
                        (const uint8_t *)body.c_str(), body.length(), bytes) != 0) return "";
    char hex[65];
    for (size_t i = 0; i < 32; ++i) snprintf(hex + 2*i, 3, "%02x", bytes[i]);
    return FngText(hex);
}

inline bool send(Sender out, const FngText &key, const FngText &body) {
    FngText tag = mac(key, body);
    if (tag.length() != 64 || body.length() + 33 >= capacity) return false;
    FngText frame = body + " " + fng_substring(tag, 0, 32);
    return frame.length() == body.length() + 33 && out(frame.c_str());
}

inline bool verify(const FngText &key, const FngText &frame, FngText &body) {
    int pos = fng_lastIndexOf(frame, ' ');
    if (pos < 1 || frame.length() != (size_t)pos + 33) return false;
    body = fng_substring(frame, 0, pos);
    FngText tag = mac(key, body);
    if (tag.length() != 64) return false;
    volatile uint8_t diff = 0;
    for (int i = 0; i < 32; ++i) diff = diff | (tag[i] ^ frame[pos+1+i]);
    return diff == 0;
}

inline bool number(const FngText &s, uint32_t &out) {
    if (!s.length() || s.length() > 10) return false;
    uint64_t n = 0;
    for (size_t i = 0; i < s.length(); ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        n = n * 10 + s[i] - '0';
    }
    if (!n || n > UINT32_MAX) return false;
    out = (uint32_t)n;
    return true;
}

// Each direction has its own sequence space and allowed frame types.
struct Session {
    FngText key;
    uint32_t tx = 0, rx = 0;
    bool transmit(Sender out, const FngText &id, const FngText &payload) {
        if (tx == UINT32_MAX || key.length() != 64) return false;
        return send(out, key, id + " " + FngText(++tx) + " " + payload);
    }
    bool receive(const FngText &frame, const FngText &id, const char *allowed, FngText &payload) {
        FngText body;
        if (key.length() != 64 || !verify(key, frame, body) ||
            !fng_startsWith(body, (id + " ").c_str())) return false;
        int end = fng_indexOf(body, ' ', (int)id.length()+1);
        uint32_t seq;
        if (end < 0 || !number(fng_substring(body, id.length()+1, end), seq) || seq <= rx) return false;
        payload = fng_substring(body, end+1);
        if (!payload.length() || !strchr(allowed, payload[0])) return false;
        rx = seq;
        return true;
    }
};
}
