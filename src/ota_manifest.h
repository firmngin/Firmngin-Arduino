#ifndef FNG_OTA_MANIFEST_H
#define FNG_OTA_MANIFEST_H

// Pure OTA-manifest validation helpers shared by the ESP build and the native
// (host) unit tests. No Arduino or IDF headers beyond the compat layer.

#include "fng_compat.h"
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include "json.h"

// Default key id for setOTAFirmwarePublicKey(). Override at build time to name
// the key that pairs with the default publisher PEM.
#if !defined(FIRMNGIN_OTA_KEY_ID)
#define FIRMNGIN_OTA_KEY_ID "default"
#endif

// Stable failure prefixes: operators and dashboards key off the first token.
#define FNG_OTA_ERR_MANIFEST_INVALID "OTA_MANIFEST_INVALID: Manifest fields are missing or invalid"
#define FNG_OTA_ERR_MANIFEST_KEY_UNKNOWN "OTA_MANIFEST_KEY_UNKNOWN: Manifest signing key is not trusted"
#define FNG_OTA_ERR_MANIFEST_SIGNATURE_INVALID "OTA_MANIFEST_SIGNATURE_INVALID: Manifest signature is invalid"
#define FNG_OTA_ERR_MANIFEST_TARGET_MISMATCH "OTA_MANIFEST_TARGET_MISMATCH: Manifest target does not match this device"
#define FNG_OTA_ERR_SECURITY_VERSION_ROLLBACK "OTA_SECURITY_VERSION_ROLLBACK: Manifest security version is lower than installed"
#define FNG_OTA_ERR_MANIFEST_ID_MISMATCH "OTA_MANIFEST_ID_MISMATCH: Manifest firmware id does not match the requested firmware"

// Bounded multi-key trust store. The default publisher key
// (setOTAFirmwarePublicKey / FIRMNGIN_OTA_KEY_ID) always occupies one slot, so
// at most FNG_OTA_MAX_EXTRA_TRUSTED_KEYS additional keys fit under the total
// cap of FNG_OTA_MAX_TRUSTED_KEYS (4).
#define FNG_OTA_MAX_TRUSTED_KEYS 4
#define FNG_OTA_MAX_EXTRA_TRUSTED_KEYS (FNG_OTA_MAX_TRUSTED_KEYS - 1)
#define FNG_OTA_TRUSTED_KEY_ID_MAX 64
#define FNG_OTA_TRUSTED_KEY_PEM_MAX 4096

struct OtaTrustedKey
{
    const char *keyId;
    const char *publicKeyPem;
};

struct FirmnginOtaManifest
{
    FngText id;
    FngText version;
    FngText sha256;
    // v2 signed-manifest fields; empty/zero for a v1 response.
    FngText board;
    FngText model;
    FngText keyId;
    FngText minVersion;
    uint64_t size = 0;
    uint32_t securityVersion = 0;
    uint32_t protocol = 0;
};

struct FirmnginOtaManifestV2
{
    FirmnginOtaManifest manifest;
    FngText canonical;
    FngText signature;
};

enum class FirmnginOtaManifestResult { Available, UpToDate, Invalid };
enum class FirmnginOtaManifestV2Parse { NotV2, Parsed, Invalid };

// Signature verification is injected so the ESP build uses mbedtls while the
// native tests can supply a reference verifier without linking mbedtls.
typedef bool (*FngOtaManifestSignatureVerifier)(const char *publicKeyPem,
                                                const FngText &canonical,
                                                const FngText &signatureBase64);

inline bool otaHeaderMatches(const char *key, const char *expected)
{
    return key != nullptr && expected != nullptr && strcasecmp(key, expected) == 0;
}

inline bool isValidOTAHash(const FngText &hash)
{
    if (hash.length() != 64)
        return false;
    for (size_t i = 0; i < hash.length(); ++i)
    {
        const char c = fng_charAt(hash, i);
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
              (c >= 'A' && c <= 'F')))
            return false;
    }
    return true;
}

inline bool isValidFirmwareID(const char *id)
{
    if (id == nullptr || strlen(id) != 36)
        return false;
    for (size_t i = 0; i < 36; ++i)
    {
        if (i == 8 || i == 13 || i == 18 || i == 23)
        {
            if (id[i] != '-')
                return false;
            continue;
        }
        const char c = id[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
              (c >= 'A' && c <= 'F')))
            return false;
    }
    return true;
}

