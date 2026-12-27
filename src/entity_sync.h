#pragma once
#include "fng_compat.h"
#include <cstdint>
#include <cstring>
#include <set>

// Accessed only from the application loop. MQTT session IDs identify the
// connection that received a packet, even if a handler blocks across reconnect.
class FngConnectSync
{
    bool enabled = false;
    bool pending = false;
    bool armed = false;
    uint32_t session = 0;
    uint32_t started = 0;
    std::set<FngText> skip;

public:
    bool restoresOutputs() const { return enabled; }

    void setSyncOnConnect(bool restore)
    {
        enabled = restore;
        if (!enabled) pending = false;
    }

    void connected(uint32_t current, uint32_t now)
    {
        if (session != current) skip.clear();
        session = current;
        started = now;
        pending = enabled;
        armed = true;
    }

    void command(uint32_t current, const FngText &key)
    {
        if (!enabled) return;
        // A command may already be queued before the loop requests INIT.
        if (current != session) {
            session = current;
            pending = false;
            armed = false;
            skip.clear();
            skip.insert(key);
        } else if (pending || !armed) {
            skip.insert(key);
        }
    }

    bool takeInit(uint32_t current, uint32_t now)
    {
        if (!pending || current != session) return false;
        pending = false;
        return now - started < 5000U;
    }

    bool output(const FngText &key, int type, const char *raw, FngText &value)
    {
        // INIT types encode direction in the tens digit and value type in units.
        if (!enabled || !raw || !((type >= 21 && type <= 25) ||
                                  (type >= 41 && type <= 45))) return false;
        if (type % 10 == 1) {
            if (!strcmp(raw, "true") || !strcmp(raw, "1")) value = "1";
            else if (!strcmp(raw, "false") || !strcmp(raw, "0")) value = "0";
            else return false;
        } else {
            value = raw;
        }
        return skip.insert(key).second;
    }
};
