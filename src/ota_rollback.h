#ifndef FNG_OTA_ROLLBACK_H
#define FNG_OTA_ROLLBACK_H

#include <stdint.h>

// OTA boot-rollback state machine. Portable: no Arduino types, no NVS.
// The caller (Firmngin) owns persistence (Preferences) and the esp_ota_* calls.

#define OTA_ROLLBACK_MAX_BOOTS 3
#define OTA_ROLLBACK_BOOT_OK_MS 60000UL
// An image still PENDING_VERIFY after this long is reverted when rollback is
// possible. Override at build time (e.g. tests).
#ifndef FIRMNGIN_OTA_CONFIRM_TIMEOUT_MS
#define FIRMNGIN_OTA_CONFIRM_TIMEOUT_MS 600000UL
#endif

enum OtaRollbackAction
{
    OTA_RB_NOOP = 0,
    OTA_RB_MARK_VALID,
    OTA_RB_REPORT_ROLLED_BACK,
    OTA_RB_REPORT_BOOT_FAILED,
    OTA_RB_REVERT,                  // deadline: pending image must be marked invalid + reboot
    OTA_RB_REPORT_CONFIRM_TIMEOUT   // deadline: rollback impossible, keep running and report
};

struct OtaRollbackState
{
    const char *lastOkVersion; // may be nullptr
    bool pending;
    int bootCount;
    // Optional health check run before marking the candidate valid. nullptr
    // keeps the legacy uptime-only confirmation.
    bool (*healthCheck)(void *ctx) = nullptr;
    void *healthCtx = nullptr;
    // ESP-IDF reports the running partition is PENDING_VERIFY (also true for
    // images installed by ArduinoOTA/Update.h, which have no NVS pending state).
    bool imagePendingVerify = false;
    // Identity and network are ready; confirmation stays blocked otherwise.
    bool confirmReady = true;
    // The MQTT session to the Firmngin server was established at least once
    // during this boot (latched; a later brief disconnect does not clear it).
    // Confirmation of a pending image stays blocked until this is true, so a
    // new image is never confirmed before it has reached the server.
    bool serverReached = false;
    // esp_ota_check_rollback_is_possible(); only consulted at the deadline.
    bool rollbackPossible = true;
};

struct OtaRollbackResult
{
    OtaRollbackAction action;
    bool clearPending; // caller should clear the pending flag
    bool setLastOk;    // caller should store the running version as last known good
    int nextBootCount; // value to persist
};

// Decides the rollback action for the current boot. runningVersion == nullptr is
// treated as "". uptimeMs is the time since boot (0 on the very first check).
// candidatePartition: 1 = running the saved target partition, 0 = another
// partition, -1 = legacy state without partition identity (version fallback).
OtaRollbackResult fng_ota_rollback_decide(const char *runningVersion,
                                               const OtaRollbackState &state,
                                               unsigned long uptimeMs,
                                               int candidatePartition = -1);

// Arduino Preferences::remove returns false for an absent key.
template <typename Store>
bool fng_clear_ota_boot_report(Store &store)
{
    return (!store.isKey("boot_report") || store.remove("boot_report")) &&
           (!store.isKey("boot_message") || store.remove("boot_message")) &&
           (!store.isKey("boot_code") || store.remove("boot_code"));
}

// Durable security_version (sec_ver) vs staged candidate value (sec_next).
// sec_ver never decreases; sec_next is promoted only after the candidate image
// was marked valid and is discarded on rollback/failure. It stays tied to the
// candidate partition identity so a stale value from another slot is dropped.
struct OtaSecurityVersionState
{
    uint32_t installed = 0;         // NVS sec_ver
    uint32_t candidate = 0;         // NVS sec_next
    bool pending = false;           // NVS pending flag
    int candidatePartition = -1;    // 1 = running candidate, 0 = other, -1 = unknown
    bool imageConfirmed = false;    // running image state is VALID
    bool confirmMarked = false;     // NVS sec_ok: mark_app_valid was attempted
    bool discardCandidate = false;  // rollback or confirmation failure
};

struct OtaSecurityVersionResult
{
    uint32_t installed = 0;     // value to persist as sec_ver
    bool promote = false;       // installed increased
    bool clearCandidate = false; // remove sec_next (and sec_ok)
};

OtaSecurityVersionResult fng_ota_security_version_decide(const OtaSecurityVersionState &state);

#endif // FNG_OTA_ROLLBACK_H