// RFC 3986 unreserved percent-encoding for the manifest query string, bounded
// by the caller-provided buffer.
inline bool appendOTAQueryParameter(char *query, size_t capacity, size_t &length,
                                    const char *name, const FngText &value)
{
    static const char hex[] = "0123456789ABCDEF";
    const size_t nameLength = strlen(name);
    const size_t separatorLength = length == 0 ? 0 : 1;
    if (length + separatorLength + nameLength + 1 >= capacity)
        return false;
    if (separatorLength > 0)
        query[length++] = '&';
    memcpy(query + length, name, nameLength);
    length += nameLength;
    query[length++] = '=';

    for (size_t i = 0; i < value.length(); ++i)
    {
        const uint8_t c = static_cast<uint8_t>(fng_charAt(value, i));
        const bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                                (c >= '0' && c <= '9') || c == '-' || c == '.' ||
                                c == '_' || c == '~';
        const size_t encodedLength = unreserved ? 1 : 3;
        if (length + encodedLength >= capacity)
            return false;
        if (unreserved)
        {
            query[length++] = static_cast<char>(c);
        }
        else
        {
            query[length++] = '%';
            query[length++] = hex[c >> 4];
            query[length++] = hex[c & 0x0F];
        }
    }
    query[length] = '\0';
    return true;
}

inline FirmnginOtaManifestResult fng_parse_ota_manifest(const FngText &body,
                                                           FirmnginOtaManifest &out)
{
    out = FirmnginOtaManifest();
    fng_json::Parser parser(body.c_str(), body.length());
    char id[64] = {}, version[256] = {}, sha[128] = {};
    const size_t idLength = parser.getString("firmware_id", id, sizeof(id));
    if (idLength == 0)
    {
        size_t length = 0;
        const char *data = parser.getRaw("data", length);
        return data != nullptr && length == 4 && memcmp(data, "null", 4) == 0
                   ? FirmnginOtaManifestResult::UpToDate
                   : FirmnginOtaManifestResult::Invalid;
    }
    const size_t versionLength = parser.getString("version", version, sizeof(version));
    const size_t shaLength = parser.getString("sha256", sha, sizeof(sha));
    if (idLength != 36 || !isValidFirmwareID(id) || versionLength == 0 ||
        versionLength >= sizeof(version) - 1 || shaLength != 64 || !isValidOTAHash(sha))
        return FirmnginOtaManifestResult::Invalid;
    out.id = id;
    out.version = version;
    out.sha256 = sha;
    return FirmnginOtaManifestResult::Available;
}

// Parses a bare JSON unsigned integer without the int width/overflow limits
// of Parser::getInt(); rejects signs, fractions, exponents and >20 digits.
inline bool fng_ota_parse_bare_uint(const fng_json::Parser &parser, const char *key,
                                    uint64_t &out)
{
    size_t length = 0;
    const char *raw = parser.getRaw(key, length);
    if (raw == nullptr || length == 0 || length > 20)
        return false;
    uint64_t value = 0;
    const uint64_t maxValue = ~static_cast<uint64_t>(0);
    for (size_t i = 0; i < length; ++i)
    {
        const char c = raw[i];
        if (c < '0' || c > '9')
            return false;
        const uint64_t digit = static_cast<uint64_t>(c - '0');
        if (value > (maxValue - digit) / 10)
            return false;
        value = value * 10 + digit;
    }
    out = value;
    return true;
}

inline bool fng_ota_read_manifest_string(const fng_json::Parser &parser, const char *key,
                                         bool allowEmpty, char *buffer, size_t capacity,
                                         FngText &out)
{
    if (!parser.has(key) || capacity < 2)
        return false;
    size_t rawLength = 0;
    const char *raw = parser.getRaw(key, rawLength);
    if (raw == nullptr || rawLength == 0 || raw[0] != '"')
        return false;
    const size_t length = parser.getString(key, buffer, capacity);
    if (length == 0 && !allowEmpty)
        return false;
    if (length >= capacity - 1)
        return false; // Truncated field: too long.
    out = FngText(buffer);
    return true;
}

