#include "firmngin_health.h"

#include <algorithm>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#if defined(ESP_PLATFORM)
#include <esp_system.h>
#endif

bool FngHealthScheduler::configure(bool enabled, uint32_t intervalMs)
{
    if (!enabled)
    {
        // A disable never depends on the cadence: an out-of-range value must not
        // keep reporting running, and a caller that only wants to stop does not
        // have to restate the interval it set before.
        _config.enabled = false;
        _due = false;
        return true;
    }

    if (intervalMs < FNG_HEALTH_MIN_INTERVAL_MS || intervalMs > FNG_HEALTH_MAX_INTERVAL_MS)
        return false;

    const bool wasEnabled = _config.enabled;
    _config.enabled = true;
    _config.intervalMs = intervalMs;

    // Turning it on sends the first report at once, so the dashboard shows a
    // device that just took the setting instead of waiting one interval.
    if (!wasEnabled)
        _due = true;
    // An interval change while enabled keeps the current window: the new value
    // applies from the last send, never as a second immediate report.
    return true;
}

void FngHealthScheduler::linkUp()
{
    // A report from before the outage no longer describes the device, so the
    // first poll after a reconnect reports at once and starts a new window.
    if (_config.enabled)
        _due = true;
}

bool FngHealthScheduler::poll(uint32_t nowMs)
{
    if (!_config.enabled)
        return false;
    if (!_due && static_cast<uint32_t>(nowMs - _lastMs) < _config.intervalMs)
        return false;
    _due = false;
    _lastMs = nowMs;
    return true;
}

