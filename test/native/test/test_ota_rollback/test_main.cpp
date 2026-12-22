#include <unity.h>

#include "ota_rollback.h"

void test_no_pending_is_noop()
{
    OtaRollbackState st = {"1.0.0", false, 0};
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.0", st, 0);
    TEST_ASSERT_EQUAL_INT(OTA_RB_NOOP, r.action);
    TEST_ASSERT_FALSE(r.clearPending);
    TEST_ASSERT_FALSE(r.setLastOk);
    TEST_ASSERT_EQUAL_INT(0, r.nextBootCount);
}

void test_candidate_boot_increments_count()
{
    OtaRollbackState st = {"1.0.0", true, 0};
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, 1000);
    TEST_ASSERT_EQUAL_INT(OTA_RB_NOOP, r.action);
    TEST_ASSERT_EQUAL_INT(1, r.nextBootCount);
    TEST_ASSERT_FALSE(r.clearPending);
    TEST_ASSERT_FALSE(r.setLastOk);
}

void test_rollback_detected_when_running_is_last_ok()
{
    OtaRollbackState st = {"1.0.0", true, 2};
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.0", st, 0);
    TEST_ASSERT_EQUAL_INT(OTA_RB_REPORT_ROLLED_BACK, r.action);
    TEST_ASSERT_TRUE(r.clearPending);
    TEST_ASSERT_FALSE(r.setLastOk);
    TEST_ASSERT_EQUAL_INT(0, r.nextBootCount);
}

void test_candidate_partition_zero_detects_rollback()
{
    OtaRollbackState st = {"1.0.0", true, 2};
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, 0, 0);
    TEST_ASSERT_EQUAL_INT(OTA_RB_REPORT_ROLLED_BACK, r.action);
    TEST_ASSERT_TRUE(r.clearPending);
    TEST_ASSERT_FALSE(r.setLastOk);
    TEST_ASSERT_EQUAL_INT(0, r.nextBootCount);
}

void test_same_version_in_candidate_partition_is_not_rollback()
{
    OtaRollbackState st = {"1.0.0", true, 1};
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.0", st, 1000, 1);
    TEST_ASSERT_EQUAL_INT(OTA_RB_NOOP, r.action);
    TEST_ASSERT_FALSE(r.clearPending);
    TEST_ASSERT_EQUAL_INT(2, r.nextBootCount);
}

void test_mark_valid_after_grace_period()
{
    OtaRollbackState st = {"1.0.0", true, 1};
    st.serverReached = true;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_MARK_VALID, r.action);
    TEST_ASSERT_TRUE(r.clearPending);
    TEST_ASSERT_TRUE(r.setLastOk);
    TEST_ASSERT_EQUAL_INT(0, r.nextBootCount);
}

void test_boot_failed_at_threshold()
{
    OtaRollbackState st = {"1.0.0", true, 2};
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, 1000);
    TEST_ASSERT_EQUAL_INT(OTA_RB_REPORT_BOOT_FAILED, r.action);
    TEST_ASSERT_EQUAL_INT(3, r.nextBootCount);
    TEST_ASSERT_FALSE(r.clearPending);
}

void test_boot_failed_fires_once()
{
    OtaRollbackState st = {"1.0.0", true, 3};
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, 1000);
    TEST_ASSERT_EQUAL_INT(OTA_RB_NOOP, r.action);
    TEST_ASSERT_EQUAL_INT(3, r.nextBootCount);
}

void test_last_ok_updates_on_mark_valid()
{
    OtaRollbackState st = {"1.0.0", true, 0};
    st.serverReached = true;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_MARK_VALID, r.action);
    TEST_ASSERT_TRUE(r.setLastOk);
}

static bool health_from_ctx(void *ctx)
{
    return ctx != nullptr && *static_cast<bool *>(ctx);
}

void test_health_check_false_blocks_mark_valid()
{
    bool healthy = false;
    OtaRollbackState st = {"1.0.0", true, 1};
    st.healthCheck = health_from_ctx;
    st.healthCtx = &healthy;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_NOOP, r.action);
    TEST_ASSERT_FALSE(r.clearPending);
    TEST_ASSERT_FALSE(r.setLastOk);
    TEST_ASSERT_EQUAL_INT(2, r.nextBootCount);
}

void test_health_check_false_still_reports_boot_failed()
{
    bool healthy = false;
    OtaRollbackState st = {"1.0.0", true, 2};
    st.healthCheck = health_from_ctx;
    st.healthCtx = &healthy;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_REPORT_BOOT_FAILED, r.action);
    TEST_ASSERT_FALSE(r.clearPending);
    TEST_ASSERT_FALSE(r.setLastOk);
    TEST_ASSERT_EQUAL_INT(3, r.nextBootCount);
}

