#pragma once
#include <string.h>
#include <stdint.h>

namespace fng_gateway {
constexpr int qos = 1;
constexpr bool retain = false;

inline bool fresh(uint32_t reported, uint32_t now)
{
    return static_cast<uint32_t>(now - reported) < 180000U;
}

// Only a correlated response may establish or replace a session.
// Unsolicited binding changes must belong to the established session.
inline bool acceptRoutes(const char *active, const char *pending, const char *session, const char *reply)
{
    if (!active || !pending || !session || !*session || !reply) return false;
    if (*reply) return strcmp(pending, reply) == 0;
    return *active && strcmp(active, session) == 0;
}

inline bool acceptCommand(const char *active, const char *session, bool seen)
{
    return active && *active && session && strcmp(active, session) == 0 && !seen;
}
}
