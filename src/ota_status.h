#ifndef FNG_OTA_STATUS_H
#define FNG_OTA_STATUS_H

// Portable OTA state additions for the `otc` failure code and inventory keys
// (`oslot`, `ohw`, `obl`, `oconf`). No Arduino or IDF headers: the ESP-only
// inventory values are collected in ota.cpp behind ESP_PLATFORM.

#include <stddef.h>
#include <string.h>

// Allowed `otc` values; keep in sync with firmnginbe isValidOTAFailureCode().
#define FNG_OTA_CODE_NO_SPACE "NO_SPACE"
#define FNG_OTA_CODE_HASH_MISMATCH "HASH_MISMATCH"
#define FNG_OTA_CODE_SIGNATURE_INVALID "SIGNATURE_INVALID"
#define FNG_OTA_CODE_KEY_UNTRUSTED "KEY_UNTRUSTED"
#define FNG_OTA_CODE_TARGET_MISMATCH "TARGET_MISMATCH"
#define FNG_OTA_CODE_DOWNGRADE_REFUSED "DOWNGRADE_REFUSED"
#define FNG_OTA_CODE_HTTP_ERROR "HTTP_ERROR"
#define FNG_OTA_CODE_TIMEOUT "TIMEOUT"
#define FNG_OTA_CODE_FLASH_WRITE "FLASH_WRITE"
#define FNG_OTA_CODE_BOOT_TIMEOUT "BOOT_TIMEOUT"
#define FNG_OTA_CODE_HEALTH_CHECK_FAILED "HEALTH_CHECK_FAILED"
#define FNG_OTA_CODE_ROLLED_BACK "ROLLED_BACK"

// Wire length ceilings (excluding the NUL terminator).
#define FNG_OTA_SLOT_MAX 32
#define FNG_OTA_HW_REVISION_MAX 64
#define FNG_OTA_BOOTLOADER_MAX 32
#define FNG_OTA_CONFIRMED_VERSION_MAX 50

inline void fng_ota_copy_bounded(char *out, size_t capacity, const char *value)
{
    if (out == nullptr || capacity == 0)
        return;
    if (value == nullptr)
    {
        out[0] = '\0';
        return;
    }
    size_t length = strlen(value);
    if (length >= capacity)
        length = capacity - 1;
    memcpy(out, value, length);
    out[length] = '\0';
}

inline bool fng_ota_message_starts_with(const char *message, const char *prefix)
{
    return message != nullptr && prefix != nullptr &&
           strncmp(message, prefix, strlen(prefix)) == 0;
}

// Maps the stable manifest verification messages returned by
// fng_ota_verify_manifest_v2() (and related OTA_* error strings) to the wire
// `otc` value. "" means no clear mapping: the caller omits the key.
inline const char *fng_ota_failure_code_for_verification(const char *message)
{
    if (fng_ota_message_starts_with(message, "OTA_MANIFEST_KEY_UNKNOWN") ||
        fng_ota_message_starts_with(message, "OTA_PUBLISHER_KEY_MISMATCH"))
        return FNG_OTA_CODE_KEY_UNTRUSTED;
    if (fng_ota_message_starts_with(message, "OTA_MANIFEST_SIGNATURE_INVALID") ||
        fng_ota_message_starts_with(message, "OTA_SIGNATURE_"))
        return FNG_OTA_CODE_SIGNATURE_INVALID;
    if (fng_ota_message_starts_with(message, "OTA_MANIFEST_TARGET_MISMATCH"))
        return FNG_OTA_CODE_TARGET_MISMATCH;
    if (fng_ota_message_starts_with(message, "OTA_SECURITY_VERSION_ROLLBACK"))
        return FNG_OTA_CODE_DOWNGRADE_REFUSED;
    if (fng_ota_message_starts_with(message, "OTA_MANIFEST_INVALID") ||
        fng_ota_message_starts_with(message, "OTA_MANIFEST_ID_MISMATCH"))
        return FNG_OTA_CODE_HASH_MISMATCH;
    return "";
}

// `oconf`: last known-good version while an update is still unconfirmed,
// otherwise the running firmware version.
inline const char *fng_ota_confirmed_version(const char *lastOkVersion,
                                             const char *runningVersion,
                                             bool pending)
{
    if (lastOkVersion != nullptr && lastOkVersion[0] != '\0')
        return lastOkVersion;
    if (!pending && runningVersion != nullptr)
        return runningVersion;
    return "";
}

#endif // FNG_OTA_STATUS_H
