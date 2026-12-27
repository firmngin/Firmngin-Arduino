#ifndef FNG_GATEWAY_H
#define FNG_GATEWAY_H
#include "fng_compat.h"
#include <stdint.h>
#include <functional>
#include <vector>

struct GatewayRoute {
    FngText localDeviceId;
    FngText deviceId;
    int64_t routeVersion = 0;
};

// Values remain JSON, preserving booleans, numbers and structured entity values.
struct GatewayChildCommand {
    FngText commandId;
    FngText localDeviceId;
    int64_t routeVersion = 0;
    FngText key;
    FngText valueJson;
    int64_t expiresAt = 0;
};

using GatewayRoutesCallback = std::function<void(const std::vector<GatewayRoute> &)>;
using GatewayCommandCallback = std::function<void(const GatewayChildCommand &)>;
#endif
