#include <unity.h>

#include <stdio.h>
#include <string.h>

#include "firmngin_health.h"

void test_default_is_off_with_five_minute_interval()
{
    FngHealthScheduler scheduler;
    TEST_ASSERT_FALSE(scheduler.enabled());
    TEST_ASSERT_EQUAL_UINT32(300000, scheduler.config().intervalMs);
    TEST_ASSERT_EQUAL_UINT32(FNG_HEALTH_DEFAULT_INTERVAL_MS, scheduler.config().intervalMs);
    TEST_ASSERT_FALSE(scheduler.poll(1000));
}

void test_enable_sends_the_first_report_at_once()
{
    FngHealthScheduler scheduler;
    TEST_ASSERT_TRUE(scheduler.configure(true, FNG_HEALTH_DEFAULT_INTERVAL_MS));
    TEST_ASSERT_TRUE(scheduler.poll(0));
    TEST_ASSERT_FALSE(scheduler.poll(1000));
}

void test_report_repeats_once_per_interval()
{
    FngHealthScheduler scheduler;
    scheduler.configure(true, 10000);
    TEST_ASSERT_TRUE(scheduler.poll(500));
    TEST_ASSERT_FALSE(scheduler.poll(10499));
    TEST_ASSERT_TRUE(scheduler.poll(10500));
    TEST_ASSERT_FALSE(scheduler.poll(20499));
    TEST_ASSERT_TRUE(scheduler.poll(20500));
}

void test_one_second_interval_sends_every_second()
{
    FngHealthScheduler scheduler;
    TEST_ASSERT_TRUE(scheduler.configure(true, 1000));
    TEST_ASSERT_TRUE(scheduler.poll(0));
    TEST_ASSERT_FALSE(scheduler.poll(999));
    TEST_ASSERT_TRUE(scheduler.poll(1000));
    TEST_ASSERT_FALSE(scheduler.poll(1999));
    TEST_ASSERT_TRUE(scheduler.poll(2000));
}

void test_disabled_never_sends()
{
    FngHealthScheduler scheduler;
    TEST_ASSERT_TRUE(scheduler.configure(false, 1000));
    TEST_ASSERT_FALSE(scheduler.poll(0));
    TEST_ASSERT_FALSE(scheduler.poll(100000));
}

void test_repeated_enable_keeps_the_schedule()
{
    FngHealthScheduler scheduler;
    scheduler.configure(true, 10000);
    TEST_ASSERT_TRUE(scheduler.poll(0));
    TEST_ASSERT_TRUE(scheduler.configure(true, 10000));
    TEST_ASSERT_FALSE(scheduler.poll(5000));
    TEST_ASSERT_TRUE(scheduler.poll(10000));
}

void test_out_of_range_interval_is_rejected()
{
    FngHealthScheduler scheduler;
    TEST_ASSERT_TRUE(scheduler.configure(true, 60000));
    TEST_ASSERT_FALSE(scheduler.configure(true, 0));
    TEST_ASSERT_FALSE(scheduler.configure(true, FNG_HEALTH_MIN_INTERVAL_MS - 1));
    TEST_ASSERT_FALSE(scheduler.configure(true, FNG_HEALTH_MAX_INTERVAL_MS + 1));
    TEST_ASSERT_EQUAL_UINT32(60000, scheduler.config().intervalMs);
    // The range ends themselves are valid. One second is the floor: a caller that
    // wants a report every second gets one.
    TEST_ASSERT_EQUAL_UINT32(1000, FNG_HEALTH_MIN_INTERVAL_MS);
    TEST_ASSERT_EQUAL_UINT32(86400000, FNG_HEALTH_MAX_INTERVAL_MS);
    TEST_ASSERT_TRUE(scheduler.configure(true, FNG_HEALTH_MIN_INTERVAL_MS));
    TEST_ASSERT_TRUE(scheduler.configure(true, FNG_HEALTH_MAX_INTERVAL_MS));
}