void test_health_check_true_marks_valid_after_grace()
{
    bool healthy = true;
    OtaRollbackState st = {"1.0.0", true, 1};
    st.serverReached = true;
    st.healthCheck = health_from_ctx;
    st.healthCtx = &healthy;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_MARK_VALID, r.action);
    TEST_ASSERT_TRUE(r.clearPending);
    TEST_ASSERT_TRUE(r.setLastOk);
    TEST_ASSERT_EQUAL_INT(0, r.nextBootCount);
}

void test_null_health_check_keeps_legacy_confirmation()
{
    OtaRollbackState st = {"1.0.0", true, 1};
    st.serverReached = true;
    st.healthCheck = nullptr;
    st.healthCtx = nullptr;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_MARK_VALID, r.action);
    TEST_ASSERT_TRUE(r.clearPending);
    TEST_ASSERT_TRUE(r.setLastOk);
    TEST_ASSERT_EQUAL_INT(0, r.nextBootCount);
}


void test_confirm_requires_ready_identity_and_network()
{
    OtaRollbackState st = {"1.0.0", true, 1};
    st.imagePendingVerify = true;
    st.confirmReady = false;
    st.serverReached = true;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_NOOP, r.action);
    TEST_ASSERT_FALSE(r.clearPending);
    TEST_ASSERT_FALSE(r.setLastOk);
}

void test_confirm_requires_server_session()
{
    OtaRollbackState st = {"1.0.0", true, 1};
    st.imagePendingVerify = true;
    st.serverReached = false;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_NOOP, r.action);
    TEST_ASSERT_FALSE(r.clearPending);
    TEST_ASSERT_FALSE(r.setLastOk);
    st.serverReached = true;
    r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_MARK_VALID, r.action);
    TEST_ASSERT_TRUE(r.clearPending);
    TEST_ASSERT_TRUE(r.setLastOk);
}

void test_latched_server_session_survives_disconnect()
{
    // serverReached is a latch: a brief disconnect after the session was
    // established does not block confirmation (confirmReady stays true when
    // identity and network are ready).
    OtaRollbackState st = {"1.0.0", true, 1};
    st.imagePendingVerify = true;
    st.serverReached = true;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_MARK_VALID, r.action);
}

void test_deadline_reverts_without_server_session()
{
    OtaRollbackState st = {"1.0.0", true, 1};
    st.imagePendingVerify = true;
    st.serverReached = false;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, FIRMNGIN_OTA_CONFIRM_TIMEOUT_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_REVERT, r.action);
    TEST_ASSERT_FALSE(r.clearPending);
    TEST_ASSERT_FALSE(r.setLastOk);
}

void test_deadline_reverts_pending_image()
{
    OtaRollbackState st = {"1.0.0", true, 1};
    st.imagePendingVerify = true;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, FIRMNGIN_OTA_CONFIRM_TIMEOUT_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_REVERT, r.action);
    TEST_ASSERT_FALSE(r.clearPending);
    TEST_ASSERT_FALSE(r.setLastOk);
}

void test_deadline_not_before_timeout()
{
    OtaRollbackState st = {"1.0.0", true, 1};
    st.imagePendingVerify = true;
    bool healthy = false;
    st.healthCheck = health_from_ctx;
    st.healthCtx = &healthy;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, FIRMNGIN_OTA_CONFIRM_TIMEOUT_MS - 1UL);
    TEST_ASSERT_EQUAL_INT(OTA_RB_NOOP, r.action);
}

void test_deadline_reports_when_rollback_impossible()
{
    OtaRollbackState st = {"1.0.0", true, 1};
    st.imagePendingVerify = true;
    st.rollbackPossible = false;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, FIRMNGIN_OTA_CONFIRM_TIMEOUT_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_REPORT_CONFIRM_TIMEOUT, r.action);
}

void test_non_pending_image_is_never_reverted()
{
    OtaRollbackState st = {"1.0.0", false, 0};
    st.imagePendingVerify = false;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, FIRMNGIN_OTA_CONFIRM_TIMEOUT_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_NOOP, r.action);
}

void test_pending_state_without_hardware_pending_is_not_reverted()
{
    OtaRollbackState st = {"1.0.0", true, 1};
    st.imagePendingVerify = false;
    bool healthy = false;
    st.healthCheck = health_from_ctx;
    st.healthCtx = &healthy;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, FIRMNGIN_OTA_CONFIRM_TIMEOUT_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_NOOP, r.action);
    TEST_ASSERT_FALSE(r.clearPending);
}

