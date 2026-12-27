#include "firmngin_health_idf.h"

#if defined(ESP_PLATFORM)

#include "fng_fs.h"

#include <esp_flash.h>
#include <esp_heap_caps.h>
#include <esp_idf_version.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
// ESP-IDF's per-core idle task accessor is declared here from IDF 5.2.
#if defined(__has_include)
#if __has_include(<freertos/idf_additions.h>)
#include <freertos/idf_additions.h>
#endif
#endif
#include <nvs.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

// FAT/FatFs volumes are measured by mount path (esp_vfs_fat_info, IDF 5.0+).
// Arduino-ESP32 2.x is IDF 4.4 and has no such call, so an SD card there is
// only reported when the app supplies it through the storage source.
#if defined(__has_include)
#if __has_include(<esp_vfs_fat.h>) && ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
#include <esp_vfs_fat.h>
#define FNG_HEALTH_FAT 1
#endif
#endif
#ifndef FNG_HEALTH_FAT
#define FNG_HEALTH_FAT 0
#endif

// Per-core usage needs a counter that says how long each core's idle task ran.
// FreeRTOS run-time statistics are the only first-party source for that; an idle
// hook can only count calls, and an idle hook runs once per interrupt, not once
// per tick, so a percentage built from it is not CPU usage.
//
// Run-time stats are off in a default sdkconfig. When enabled, the kernel counts
// time with the ESP timer (32-bit microseconds, wrapping in ~71 minutes), so a
// window longer than the wrap would silently produce a wrong number. Usage is
// reported only when the build uses the microsecond base and the window since the
// previous batch is comfortably inside the wrap; otherwise the block is absent.
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 2, 0) && !CONFIG_FREERTOS_SMP && \
    configUSE_TRACE_FACILITY && CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS && \
    CONFIG_FREERTOS_RUN_TIME_STATS_USING_ESP_TIMER
#define FNG_HEALTH_CPU_USAGE 1
#else
#define FNG_HEALTH_CPU_USAGE 0
#endif
#define FNG_HEALTH_CPU_MAX_WINDOW_US (3600ULL * 1000000ULL) // 1 hour, well inside the wrap

namespace
{
int healthCoreCount()
{
#if defined(CONFIG_FREERTOS_NUMBER_OF_CORES)
    return CONFIG_FREERTOS_NUMBER_OF_CORES;
#elif defined(CONFIG_FREERTOS_UNICORE) && CONFIG_FREERTOS_UNICORE
    return 1;
#elif defined(portNUM_PROCESSORS)
    return portNUM_PROCESSORS;
#else
    return 1;
#endif
}

#if FNG_HEALTH_CPU_USAGE
bool g_cpuSampled = false;
uint64_t g_cpuSampleUs = 0;
uint32_t g_lastIdleUs[FNG_HEALTH_MAX_CORES] = {};
#endif

void healthFillCpu(FirmnginHealthBatch &batch)
{
    const int cores = healthCoreCount();
    batch.coreCount = static_cast<uint8_t>(cores < FNG_HEALTH_MAX_CORES ? cores : FNG_HEALTH_MAX_CORES);
#if FNG_HEALTH_CPU_USAGE
    const uint64_t nowUs = static_cast<uint64_t>(esp_timer_get_time());
    const uint64_t windowUs = (g_cpuSampled && nowUs > g_cpuSampleUs) ? nowUs - g_cpuSampleUs : 0;
    bool allKnown = g_cpuSampled && windowUs > 0 && windowUs <= FNG_HEALTH_CPU_MAX_WINDOW_US;
    for (int core = 0; core < batch.coreCount; core++)
    {
        TaskHandle_t idle = xTaskGetIdleTaskHandleForCore(core);
        TaskStatus_t info = {};
        uint32_t idleUs = g_lastIdleUs[core];
        const bool haveIdle = idle != nullptr;
        if (haveIdle)
        {
            vTaskGetInfo(idle, &info, pdFALSE, eInvalid);
            idleUs = static_cast<uint32_t>(info.ulRunTimeCounter);
        }
        const uint32_t idleDelta = static_cast<uint32_t>(idleUs - g_lastIdleUs[core]);
        g_lastIdleUs[core] = idleUs;
        if (!haveIdle || !allKnown || idleDelta > windowUs)
        {
            allKnown = false;
            continue;
        }
        const uint32_t idlePct = static_cast<uint32_t>(static_cast<uint64_t>(idleDelta) * 100ULL / windowUs);
        batch.cpuUsagePct[core] = static_cast<uint8_t>(idlePct >= 100 ? 0 : 100 - idlePct);
    }
    // The first batch after boot only records the baseline: usage needs a window.
    batch.cpuUsageKnown = allKnown;
    g_cpuSampled = true;
    g_cpuSampleUs = nowUs;
#endif
}

void healthFillPlatform(FirmnginHealthBatch &batch)
{
    batch.uptimeMs = static_cast<uint64_t>(esp_timer_get_time()) / 1000ULL;

    uint32_t flashSize = 0;
    if (esp_flash_get_size(nullptr, &flashSize) == ESP_OK && flashSize > 0)
    {
        batch.flashKnown = true;
        batch.flashSizeBytes = flashSize;
    }

    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running != nullptr)
    {
        batch.otaKnown = true;
        snprintf(batch.otaRunningPartition, sizeof(batch.otaRunningPartition), "%s", running->label);
        // Slot size, not image size: see FirmnginHealthBatch::otaCapacityBytes.
        batch.otaCapacityBytes = running->size;
        esp_ota_img_states_t state = ESP_OTA_IMG_INVALID;
        // Factory and bootloader partitions have no OTA state: it stays unknown.
        if (esp_ota_get_state_partition(running, &state) == ESP_OK)
            batch.otaState = static_cast<uint8_t>(state);
    }