void test_disable_is_accepted_whatever_the_interval()
{
    FngHealthScheduler scheduler;
    TEST_ASSERT_TRUE(scheduler.configure(true, 1000));
    TEST_ASSERT_TRUE(scheduler.poll(0));
    // A caller that only wants to stop must not have to restate the cadence, and
    // an out-of-range value must never be able to keep reporting running.
    TEST_ASSERT_TRUE(scheduler.configure(false, 0));
    TEST_ASSERT_FALSE(scheduler.enabled());
    TEST_ASSERT_FALSE(scheduler.poll(5000));
    // The cadence is kept for the next enable.
    TEST_ASSERT_EQUAL_UINT32(1000, scheduler.config().intervalMs);
    TEST_ASSERT_TRUE(scheduler.configure(true, 1000));
    TEST_ASSERT_TRUE(scheduler.poll(5000));
}

void test_disable_stops_reports_and_reenable_sends_at_once()
{
    FngHealthScheduler scheduler;
    scheduler.configure(true, 10000);
    TEST_ASSERT_TRUE(scheduler.poll(0));
    TEST_ASSERT_TRUE(scheduler.configure(false, 10000));
    TEST_ASSERT_FALSE(scheduler.poll(20000));
    TEST_ASSERT_TRUE(scheduler.configure(true, 10000));
    TEST_ASSERT_TRUE(scheduler.poll(20000));
}

void test_interval_change_applies_from_the_last_send()
{
    FngHealthScheduler scheduler;
    scheduler.configure(true, FNG_HEALTH_DEFAULT_INTERVAL_MS);
    TEST_ASSERT_TRUE(scheduler.poll(0));
    // Shorter interval: the next poll is already overdue, but it is still the
    // periodic report, not a second immediate one.
    TEST_ASSERT_TRUE(scheduler.configure(true, 60000));
    TEST_ASSERT_TRUE(scheduler.poll(100000));
    // Longer interval: the window stretches from that send.
    TEST_ASSERT_TRUE(scheduler.configure(true, 200000));
    TEST_ASSERT_FALSE(scheduler.poll(120000));
    TEST_ASSERT_TRUE(scheduler.poll(300000));
}

void test_interval_survives_the_millisecond_rollover()
{
    FngHealthScheduler scheduler;
    scheduler.configure(true, 100000);
    const uint32_t start = 0xFFFFF000U; // due 100 s later, across the 32-bit wrap
    TEST_ASSERT_TRUE(scheduler.poll(start));
    TEST_ASSERT_FALSE(scheduler.poll(start + 99999U));
    TEST_ASSERT_TRUE(scheduler.poll(start + 100000U));
}

void test_reconnect_sends_at_once_and_restarts_the_window()
{
    FngHealthScheduler scheduler;
    scheduler.configure(true, 10000);
    TEST_ASSERT_TRUE(scheduler.poll(0));
    // No wait for anything after a reconnect: the batch from before the outage no
    // longer describes the device, so the first poll reports.
    scheduler.linkUp();
    TEST_ASSERT_TRUE(scheduler.poll(1000));
    TEST_ASSERT_FALSE(scheduler.poll(10999));
    TEST_ASSERT_TRUE(scheduler.poll(11000));
}

void test_reconnect_while_disabled_sends_nothing()
{
    FngHealthScheduler scheduler;
    scheduler.linkUp();
    TEST_ASSERT_FALSE(scheduler.poll(1000));
}

// ==== Wire encoding =======================================================

// Everything this build can measure, at its widest: four cores, full heap blocks,
// and the maximum number of volumes with the longest label allowed.
static FirmnginHealthBatch maximalBatch()
{
    FirmnginHealthBatch batch;
    batch.coreCount = FNG_HEALTH_MAX_CORES;
    batch.cpuUsageKnown = true;
    for (uint8_t core = 0; core < FNG_HEALTH_MAX_CORES; core++)
        batch.cpuUsagePct[core] = 100;

    batch.internalHeapKnown = true;
    batch.internalHeapTotalBytes = 4294967295U;
    batch.internalHeapFreeBytes = 4294967295U;
    batch.internalHeapLargestBytes = 4294967295U;
    batch.internalHeapMinKnown = true;
    batch.internalHeapMinFreeBytes = 4294967295U;

    batch.externalHeapKnown = true;
    batch.externalHeapTotalBytes = 4294967295U;
    batch.externalHeapFreeBytes = 4294967295U;
    batch.externalHeapLargestBytes = 4294967295U;
    batch.externalHeapMinKnown = true;
    batch.externalHeapMinFreeBytes = 4294967295U;

    batch.storageCount = FNG_HEALTH_MAX_STORAGE;
    for (uint8_t i = 0; i < FNG_HEALTH_MAX_STORAGE; i++)
    {
        // The longest id the server accepts, so the buffer test sees the worst case.
        snprintf(batch.storage[i].label, sizeof(batch.storage[i].label), "volume%010u", static_cast<unsigned>(i));
        batch.storage[i].totalBytes = 68719476736ULL; // 64 GiB card
        batch.storage[i].usedBytes = 34359738368ULL;
    }

    batch.flashKnown = true;
    // Flash size is uint32 (ESP32 parts top out at 16 MB); 2^34 would wrap to 0.
    batch.flashSizeBytes = 16777216U;
    batch.otaKnown = true;
    batch.otaCapacityBytes = 4294967295U;
    batch.nvsKnown = true;
    batch.nvsTotalEntries = 768;
    batch.nvsFreeEntries = 500;
    return batch;
}

