#ifndef FNG_FS_H
#define FNG_FS_H

// LittleFS mount helper shared by both frameworks.
//
// The Arduino LittleFS class mounts partition label "spiffs" at base path
// "/littlefs" (its .begin() defaults). Library files live under that mount, so
// the C-API registration here uses the same base + label: existing provisioned
// devices keep reading their files. All access then happens through the VFS
// (stdio fopen/stat/remove/rename/mkdir), which routes through esp_vfs in both
// Arduino-ESP32 and pure ESP-IDF.
//
// Arduino builds may still use the LittleFS sketch API: the helper is
// idempotent because it only registers when the label is not already mounted.

#include "fng_compat.h"

// Pure decision: format only on a failed mount when the partition is blank or
// the caller explicitly allows it (factory/identity provisioning).
inline bool fng_fs_mount_needs_format(bool mountFailed, bool partitionBlank, bool allowFormat)
{
    return mountFailed && (partitionBlank || allowFormat);
}

#if defined(ESP_PLATFORM)
#include "esp_littlefs.h"
#include "esp_partition.h"
#include <sys/stat.h>
#include <sys/types.h>

#define FNG_FS_MOUNT_BASE "/littlefs"
#define FNG_FS_PARTITION_LABEL "spiffs"

inline bool fng_fs_mounted()
{
    size_t total = 0, used = 0;
    return esp_littlefs_info(FNG_FS_PARTITION_LABEL, &total, &used) == ESP_OK;
}

// True only when every byte of the filesystem partition is erased (0xFF).
// Called on the failure path before any format so a non-blank filesystem from
// a newer driver/firmware is never wiped by a failed mount.
inline bool fng_fs_partition_blank()
{
    const esp_partition_t *partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, FNG_FS_PARTITION_LABEL);
    if (partition == nullptr)
        return false;
    uint8_t buffer[128];
    for (size_t offset = 0; offset < partition->size; offset += sizeof(buffer))
    {
        const size_t chunk = (partition->size - offset) < sizeof(buffer)
                                 ? (partition->size - offset)
                                 : sizeof(buffer);
        if (esp_partition_read(partition, offset, buffer, chunk) != ESP_OK)
            return false;
        for (size_t i = 0; i < chunk; ++i)
            if (buffer[i] != 0xFF)
                return false;
    }
    return true;
}

// allowFormat is for explicit factory/identity provisioning only; normal users
// (identity load, offline queue, health info) must never format on mount fail.
inline bool fng_fs_mount(bool allowFormat = false)
{
    if (fng_fs_mounted())
        return true;
    esp_vfs_littlefs_conf_t conf{};
    conf.base_path = FNG_FS_MOUNT_BASE;
    conf.partition_label = FNG_FS_PARTITION_LABEL;
    conf.format_if_mount_failed = false;
    if (esp_vfs_littlefs_register(&conf) == ESP_OK)
        return true;
    const bool partitionBlank = !allowFormat && fng_fs_partition_blank();
    if (!fng_fs_mount_needs_format(true, partitionBlank, allowFormat))
        return false;
    if (esp_littlefs_format(FNG_FS_PARTITION_LABEL) != ESP_OK)
        return false;
    return esp_vfs_littlefs_register(&conf) == ESP_OK;
}

inline void fng_fs_unmount()
{
    if (fng_fs_mounted())
        esp_vfs_littlefs_unregister(FNG_FS_PARTITION_LABEL);
}

// Full VFS path existence probe (mount-relative paths must already be resolved
// via fng_fs_path()).
inline bool fng_fs_file_exists(const char *path)
{
    if (path == nullptr)
        return false;
    struct stat st = {};
    return stat(path, &st) == 0;
}
#endif // ESP_PLATFORM

// Arduino LittleFS.open("/x") resolves to the VFS path <mount>/x; sketch-side
// absolute-seeming paths are relative to the mount. Translate the same way.
inline FngText fng_fs_path(const char *path)
{
#if defined(ESP_PLATFORM)
    return FngText(FNG_FS_MOUNT_BASE) + path;
#else
    (void)path;
    return FngText();
#endif
}

#endif // FNG_FS_H