void test_pending_state_without_hardware_pending_can_still_confirm()
{
    OtaRollbackState st = {"1.0.0", true, 1};
    st.imagePendingVerify = false;
    st.serverReached = true;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, FIRMNGIN_OTA_CONFIRM_TIMEOUT_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_MARK_VALID, r.action);
    TEST_ASSERT_TRUE(r.clearPending);
    TEST_ASSERT_TRUE(r.setLastOk);
}

void test_foreign_pending_image_confirms_without_nvs_pending()
{
    OtaRollbackState st = {"1.0.0", false, 0};
    st.imagePendingVerify = true;
    st.serverReached = true;
    OtaRollbackResult early = fng_ota_rollback_decide("1.0.1", st, 1000);
    TEST_ASSERT_EQUAL_INT(OTA_RB_NOOP, early.action);
    TEST_ASSERT_EQUAL_INT(0, early.nextBootCount);
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_MARK_VALID, r.action);
    TEST_ASSERT_FALSE(r.clearPending);
    TEST_ASSERT_TRUE(r.setLastOk);
    TEST_ASSERT_EQUAL_INT(0, r.nextBootCount);
}

void test_foreign_pending_image_waits_for_health_and_readiness()
{
    OtaRollbackState st = {"1.0.0", false, 0};
    st.imagePendingVerify = true;
    st.serverReached = true;
    bool healthy = false;
    st.healthCheck = health_from_ctx;
    st.healthCtx = &healthy;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_NOOP, r.action);
    st.confirmReady = false;
    healthy = true;
    r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_NOOP, r.action);
    st.confirmReady = true;
    r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_MARK_VALID, r.action);
}

void test_foreign_pending_image_requires_server_session()
{
    OtaRollbackState st = {"1.0.0", false, 0};
    st.imagePendingVerify = true;
    st.serverReached = false;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_NOOP, r.action);
    r = fng_ota_rollback_decide("1.0.1", st, FIRMNGIN_OTA_CONFIRM_TIMEOUT_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_REVERT, r.action);
    st.serverReached = true;
    r = fng_ota_rollback_decide("1.0.1", st, OTA_ROLLBACK_BOOT_OK_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_MARK_VALID, r.action);
    TEST_ASSERT_FALSE(r.clearPending);
    TEST_ASSERT_TRUE(r.setLastOk);
}

void test_foreign_pending_image_reverts_at_deadline()
{
    OtaRollbackState st = {"1.0.0", false, 0};
    st.imagePendingVerify = true;
    OtaRollbackResult r = fng_ota_rollback_decide("1.0.1", st, FIRMNGIN_OTA_CONFIRM_TIMEOUT_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_REVERT, r.action);
    st.rollbackPossible = false;
    r = fng_ota_rollback_decide("1.0.1", st, FIRMNGIN_OTA_CONFIRM_TIMEOUT_MS);
    TEST_ASSERT_EQUAL_INT(OTA_RB_REPORT_CONFIRM_TIMEOUT, r.action);
}

void test_sec_version_promotes_only_after_confirmed_mark()
{
    OtaSecurityVersionState st;
    st.installed = 1;
    st.candidate = 3;
    st.pending = true;
    st.candidatePartition = 1;
    st.imageConfirmed = false;
    st.confirmMarked = false;
    OtaSecurityVersionResult r = fng_ota_security_version_decide(st);
    TEST_ASSERT_EQUAL_UINT32(1, r.installed);
    TEST_ASSERT_FALSE(r.promote);
    TEST_ASSERT_FALSE(r.clearCandidate);

    st.imageConfirmed = true;
    st.confirmMarked = true;
    r = fng_ota_security_version_decide(st);
    TEST_ASSERT_EQUAL_UINT32(3, r.installed);
    TEST_ASSERT_TRUE(r.promote);
    TEST_ASSERT_TRUE(r.clearCandidate);
}

void test_sec_version_power_loss_recovery_next_boot()
{
    OtaSecurityVersionState st;
    st.installed = 1;
    st.candidate = 3;
    st.pending = true;
    st.candidatePartition = 1;
    st.imageConfirmed = true; // hardware already marked VALID
    st.confirmMarked = true;  // NVS sec_ok left from before mark_app_valid
    OtaSecurityVersionResult r = fng_ota_security_version_decide(st);
    TEST_ASSERT_EQUAL_UINT32(3, r.installed);
    TEST_ASSERT_TRUE(r.promote);
    TEST_ASSERT_TRUE(r.clearCandidate);
}