void test_report_carries_the_contract_keys()
{
    char buf[FNG_HEALTH_REPORT_MAX];
    const FirmnginHealthBatch batch = maximalBatch();
    const size_t length = fng_health_build_report(buf, sizeof(buf), batch, 300000, 1730000000123ULL);

    TEST_ASSERT_TRUE(length > 0);
    TEST_ASSERT_EQUAL_UINT32(length, strlen(buf));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"t\":\"r\""));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"ts\":1730000000123"));
    // The interval is device-owned metadata, and the removed server revision is
    // gone: nothing on the server needs to match a report to a config revision.
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"iv\":300000"));
    TEST_ASSERT_NULL(strstr(buf, "\"rev\""));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"core_total\":4"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"cpu\":{\"0\":100,\"1\":100,\"2\":100,\"3\":100}"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"hi\":{\"total\":4294967295,\"free\":4294967295,"
                                    "\"largest\":4294967295,\"min\":4294967295}"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"he\":{"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"fs\":[{\"id\":\"volume0000000000\""));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"flash\":16777216"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"ota_capacity\":4294967295"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"nvs_total\":24576,\"nvs_used\":8576"));
    TEST_ASSERT_EQUAL_CHAR('}', buf[length - 1]);
    TEST_ASSERT_EQUAL_CHAR('}', buf[length - 2]);
}

void test_report_leaves_room_for_everything_the_buffer_allows()
{
    char buf[FNG_HEALTH_REPORT_MAX];
    const size_t length = fng_health_build_report(buf, sizeof(buf), maximalBatch(), 300000, 1ULL);
    // The E2EE publish path accepts FNG_HEALTH_REPORT_MAX of plaintext; a batch
    // that needed more would be dropped at publish time instead of here.
    TEST_ASSERT_TRUE(length + 32 <= FNG_HEALTH_REPORT_MAX);
}

void test_report_caps_core_and_storage_counts_at_batch_capacity()
{
    FirmnginHealthBatch batch = maximalBatch();
    char expected[FNG_HEALTH_REPORT_MAX];
    char actual[FNG_HEALTH_REPORT_MAX];
    const size_t length = fng_health_build_report(expected, sizeof(expected), batch, 300000, 0);
    TEST_ASSERT_TRUE(length > 0);

    batch.coreCount = FNG_HEALTH_MAX_CORES + 1;
    batch.storageCount = FNG_HEALTH_MAX_STORAGE + 1;
    TEST_ASSERT_EQUAL_UINT32(length, fng_health_build_report(actual, sizeof(actual), batch, 300000, 0));
    TEST_ASSERT_EQUAL_STRING(expected, actual);
}

void test_unsupported_metrics_are_absent_not_zero()
{
    char buf[FNG_HEALTH_REPORT_MAX];
    FirmnginHealthBatch batch;
    batch.coreCount = 2; // the only metric every chip can report
    const size_t length = fng_health_build_report(buf, sizeof(buf), batch, 300000, 0);
    TEST_ASSERT_TRUE(length > 0);
    TEST_ASSERT_EQUAL_STRING("{\"t\":\"r\",\"iv\":300000,\"m\":{\"core_total\":2}}", buf);
    // No synchronised clock: no ts, so the server stamps its receive time.
    TEST_ASSERT_NULL(strstr(buf, "\"ts\""));
    TEST_ASSERT_NULL(strstr(buf, "\"hi\""));
    TEST_ASSERT_NULL(strstr(buf, "\"he\""));
    TEST_ASSERT_NULL(strstr(buf, "\"fs\""));
    TEST_ASSERT_NULL(strstr(buf, "\"flash\""));
    TEST_ASSERT_NULL(strstr(buf, "\"nvs"));
}

