#ifndef FNG_IDENTITY_H
#define FNG_IDENTITY_H

#include "fng_compat.h"

// Fallback broker when neither keys.h (FIRMNGIN_SERVER_ADDR/PORT), the identity
// file nor setBrokerServer() provides one. Single source for the library.
#ifndef DEFAULT_MQTT_SERVER
#define DEFAULT_MQTT_SERVER "asia-jkt1.firmngin.dev"
#endif
#ifndef DEFAULT_MQTT_PORT
#define DEFAULT_MQTT_PORT 58884
#endif

struct FirmnginIdentityRecord
{
    FngText deviceId;
    FngText deviceKey;
    FngText decryptor;
    FngText tlsMode;
    FngText fingerprintHex;
    FngText caCert;
    FngText serviceCaCert;
    FngText clientCert;
    FngText privateKey;
    FngText brokerAddr;
    int brokerPort = 0;
    FngText apiBaseUrl;
    FngText otaBaseUrl;
    // Audio gateway endpoint and the token for this device's stream. Both are
    // optional: a device without them still derives an endpoint from the gateway base.
    FngText audioStreamUrl;
    FngText audioStreamToken;
};

namespace FirmnginIdentity
{
    bool isProvisioned();
    bool load(FirmnginIdentityRecord &out);
    bool save(const FirmnginIdentityRecord &record);
    bool clear();
    void pollSerialProvision();
}

#endif