void test_sec_version_discarded_on_rollback_and_failure()
{
    OtaSecurityVersionState st;
    st.installed = 1;
    st.candidate = 3;
    st.pending = true;
    st.candidatePartition = 0; // old slot is running: rolled back
    OtaSecurityVersionResult r = fng_ota_security_version_decide(st);
    TEST_ASSERT_EQUAL_UINT32(1, r.installed);
    TEST_ASSERT_FALSE(r.promote);
    TEST_ASSERT_TRUE(r.clearCandidate);

    st.candidatePartition = 1;
    st.imageConfirmed = true;
    st.confirmMarked = true;
    st.discardCandidate = true; // confirmation failure
    r = fng_ota_security_version_decide(st);
    TEST_ASSERT_EQUAL_UINT32(1, r.installed);
    TEST_ASSERT_FALSE(r.promote);
    TEST_ASSERT_TRUE(r.clearCandidate);
}

void test_sec_version_stale_or_unconfirmed_is_not_promoted()
{
    OtaSecurityVersionState st;
    st.installed = 1;
    st.candidate = 3;
    st.pending = false; // stale sec_next after rollback report
    OtaSecurityVersionResult r = fng_ota_security_version_decide(st);
    TEST_ASSERT_EQUAL_UINT32(1, r.installed);
    TEST_ASSERT_FALSE(r.promote);
    TEST_ASSERT_TRUE(r.clearCandidate);

    st.pending = true;
    st.candidatePartition = 1;
    st.imageConfirmed = true;
    st.confirmMarked = false; // core auto-marked VALID (opt-out), not our mark
    r = fng_ota_security_version_decide(st);
    TEST_ASSERT_EQUAL_UINT32(1, r.installed);
    TEST_ASSERT_FALSE(r.promote);
    TEST_ASSERT_FALSE(r.clearCandidate);
}

void test_sec_version_never_decreases()
{
    OtaSecurityVersionState st;
    st.installed = 5;
    st.candidate = 3;
    st.pending = true;
    st.candidatePartition = 1;
    st.imageConfirmed = true;
    st.confirmMarked = true;
    OtaSecurityVersionResult r = fng_ota_security_version_decide(st);
    TEST_ASSERT_EQUAL_UINT32(5, r.installed);
    TEST_ASSERT_FALSE(r.promote);
    TEST_ASSERT_TRUE(r.clearCandidate);
}

void setUp(void) {}
void tearDown(void) {}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_no_pending_is_noop);
    RUN_TEST(test_candidate_boot_increments_count);
    RUN_TEST(test_rollback_detected_when_running_is_last_ok);
    RUN_TEST(test_candidate_partition_zero_detects_rollback);
    RUN_TEST(test_same_version_in_candidate_partition_is_not_rollback);
    RUN_TEST(test_mark_valid_after_grace_period);
    RUN_TEST(test_boot_failed_at_threshold);
    RUN_TEST(test_boot_failed_fires_once);
    RUN_TEST(test_last_ok_updates_on_mark_valid);
    RUN_TEST(test_health_check_false_blocks_mark_valid);
    RUN_TEST(test_health_check_false_still_reports_boot_failed);
    RUN_TEST(test_health_check_true_marks_valid_after_grace);
    RUN_TEST(test_null_health_check_keeps_legacy_confirmation);
    RUN_TEST(test_confirm_requires_ready_identity_and_network);
    RUN_TEST(test_confirm_requires_server_session);
    RUN_TEST(test_latched_server_session_survives_disconnect);
    RUN_TEST(test_deadline_reverts_without_server_session);
    RUN_TEST(test_deadline_reverts_pending_image);
    RUN_TEST(test_deadline_not_before_timeout);
    RUN_TEST(test_deadline_reports_when_rollback_impossible);
    RUN_TEST(test_non_pending_image_is_never_reverted);
    RUN_TEST(test_pending_state_without_hardware_pending_is_not_reverted);
    RUN_TEST(test_pending_state_without_hardware_pending_can_still_confirm);
    RUN_TEST(test_foreign_pending_image_confirms_without_nvs_pending);
    RUN_TEST(test_foreign_pending_image_waits_for_health_and_readiness);
    RUN_TEST(test_foreign_pending_image_requires_server_session);
    RUN_TEST(test_foreign_pending_image_reverts_at_deadline);
    RUN_TEST(test_sec_version_promotes_only_after_confirmed_mark);
    RUN_TEST(test_sec_version_power_loss_recovery_next_boot);
    RUN_TEST(test_sec_version_discarded_on_rollback_and_failure);
    RUN_TEST(test_sec_version_stale_or_unconfirmed_is_not_promoted);
    RUN_TEST(test_sec_version_never_decreases);
    return UNITY_END();
}
