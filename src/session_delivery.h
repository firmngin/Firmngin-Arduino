#pragma once
#include <stdint.h>
#include <string.h>

namespace fng_session {
inline bool deliver(const char *topic, bool retained, uint32_t received, uint32_t current,
                    bool connected, uint32_t ageMs)
{
    const char *suffix = strrchr(topic, '/');
    const bool command = strstr(topic, "/rs/") || strstr(topic, "/gw/") ||
                         (suffix && strcmp(suffix, "/init") == 0);
    if (!command) return true;
    return connected && received == current && !retained && ageMs < 15000U;
}
}