namespace
{
// Bounded writer. Every append is all-or-nothing: on overflow the caller
// restores the position it recorded, so the buffer never keeps half a number.
struct HealthJson
{
    char *buf;
    size_t cap;
    size_t pos;
    bool full;
};

bool put(HealthJson &out, const char *fmt, ...)
{
    if (out.full)
        return false;
    const size_t left = out.cap - out.pos;
    va_list args;
    va_start(args, fmt);
    const int written = vsnprintf(out.buf + out.pos, left, fmt, args);
    va_end(args);
    if (written < 0 || static_cast<size_t>(written) >= left)
    {
        out.full = true;
        return false;
    }
    out.pos += static_cast<size_t>(written);
    return true;
}

// Appends `"key":<rendered>`. A group that does not fit is dropped whole.
bool putGroup(HealthJson &out, bool &first, const char *key, const char *rendered)
{
    const size_t mark = out.pos;
    const bool wasFirst = first;
    bool ok = first || put(out, ",");
    if (ok)
        ok = put(out, "\"%s\":%s", key, rendered);
    if (!ok)
    {
        out.pos = mark;
        out.full = false;
        first = wasFirst;
        return false;
    }
    first = false;
    return true;
}

// {"0":12,"1":8} — core indexes as keys, only the measured cores.
bool renderCpu(char *out, size_t cap, const FirmnginHealthBatch &batch, uint8_t coreCount)
{
    if (coreCount == 0)
        return false;
    size_t pos = 0;
    int written = snprintf(out, cap, "{");
    if (written < 0 || static_cast<size_t>(written) >= cap)
        return false;
    pos = static_cast<size_t>(written);
    for (uint8_t core = 0; core < coreCount; core++)
    {
        written = snprintf(out + pos, cap - pos, "%s\"%u\":%u", core == 0 ? "" : ",",
                           static_cast<unsigned>(core), static_cast<unsigned>(batch.cpuUsagePct[core]));
        if (written < 0 || static_cast<size_t>(written) >= cap - pos)
            return false;
        pos += static_cast<size_t>(written);
    }
    written = snprintf(out + pos, cap - pos, "}");
    return written > 0 && static_cast<size_t>(written) < cap - pos;
}

// {"total":N,"free":N,"largest":N[,"min":N]}
bool renderHeap(char *out, size_t cap, bool minKnown, uint32_t totalBytes, uint32_t freeBytes,
                uint32_t largestBytes, uint32_t minFreeBytes)
{
    int written = snprintf(out, cap, "{\"total\":%lu,\"free\":%lu,\"largest\":%lu",
                           static_cast<unsigned long>(totalBytes), static_cast<unsigned long>(freeBytes),
                           static_cast<unsigned long>(largestBytes));
    if (written < 0 || static_cast<size_t>(written) >= cap)
        return false;
    size_t pos = static_cast<size_t>(written);
    if (minKnown)
    {
        written = snprintf(out + pos, cap - pos, ",\"min\":%lu", static_cast<unsigned long>(minFreeBytes));
        if (written < 0 || static_cast<size_t>(written) >= cap - pos)
            return false;
        pos += static_cast<size_t>(written);
    }
    written = snprintf(out + pos, cap - pos, "}");
    return written > 0 && static_cast<size_t>(written) < cap - pos;
}

// Volume id the server accepts: [a-z0-9_-], 1..16 characters, never rewritten.
// The label the app declared is the id; an unusable label is skipped instead of
// being turned into a different volume.
bool storageId(const char *label, char *out, size_t cap)
{
    if (label == nullptr || label[0] == '\0' || cap < 2)
        return false;
    size_t length = 0;
    for (const char *c = label; *c != '\0'; c++, length++)
    {
        if (length + 1 >= cap || length >= 16)
            return false;
        char folded = *c;
        if (folded >= 'A' && folded <= 'Z')
            folded = static_cast<char>(folded - 'A' + 'a');
        const bool valid = (folded >= 'a' && folded <= 'z') || (folded >= '0' && folded <= '9') ||
                           folded == '_' || folded == '-';
        if (!valid)
            return false;
        out[length] = folded;
    }
    out[length] = '\0';
    return length > 0;
}

// NVS reports entry counts; one entry is 32 bytes (nvs_constants.h, unchanged
// across IDF 4.x and 5.x). Bytes are what the server stores, so the conversion
// happens here, once.
const uint32_t kHealthNvsEntryBytes = 32;

// [{"id":"sd","total":N,"free":N}, ...] — the server derives used % from the pair.
// Written straight into the report buffer (no scratch copy): the array is the only
// group whose size scales with what the device has, and a group that does not fit
// is rolled back whole so the JSON stays valid.
bool appendStorage(HealthJson &out, bool &first, const FirmnginHealthBatch &batch)
{
    const uint8_t storageCount = std::min<uint8_t>(batch.storageCount, FNG_HEALTH_MAX_STORAGE);
    if (storageCount == 0)
        return false;
    const size_t mark = out.pos;
    const bool wasFirst = first;
    bool ok = (first || put(out, ",")) && put(out, "\"fs\":[");

    size_t entries = 0;
    for (uint8_t i = 0; ok && i < storageCount; i++)
    {
        const FirmnginHealthStorage &volume = batch.storage[i];
        char id[FNG_HEALTH_STORAGE_LABEL_MAX];
        if (!storageId(volume.label, id, sizeof(id)) || volume.totalBytes == 0)
            continue;
        const uint64_t used = volume.usedBytes > volume.totalBytes ? volume.totalBytes : volume.usedBytes;
        ok = put(out, "%s{\"id\":\"%s\",\"total\":%llu,\"free\":%llu}", entries == 0 ? "" : ",", id,
                 static_cast<unsigned long long>(volume.totalBytes),
                 static_cast<unsigned long long>(volume.totalBytes - used));
        entries++;
    }
    if (ok && entries > 0)
        ok = put(out, "]");
    if (!ok || entries == 0)
    {
        out.pos = mark;
        out.full = false;
        first = wasFirst;
        return false;
    }
    first = false;
    return true;
}
} // namespace