// Parses the contract=2 signed-manifest response shape. Returns NotV2 when the
// response has no v2 fields so callers can fall back to the legacy parser.
// A response carrying only one of manifest_canonical/signature is Invalid:
// v2-shaped fields are never accepted without a signature.
inline FirmnginOtaManifestV2Parse fng_parse_ota_manifest_v2(const FngText &body,
                                                            FirmnginOtaManifestV2 &out)
{
    out = FirmnginOtaManifestV2();
    fng_json::Parser parser(body.c_str(), body.length());
    const bool hasCanonical = parser.has("manifest_canonical");
    const bool hasSignature = parser.has("signature");
    if (!hasCanonical && !hasSignature)
        return FirmnginOtaManifestV2Parse::NotV2;
    if (!hasCanonical || !hasSignature)
        return FirmnginOtaManifestV2Parse::Invalid;

    char canonical[1024] = {};
    char signature[1024] = {};
    const size_t canonicalLength = parser.getString("manifest_canonical", canonical, sizeof(canonical));
    const size_t signatureLength = parser.getString("signature", signature, sizeof(signature));
    if (canonicalLength == 0 || canonicalLength >= sizeof(canonical) - 1 ||
        signatureLength == 0 || signatureLength >= sizeof(signature) - 1)
        return FirmnginOtaManifestV2Parse::Invalid;

    fng_json::Parser signedJson(canonical, canonicalLength);
    char field[256] = {};
    FirmnginOtaManifest manifest;
    if (!fng_ota_read_manifest_string(signedJson, "firmware_id", false, field, sizeof(field), manifest.id) ||
        !isValidFirmwareID(manifest.id.c_str()) ||
        !fng_ota_read_manifest_string(signedJson, "version", false, field, sizeof(field), manifest.version) ||
        !fng_ota_read_manifest_string(signedJson, "sha256", false, field, sizeof(field), manifest.sha256) ||
        !isValidOTAHash(manifest.sha256) ||
        !fng_ota_read_manifest_string(signedJson, "board", false, field, sizeof(field), manifest.board) ||
        !fng_ota_read_manifest_string(signedJson, "model", false, field, sizeof(field), manifest.model) ||
        !fng_ota_read_manifest_string(signedJson, "key_id", false, field, sizeof(field), manifest.keyId) ||
        !fng_ota_read_manifest_string(signedJson, "min_version", true, field, sizeof(field), manifest.minVersion) ||
        manifest.keyId.length() > FNG_OTA_TRUSTED_KEY_ID_MAX)
        return FirmnginOtaManifestV2Parse::Invalid;

    uint64_t protocol = 0, securityVersion = 0, size = 0;
    if (!fng_ota_parse_bare_uint(signedJson, "protocol", protocol) || protocol != 1 ||
        !fng_ota_parse_bare_uint(signedJson, "security_version", securityVersion) ||
        securityVersion == 0 || securityVersion > 0xFFFFFFFFULL ||
        !fng_ota_parse_bare_uint(signedJson, "size", size) || size == 0)
        return FirmnginOtaManifestV2Parse::Invalid;

    manifest.protocol = static_cast<uint32_t>(protocol);
    manifest.securityVersion = static_cast<uint32_t>(securityVersion);
    manifest.size = size;
    out.manifest = manifest;
    out.canonical = canonical;
    out.signature = signature;
    return FirmnginOtaManifestV2Parse::Parsed;
}

inline const char *fng_ota_find_trusted_key(const OtaTrustedKey *keys, size_t count,
                                            const char *keyId)
{
    if (keys == nullptr || keyId == nullptr || keyId[0] == '\0')
        return nullptr;
    for (size_t i = 0; i < count; ++i)
    {
        if (keys[i].keyId != nullptr && keys[i].publicKeyPem != nullptr &&
            strcmp(keys[i].keyId, keyId) == 0)
            return keys[i].publicKeyPem;
    }
    return nullptr;
}