    nvs_stats_t stats = {};
    if (nvs_get_stats(nullptr, &stats) == ESP_OK)
    {
        batch.nvsKnown = true;
        batch.nvsUsedEntries = static_cast<uint32_t>(stats.used_entries);
        batch.nvsFreeEntries = static_cast<uint32_t>(stats.free_entries);
        batch.nvsTotalEntries = static_cast<uint32_t>(stats.total_entries);
    }

    batch.resetReasonKnown = true;
    batch.resetReason = static_cast<uint8_t>(esp_reset_reason());
}

void healthAddStorage(FirmnginHealthBatch &batch, const char *label, uint64_t totalBytes, uint64_t usedBytes)
{
    if (label == nullptr || label[0] == '\0' || totalBytes == 0 || batch.storageCount >= FNG_HEALTH_MAX_STORAGE)
        return;
    // A label that does not fit is refused, not shortened: a truncated label is a
    // different volume to the server, with a new entity and no history.
    if (strlen(label) >= FNG_HEALTH_STORAGE_LABEL_MAX)
        return;
    // A volume named twice (a standard probe and the app's own source) would cost
    // a slot and be dropped by the server anyway: the id is the identity.
    for (uint8_t i = 0; i < batch.storageCount; i++)
    {
        if (strcasecmp(batch.storage[i].label, label) == 0)
            return;
    }
    FirmnginHealthStorage &entry = batch.storage[batch.storageCount];
    snprintf(entry.label, sizeof(entry.label), "%s", label);
    entry.totalBytes = totalBytes;
    entry.usedBytes = usedBytes > totalBytes ? totalBytes : usedBytes;
    batch.storageCount++;
}

// Volumes the firmware can name without the app: a mount point or partition
// label nobody has to tell us. Probing never mounts anything — an unmounted
// volume simply returns an error and is left out.
void healthFillStandardStorage(FirmnginHealthBatch &batch)
{
    size_t total = 0;
    size_t used = 0;
    // The library's own LittleFS partition: measurable only once the app (or
    // this library) mounted it, and only while it is mounted.
    if (fng_fs_mounted() && esp_littlefs_info(FNG_FS_PARTITION_LABEL, &total, &used) == ESP_OK)
        healthAddStorage(batch, FNG_FS_PARTITION_LABEL, total, used);

#if FNG_HEALTH_FAT
    // Mount paths fixed by the Arduino cores and by the common IDF recipes.
    // A custom mount point is not enumerable, so the app reports it through the
    // storage source instead.
    static const struct
    {
        const char *mount;
        const char *id;
    } fatMounts[] = {{"/sd", "sd"}, {"/sdcard", "sdcard"}, {"/ffat", "ffat"}};
    for (const auto &volume : fatMounts)
    {
        uint64_t fatTotal = 0;
        uint64_t fatFree = 0;
        if (esp_vfs_fat_info(volume.mount, &fatTotal, &fatFree) == ESP_OK && fatTotal > 0)
            healthAddStorage(batch, volume.id, fatTotal, fatTotal - (fatFree > fatTotal ? fatTotal : fatFree));
    }
#endif
}

void healthFillStorage(FirmnginHealthBatch &batch, FirmnginHealthStorageReader reader, void *context)
{
    healthFillStandardStorage(batch);
    if (reader == nullptr)
        return;
    FirmnginHealthStorage items[FNG_HEALTH_MAX_STORAGE] = {};
    const uint8_t reported = reader(context, items, FNG_HEALTH_MAX_STORAGE);
    const uint8_t limit = reported < FNG_HEALTH_MAX_STORAGE ? reported : FNG_HEALTH_MAX_STORAGE;
    for (uint8_t i = 0; i < limit; i++)
    {
        // An unterminated label is skipped: reading past the array is worse than
        // losing one volume for this batch.
        const size_t labelLength = strnlen(items[i].label, sizeof(items[i].label));
        if (labelLength == 0 || labelLength >= sizeof(items[i].label) || items[i].totalBytes == 0)
            continue; // a volume with no size is not a metric
        healthAddStorage(batch, items[i].label, items[i].totalBytes, items[i].usedBytes);
    }
}
} // namespace

void fng_health_idf_collect(FirmnginHealthBatch &batch, FirmnginHealthStorageReader reader, void *context)
{
    batch = FirmnginHealthBatch();
    healthFillPlatform(batch);
    healthFillCpu(batch);

    const size_t internalTotal = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
    if (internalTotal > 0)
    {
        batch.internalHeapKnown = true;
        batch.internalHeapTotalBytes = static_cast<uint32_t>(internalTotal);
        batch.internalHeapFreeBytes = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        batch.internalHeapLargestBytes = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
        batch.internalHeapMinKnown = true;
        batch.internalHeapMinFreeBytes = static_cast<uint32_t>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    }

    // PSRAM is a separate allocatable pool, and a zero total means this chip or
    // this build has none: the block stays absent rather than reported as empty.
    const size_t externalTotal = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    if (externalTotal > 0)
    {
        batch.externalHeapKnown = true;
        batch.externalHeapTotalBytes = static_cast<uint32_t>(externalTotal);
        batch.externalHeapFreeBytes = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        batch.externalHeapLargestBytes = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
        batch.externalHeapMinKnown = true;
        batch.externalHeapMinFreeBytes = static_cast<uint32_t>(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM));
    }

    healthFillStorage(batch, reader, context);
}

#endif // ESP_PLATFORM
