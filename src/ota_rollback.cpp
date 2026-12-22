#include "ota_rollback.h"

#include <string.h>

static bool confirmPermitted(const OtaRollbackState &state, unsigned long uptimeMs)
{
    return state.confirmReady && state.serverReached && uptimeMs >= OTA_ROLLBACK_BOOT_OK_MS &&
           (state.healthCheck == nullptr || state.healthCheck(state.healthCtx));
}

OtaRollbackResult fng_ota_rollback_decide(const char *runningVersion,
                                               const OtaRollbackState &state,
                                               unsigned long uptimeMs,
                                               int candidatePartition)
{
    OtaRollbackResult r;
    r.action = OTA_RB_NOOP;
    r.clearPending = false;
    r.setLastOk = false;
    r.nextBootCount = state.bootCount;

    const char *rv = (runningVersion != nullptr) ? runningVersion : "";
    const char *lv = (state.lastOkVersion != nullptr) ? state.lastOkVersion : "";
    const bool timedOut = uptimeMs >= FIRMNGIN_OTA_CONFIRM_TIMEOUT_MS;

    // Foreign pending image (ArduinoOTA/Update.h, or an image left pending by
    // an earlier library build): confirm under the same health rules even with
    // no pending state in NVS, and revert it at the deadline.
    if (!state.pending)
    {
        if (!state.imagePendingVerify)
            return r;
        if (timedOut)
        {
            r.action = state.rollbackPossible ? OTA_RB_REVERT : OTA_RB_REPORT_CONFIRM_TIMEOUT;
            return r;
        }
        if (confirmPermitted(state, uptimeMs))
        {
            r.action = OTA_RB_MARK_VALID;
            r.setLastOk = true;
            r.nextBootCount = 0;
        }
        return r;
    }

    // Partition identity distinguishes reinstallation of the same version from
    // rollback. Older NVS records retain the conservative version fallback.
    if (candidatePartition == 0 || (candidatePartition < 0 && strcmp(rv, lv) == 0))
    {
        // The previously-good app is back while an OTA was pending: a rollback
        // happened (bootloader reverted after the new app failed to verify).
        r.action = OTA_RB_REPORT_ROLLED_BACK;
        r.clearPending = true;
        r.nextBootCount = 0;
        return r;
    }

    // Candidate (new) app boot: count attempts, then mark valid once the app has
    // been stable for the grace period and the optional health check passes.
    // Report boot_failed once at the threshold.
    r.nextBootCount = (state.bootCount < OTA_ROLLBACK_MAX_BOOTS)
                          ? state.bootCount + 1
                          : state.bootCount;

    // The deadline only reverts an image the bootloader still considers
    // pending. Non-pending images are never invalidated.
    if (timedOut && state.imagePendingVerify)
    {
        r.action = state.rollbackPossible ? OTA_RB_REVERT : OTA_RB_REPORT_CONFIRM_TIMEOUT;
        return r;
    }

    if (confirmPermitted(state, uptimeMs))
    {
        r.action = OTA_RB_MARK_VALID;
        r.clearPending = true;
        r.setLastOk = true;
        r.nextBootCount = 0;
        return r;
    }

    if (state.bootCount < OTA_ROLLBACK_MAX_BOOTS &&
        r.nextBootCount >= OTA_ROLLBACK_MAX_BOOTS)
    {
        r.action = OTA_RB_REPORT_BOOT_FAILED;
    }
    return r;
}

OtaSecurityVersionResult fng_ota_security_version_decide(const OtaSecurityVersionState &state)
{
    OtaSecurityVersionResult r;
    r.installed = state.installed;

    if (state.discardCandidate || !state.pending)
    {
        r.clearCandidate = true;
        return r;
    }
    if (state.candidate == 0)
        return r;

    // sec_next belongs to the running candidate partition only. A stale value
    // from another slot (or without partition identity) is discarded.
    if (state.candidatePartition != 1)
    {
        r.clearCandidate = true;
        return r;
    }

    if (state.imageConfirmed && state.confirmMarked)
    {
        if (state.candidate > state.installed)
        {
            r.installed = state.candidate;
            r.promote = true;
        }
        r.clearCandidate = true;
    }
    return r;
}