// Checks trust-store membership, target match, anti-rollback and the signature
// over the exact canonical bytes. Returns nullptr on success and fills `out`;
// otherwise returns one of the stable FNG_OTA_ERR_* messages.
inline const char *fng_ota_verify_manifest_v2(const FirmnginOtaManifestV2 &parsed,
                                              const OtaTrustedKey *trustedKeys, size_t trustedKeyCount,
                                              const FngText &board, const FngText &model,
                                              uint32_t storedSecurityVersion,
                                              FngOtaManifestSignatureVerifier verifySignature,
                                              FirmnginOtaManifest &out,
                                              const char *requiredFirmwareId = nullptr,
                                              bool allowBoardAlias = false,
                                              bool *boardAlias = nullptr)
{
    out = FirmnginOtaManifest();
    if (boardAlias != nullptr)
        *boardAlias = false;
    const FirmnginOtaManifest &manifest = parsed.manifest;
    const char *keyPem = fng_ota_find_trusted_key(trustedKeys, trustedKeyCount, manifest.keyId.c_str());
    if (keyPem == nullptr)
        return FNG_OTA_ERR_MANIFEST_KEY_UNKNOWN;
    if (requiredFirmwareId != nullptr && strcmp(manifest.id.c_str(), requiredFirmwareId) != 0)
        return FNG_OTA_ERR_MANIFEST_ID_MISMATCH;
    if (allowBoardAlias)
    {
        // Dashboard-registered board ("arduino") can differ from the sketch's
        // reported board ("ESP32"); the server already validates both. A model
        // mismatch on a non-empty device model still refuses.
        if (model.length() > 0 && manifest.model != model)
            return FNG_OTA_ERR_MANIFEST_TARGET_MISMATCH;
        if (manifest.board != board && boardAlias != nullptr)
            *boardAlias = true;
    }
    else if (manifest.board != board || manifest.model != model)
    {
        return FNG_OTA_ERR_MANIFEST_TARGET_MISMATCH;
    }
    if (manifest.securityVersion < storedSecurityVersion)
        return FNG_OTA_ERR_SECURITY_VERSION_ROLLBACK;
    if (verifySignature == nullptr || parsed.canonical.length() == 0 ||
        parsed.signature.length() == 0 ||
        !verifySignature(keyPem, parsed.canonical, parsed.signature))
        return FNG_OTA_ERR_MANIFEST_SIGNATURE_INVALID;
    out = manifest;
    return nullptr;
}

inline bool fng_ota_manifest_query(const FngText &board, const FngText &model,
                                   const FngText &version, uint32_t securityVersion,
                                   const char *firmwareId, FngText &path)
{
    char query[512] = {};
    char digits[16] = {};
    snprintf(digits, sizeof(digits), "%lu", static_cast<unsigned long>(securityVersion));
    size_t length = 0;
    if ((board.length() && !appendOTAQueryParameter(query, sizeof(query), length, "target_board", board)) ||
        (model.length() && !appendOTAQueryParameter(query, sizeof(query), length, "target_model", model)) ||
        !appendOTAQueryParameter(query, sizeof(query), length, "current_version", version) ||
        !appendOTAQueryParameter(query, sizeof(query), length, "contract", FngText("2")) ||
        !appendOTAQueryParameter(query, sizeof(query), length, "security_version", FngText(digits)) ||
        (firmwareId != nullptr && firmwareId[0] != '\0' &&
         !appendOTAQueryParameter(query, sizeof(query), length, "firmware_id", FngText(firmwareId))))
        return false;
    path = FngText("/manifest?") + query;
    return true;
}

inline bool fng_ota_manifest_path(const FngText &board, const FngText &model,
                                       const FngText &version, uint32_t securityVersion,
                                       FngText &path)
{
    return fng_ota_manifest_query(board, model, version, securityVersion, nullptr, path);
}

// Explicit install path (dashboard trigger / checkOTA + performOTA): asks the
// server for the signed manifest of exactly this artifact.
inline bool fng_ota_trigger_manifest_path(const FngText &board, const FngText &model,
                                          const FngText &version, uint32_t securityVersion,
                                          const FngText &firmwareId, FngText &path)
{
    if (firmwareId.length() == 0)
        return false;
    return fng_ota_manifest_query(board, model, version, securityVersion, firmwareId.c_str(), path);
}

// True once no OTA byte arrived for longer than the stall budget. Unsigned
// subtraction is wrap-safe against millis()/esp_timer tick overflow.
inline bool otaStallExceeded(unsigned long nowMs, unsigned long lastByteMs, unsigned long budgetMs)
{
    return nowMs - lastByteMs > budgetMs;
}

#endif // FNG_OTA_MANIFEST_H