size_t fng_health_build_report(char *out, size_t capacity, const FirmnginHealthBatch &batch,
                               uint32_t intervalMs, uint64_t epochMs)
{
    if (out == nullptr || capacity < 64)
        return 0;

    HealthJson json = {out, capacity, 0, false};
    if (!put(json, "{\"t\":\"r\""))
        return 0;
    // No synchronised clock: leave `ts` out so the server stamps its receive time.
    if (epochMs > 0 && !put(json, ",\"ts\":%llu", static_cast<unsigned long long>(epochMs)))
        return 0;
    // The interval is the device's own setting, reported so a consumer can tell
    // two devices (or two firmware builds) apart without being told out of band.
    if (!put(json, ",\"iv\":%lu", static_cast<unsigned long>(intervalMs)))
        return 0;
    if (!put(json, ",\"m\":{"))
        return 0;

    // Small scratch for the fixed groups (the widest is a heap block, 77 chars).
    // The storage array is written straight into the report buffer instead.
    char group[96];
    bool first = true;

    const uint8_t coreCount = std::min<uint8_t>(batch.coreCount, FNG_HEALTH_MAX_CORES);
    if (coreCount > 0)
    {
        snprintf(group, sizeof(group), "%u", static_cast<unsigned>(coreCount));
        putGroup(json, first, "core_total", group);
    }

    if (batch.cpuUsageKnown && renderCpu(group, sizeof(group), batch, coreCount))
        putGroup(json, first, "cpu", group);

    if (batch.internalHeapKnown &&
        renderHeap(group, sizeof(group), batch.internalHeapMinKnown, batch.internalHeapTotalBytes,
                   batch.internalHeapFreeBytes, batch.internalHeapLargestBytes, batch.internalHeapMinFreeBytes))
        putGroup(json, first, "hi", group);

    if (batch.externalHeapKnown &&
        renderHeap(group, sizeof(group), batch.externalHeapMinKnown, batch.externalHeapTotalBytes,
                   batch.externalHeapFreeBytes, batch.externalHeapLargestBytes, batch.externalHeapMinFreeBytes))
        putGroup(json, first, "he", group);

    appendStorage(json, first, batch);

    if (batch.flashKnown && batch.flashSizeBytes > 0)
    {
        snprintf(group, sizeof(group), "%lu", static_cast<unsigned long>(batch.flashSizeBytes));
        putGroup(json, first, "flash", group);
    }

    if (batch.otaKnown && batch.otaCapacityBytes > 0)
    {
        snprintf(group, sizeof(group), "%lu", static_cast<unsigned long>(batch.otaCapacityBytes));
        putGroup(json, first, "ota_capacity", group);
    }

    if (batch.nvsKnown && batch.nvsTotalEntries > 0)
    {
        const uint32_t freeEntries = batch.nvsFreeEntries > batch.nvsTotalEntries
                                         ? batch.nvsTotalEntries
                                         : batch.nvsFreeEntries;
        const unsigned long total = static_cast<unsigned long>(batch.nvsTotalEntries * kHealthNvsEntryBytes);
        const unsigned long used =
            static_cast<unsigned long>((batch.nvsTotalEntries - freeEntries) * kHealthNvsEntryBytes);
        snprintf(group, sizeof(group), "%lu", total);
        putGroup(json, first, "nvs_total", group);
        snprintf(group, sizeof(group), "%lu", used);
        putGroup(json, first, "nvs_used", group);
    }

    if (batch.resetReasonKnown)
    {
        const char *reason = fng_health_reset_reason(batch.resetReason);
        if (reason != nullptr)
        {
            snprintf(group, sizeof(group), "\"%s\"", reason);
            putGroup(json, first, "reset", group);
        }
    }

    if (!put(json, "}}"))
        return 0;
    // put() always NUL-terminates through vsnprintf; the length is what the
    // publish path needs.
    return json.pos;
}

const char *fng_health_reset_reason(uint8_t reason)
{
#if defined(ESP_PLATFORM)
    // Values come from esp_reset_reason_t; the enum is used instead of the raw
    // numbers so a changed enum is a compile error, not a wrong label.
    switch (static_cast<esp_reset_reason_t>(reason))
    {
    case ESP_RST_POWERON:
        return "poweron";
    case ESP_RST_EXT:
        return "external";
    case ESP_RST_SW:
        return "sw_reset";
    case ESP_RST_PANIC:
        return "panic";
    case ESP_RST_INT_WDT:
        return "int_wdt";
    case ESP_RST_TASK_WDT:
        return "task_wdt";
    case ESP_RST_WDT:
        return "wdt";
    case ESP_RST_DEEPSLEEP:
        return "deep_sleep";
    case ESP_RST_BROWNOUT:
        return "brownout";
    case ESP_RST_SDIO:
        return "sdio";
    case ESP_RST_UNKNOWN:
    default:
        return nullptr;
    }
#else
    (void)reason;
    return nullptr;
#endif
}