void test_storage_reports_free_space_and_folds_the_id()
{
    char buf[FNG_HEALTH_REPORT_MAX];
    FirmnginHealthBatch batch;
    batch.storageCount = 3;
    snprintf(batch.storage[0].label, sizeof(batch.storage[0].label), "%s", "SD");      // folded, not rejected
    batch.storage[0].totalBytes = 1000;
    batch.storage[0].usedBytes = 400;
    snprintf(batch.storage[1].label, sizeof(batch.storage[1].label), "%s", "sd card"); // space: unusable id
    batch.storage[1].totalBytes = 1000;
    batch.storage[1].usedBytes = 10;
    snprintf(batch.storage[2].label, sizeof(batch.storage[2].label), "%s", "ffat");
    batch.storage[2].totalBytes = 1000;
    batch.storage[2].usedBytes = 4000; // a broken counter is clamped, not published

    const size_t length = fng_health_build_report(buf, sizeof(buf), batch, 1000, 0);
    TEST_ASSERT_TRUE(length > 0);
    TEST_ASSERT_EQUAL_STRING("{\"t\":\"r\",\"iv\":1000,\"m\":{\"fs\":["
                             "{\"id\":\"sd\",\"total\":1000,\"free\":600},"
                             "{\"id\":\"ffat\",\"total\":1000,\"free\":0}]}}",
                             buf);
}

void test_report_survives_the_32_bit_epoch_rollover()
{
    // 32-bit milliseconds wrap in 49 days; the server wants epoch milliseconds.
    char buf[FNG_HEALTH_REPORT_MAX];
    const size_t length = fng_health_build_report(buf, sizeof(buf), FirmnginHealthBatch(), 300000, 4294967296ULL);
    TEST_ASSERT_TRUE(length > 0);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"ts\":4294967296"));
}

void test_report_refuses_a_buffer_it_cannot_fill()
{
    char tiny[32];
    TEST_ASSERT_EQUAL_UINT32(0, fng_health_build_report(tiny, sizeof(tiny), maximalBatch(), 300000, 1));
    TEST_ASSERT_EQUAL_UINT32(0, fng_health_build_report(nullptr, 256, maximalBatch(), 300000, 1));
}

void test_reset_reason_is_omitted_where_the_platform_has_none()
{
    // The host has no reset reason: null means "omit the field", never a string
    // that would make the dashboard show a made-up cause.
    TEST_ASSERT_NULL(fng_health_reset_reason(0));
    TEST_ASSERT_NULL(fng_health_reset_reason(FNG_HEALTH_UNKNOWN));
}

void setUp(void) {}
void tearDown(void) {}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_default_is_off_with_five_minute_interval);
    RUN_TEST(test_enable_sends_the_first_report_at_once);
    RUN_TEST(test_report_repeats_once_per_interval);
    RUN_TEST(test_one_second_interval_sends_every_second);
    RUN_TEST(test_disabled_never_sends);
    RUN_TEST(test_repeated_enable_keeps_the_schedule);
    RUN_TEST(test_out_of_range_interval_is_rejected);
    RUN_TEST(test_disable_is_accepted_whatever_the_interval);
    RUN_TEST(test_disable_stops_reports_and_reenable_sends_at_once);
    RUN_TEST(test_interval_change_applies_from_the_last_send);
    RUN_TEST(test_interval_survives_the_millisecond_rollover);
    RUN_TEST(test_reconnect_sends_at_once_and_restarts_the_window);
    RUN_TEST(test_reconnect_while_disabled_sends_nothing);
    RUN_TEST(test_report_carries_the_contract_keys);
    RUN_TEST(test_report_leaves_room_for_everything_the_buffer_allows);
    RUN_TEST(test_report_caps_core_and_storage_counts_at_batch_capacity);
    RUN_TEST(test_unsupported_metrics_are_absent_not_zero);
    RUN_TEST(test_storage_reports_free_space_and_folds_the_id);
    RUN_TEST(test_report_survives_the_32_bit_epoch_rollover);
    RUN_TEST(test_report_refuses_a_buffer_it_cannot_fill);
    RUN_TEST(test_reset_reason_is_omitted_where_the_platform_has_none);
    return UNITY_END();
}
