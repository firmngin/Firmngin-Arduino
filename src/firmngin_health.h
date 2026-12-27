#ifndef FNG_HEALTH_H
#define FNG_HEALTH_H

// Device health: what this device can measure about itself, reported on a
// schedule this firmware owns. Everything here is platform-neutral (no ESP or
// Arduino headers) so the schedule, the batch shape and the wire encoding are
// host-testable; the collector that fills a batch lives in firmngin_health_idf.cpp.
//
// Reporting is opt-in from the firmware: Firmngin::setHealthTelemetry().
// Nothing on the server configures it and nothing acknowledges it — the device
// decides whether it reports and how often, and says so in every report (`iv`).
//
// Default is OFF. An interval outside [MIN, MAX] is refused, never clamped: a
// bad value must not be able to turn a device into a publish storm.

#include <stddef.h>
#include <stdint.h>

#define FNG_HEALTH_DEFAULT_INTERVAL_MS 300000UL // 5 minutes
#define FNG_HEALTH_MIN_INTERVAL_MS 1000UL       // 1 second
#define FNG_HEALTH_MAX_INTERVAL_MS 86400000UL   // 24 hours
#define FNG_HEALTH_MAX_CORES 4
#define FNG_HEALTH_MAX_STORAGE 6
// A volume id is at most 16 characters on the server, plus NUL. Longer labels
// are refused, never shortened (a shortened id is a different volume).
#define FNG_HEALTH_STORAGE_LABEL_MAX 17
// ESP partition labels are at most 16 characters plus NUL.
#define FNG_HEALTH_PARTITION_LABEL_MAX 17
// Value of a metadata field the platform could not report.
#define FNG_HEALTH_UNKNOWN 0xFF

// Topic suffix of the report: /d/{device}/dh. Up only — the device id is in the
// topic, never the payload. There is no down-topic: nothing on the server sets
// the schedule or acknowledges a report.
#define FNG_HEALTH_TOPIC_SUFFIX "dh"

// One bound for the report JSON. The E2EE publish path accepts
// FNG_E2EE_BUFFER_SIZE - 28 bytes of plaintext, so a full batch stays
// inside it after encryption. Groups that do not fit are dropped whole by the
// encoder (never truncated mid-number).
#define FNG_HEALTH_REPORT_MAX 1024

// One app-mounted volume (filesystem, SD). The app fills this through its
// storage source: the library never mounts anything to measure it.
struct FirmnginHealthStorage
{
    char label[FNG_HEALTH_STORAGE_LABEL_MAX] = {};
    uint64_t totalBytes = 0;
    uint64_t usedBytes = 0;
};

// One batch carries every metric this device supports, so a consumer never has
// to join several messages. A false *_Known flag means the metric is not
// supported here (chip, sdkconfig, or a source the app did not provide); its
// value is meaningless and must be omitted from the report, not sent as zero.
struct FirmnginHealthBatch
{
    uint64_t uptimeMs = 0;

    // Always reported. Usage is all cores or nothing: a partial per-core reading
    // would need per-core validity flags nobody asked for.
    uint8_t coreCount = 0;
    bool cpuUsageKnown = false;
    uint8_t cpuUsagePct[FNG_HEALTH_MAX_CORES] = {};

    // Internal allocatable heap (DRAM/IRAM pools) and external PSRAM heap, kept
    // apart: they fail for different reasons and a combined number hides both.
    bool internalHeapKnown = false;
    uint32_t internalHeapTotalBytes = 0;
    uint32_t internalHeapFreeBytes = 0;
    uint32_t internalHeapLargestBytes = 0;
    bool internalHeapMinKnown = false;
    uint32_t internalHeapMinFreeBytes = 0;

    bool externalHeapKnown = false;
    uint32_t externalHeapTotalBytes = 0;
    uint32_t externalHeapFreeBytes = 0;
    uint32_t externalHeapLargestBytes = 0;
    bool externalHeapMinKnown = false;
    uint32_t externalHeapMinFreeBytes = 0;

    uint8_t storageCount = 0;
    FirmnginHealthStorage storage[FNG_HEALTH_MAX_STORAGE] = {};

    // Optional platform metadata, each only reported when the call succeeded.
    bool flashKnown = false;
    uint32_t flashSizeBytes = 0;
    bool otaKnown = false;
    char otaRunningPartition[FNG_HEALTH_PARTITION_LABEL_MAX] = {};
    // Size of the OTA slot the device runs from, in bytes (reported as
    // ota_capacity). The image size (ota_used) is deliberately absent: ESP-IDF
    // exposes it only through a full image verify, which reads and hashes the
    // whole partition.
    uint32_t otaCapacityBytes = 0;
    // esp_ota_img_states_t value; FNG_HEALTH_UNKNOWN for factory or unsupported.
    uint8_t otaState = FNG_HEALTH_UNKNOWN;
    bool nvsKnown = false;
    uint32_t nvsUsedEntries = 0;
    uint32_t nvsFreeEntries = 0;
    uint32_t nvsTotalEntries = 0;
    bool resetReasonKnown = false;
    // esp_reset_reason_t value.
    uint8_t resetReason = FNG_HEALTH_UNKNOWN;
};

struct FirmnginHealthConfig
{
    bool enabled = false;
    uint32_t intervalMs = FNG_HEALTH_DEFAULT_INTERVAL_MS;
};

// Collector's view of the app's storage adapter: fills up to `capacity` volumes
// and returns how many it wrote. The public API wraps it in a std::function.
typedef uint8_t (*FirmnginHealthStorageReader)(void *context, FirmnginHealthStorage *out, uint8_t capacity);

// Decides when a report is due. Time is the platform millisecond clock (32-bit,
// wraps about every 49 days); every comparison is wrap-safe for intervals up to
// 24 hours.
class FngHealthScheduler
{
public:
    // Applies the firmware's own setting. False (nothing changed) when enabling
    // with an interval outside [MIN, MAX]. Disabling always takes effect.
    bool configure(bool enabled, uint32_t intervalMs);
    // The server link came up again: report at the next poll instead of waiting
    // out the rest of an interval that partly ran offline.
    void linkUp();
    // Call with the link usable. True when a report is due now; the due point is
    // consumed even if sending fails — there is no backfill, the next report is
    // the next interval.
    bool poll(uint32_t nowMs);

    FirmnginHealthConfig config() const { return _config; }
    bool enabled() const { return _config.enabled; }

private:
    FirmnginHealthConfig _config;
    bool _due = false;    // send at the next poll
    uint32_t _lastMs = 0; // when the last report was handed to the sink
};

// Wire encoding, contract in docs/device-health.md.
//
// Report: {"t":"r","ts":1730000000123,"iv":300000,"m":{...}}
//
// Returns the payload length, or 0 when the buffer is too small (nothing
// half-written is ever reported as success). `iv` is the interval this device
// reports under, so a consumer knows how much of a gap each report covers. `ts`
// is omitted when epochMs is 0: a device without a synchronised clock reports
// "now" by leaving it out, which the server stamps with its own receive time.
size_t fng_health_build_report(char *out, size_t capacity, const FirmnginHealthBatch &batch,
                               uint32_t intervalMs, uint64_t epochMs);

// Wire string for an esp_reset_reason_t value ("poweron", "sw_reset", ...).
// Null when the reason is unknown or the platform has no reset reason, so the
// caller omits the field instead of reporting a made-up value.
const char *fng_health_reset_reason(uint8_t reason);

#endif // FNG_HEALTH_H
