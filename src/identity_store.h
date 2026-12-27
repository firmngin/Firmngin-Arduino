#ifndef FNG_IDENTITY_STORE_H
#define FNG_IDENTITY_STORE_H

// Identity file-set sequencing, shared by the ESP build and the native
// power-loss simulation tests. The file system is injected as an ops type with:
//   bool exists(const char *path);
//   bool read(const char *path, FngText &out);
//   bool write(const char *path, const FngText &content);
//   bool remove(const char *path);
//   bool rename(const char *from, const char *to);
// Every replacement invalidates the active meta first and writes meta last, so
// no intermediate file mix can validate. A source set stays intact until the
// active set validates from it.

#include "identity_meta.h"

typedef bool (*IdentityRecordValidator)(const FirmnginIdentityRecord &record);

inline bool fng_identity_record_valid(const FirmnginIdentityRecord &record)
{
    return validateIdentityRecord(record);
}

struct IdentityPaths
{
    const char *meta;
    const char *clientCert;
    const char *privateKey;
    const char *caCert;
    const char *serviceCaCert;
};

struct IdentityStorageLayout
{
    IdentityPaths active;
    IdentityPaths staged;
    IdentityPaths backup;
    const char *marker;
};

inline IdentityStorageLayout defaultIdentityLayout()
{
    IdentityStorageLayout layout = {
        {"/firmnginfs/meta.txt", "/firmnginfs/client.pem", "/firmnginfs/private.pem", "/firmnginfs/ca.pem", "/firmnginfs/service_ca.pem"},
        {"/firmnginfs/meta.next", "/firmnginfs/client.next", "/firmnginfs/private.next", "/firmnginfs/ca.next", "/firmnginfs/service_ca.next"},
        {"/firmnginfs/meta.bak", "/firmnginfs/client.bak", "/firmnginfs/private.bak", "/firmnginfs/ca.bak", "/firmnginfs/service_ca.bak"},
        "/firmnginfs/commit.pending"};
    return layout;
}

template <typename Ops>
struct IdentityStore
{
    Ops &ops;
    IdentityStorageLayout layout;
    IdentityRecordValidator validate;

    IdentityStore(Ops &ops_, const IdentityStorageLayout &layout_ = defaultIdentityLayout(),
                  IdentityRecordValidator validate_ = fng_identity_record_valid)
        : ops(ops_), layout(layout_), validate(validate_) {}

    bool fileExists(const char *path) { return ops.exists(path); }

    bool readTextFile(const char *path, FngText &out)
    {
        if (!ops.exists(path))
        {
            out = "";
            return false;
        }
        return ops.read(path, out);
    }

    bool writeTextFile(const char *path, const FngText &content) { return ops.write(path, content); }

    // True when the path is absent after the call. Never assumes a silent remove.
    bool removeFile(const char *path)
    {
        if (!ops.exists(path))
            return true;
        return ops.remove(path) && !ops.exists(path);
    }

    bool removePathSet(const IdentityPaths &paths)
    {
        bool ok = removeFile(paths.meta);
        ok = removeFile(paths.clientCert) && ok;
        ok = removeFile(paths.privateKey) && ok;
        ok = removeFile(paths.caCert) && ok;
        ok = removeFile(paths.serviceCaCert) && ok;
        return ok;
    }

    bool anyPathExists(const IdentityPaths &paths)
    {
        return fileExists(paths.meta) || fileExists(paths.clientCert) || fileExists(paths.privateKey) ||
               fileExists(paths.caCert) || fileExists(paths.serviceCaCert);
    }

    bool renameFile(const char *from, const char *to)
    {
        if (!fileExists(from))
            return true;
        if (fileExists(to) && !removeFile(to))
            return false;
        return ops.rename(from, to) && fileExists(to) && !fileExists(from);
    }

private:
    bool loadRecord(const IdentityPaths &paths, FirmnginIdentityRecord &out, bool allowLegacy)
    {
        out = FirmnginIdentityRecord();
        FngText meta;
        if (!readTextFile(paths.meta, meta) || !parseMeta(meta, out))
            return false;
        readTextFile(paths.clientCert, out.clientCert);
        readTextFile(paths.privateKey, out.privateKey);
        const bool brokerCaLoaded = readTextFile(paths.caCert, out.caCert);
        readTextFile(paths.serviceCaCert, out.serviceCaCert);

        // Older firmware accepted this label but used the stored broker CA for
        // MQTT. Keep the original files readable by the previous OTA slot.
        if (allowLegacy && out.tlsMode == "fingerprint" && isHexValue(out.fingerprintHex, 40) &&
            brokerCaLoaded && isCertificatePEM(out.caCert))
        {
            out.tlsMode = "ca";
            out.fingerprintHex = "";
        }
        return validate(out);
    }

public:
    bool loadRecord(const IdentityPaths &paths, FirmnginIdentityRecord &out)
    {
        return loadRecord(paths, out, false);
    }

    IdentitySetStatus classifyPathSet(const IdentityPaths &paths)
    {
        // File presence only separates NONE/PARTIAL/INVALID after validation.
        FirmnginIdentityRecord record;
        if (loadRecord(paths, record, true))
            return ID_SET_VALID;
        const bool meta = fileExists(paths.meta);
        const bool client = fileExists(paths.clientCert);
        const bool priv = fileExists(paths.privateKey);
        const bool ca = fileExists(paths.caCert);
        const bool service = fileExists(paths.serviceCaCert);
        if (!meta && !client && !priv && !ca && !service)
            return ID_SET_NONE;
        if (!meta || !client || !priv || !service)
            return ID_SET_PARTIAL;
        return ID_SET_INVALID;
    }

    bool copyFileIfPresent(const char *sourcePath, const char *destPath)
    {
        if (!fileExists(sourcePath))
            return true;
        FngText content;
        return readTextFile(sourcePath, content) && writeTextFile(destPath, content);
    }

    // Used when a backup rename failed partway: .bak files came from the same
    // active set, so copying them back restores that identity, never a mix.
    bool restoreBackupOverActive()
    {
        bool restored = true;
        restored = copyFileIfPresent(layout.backup.clientCert, layout.active.clientCert) && restored;
        restored = copyFileIfPresent(layout.backup.privateKey, layout.active.privateKey) && restored;
        restored = copyFileIfPresent(layout.backup.caCert, layout.active.caCert) && restored;
        restored = copyFileIfPresent(layout.backup.serviceCaCert, layout.active.serviceCaCert) && restored;
        restored = copyFileIfPresent(layout.backup.meta, layout.active.meta) && restored;
        if (!restored)
            return false;
        FirmnginIdentityRecord record;
        return loadRecord(layout.active, record, true);
    }

    // Install a complete, validated source (.next or .bak) over the active set.
    // The active meta is removed first and written last, so every intermediate
    // state fails validation; the source stays intact until active validates.
    bool installPathSet(const IdentityPaths &source)
    {
        if (classifyPathSet(source) != ID_SET_VALID)
            return false;
        FngText meta, client, priv, ca, service;
        const bool hasCa = fileExists(source.caCert);
        if (!readTextFile(source.meta, meta) || !readTextFile(source.clientCert, client) ||
            !readTextFile(source.privateKey, priv) || !readTextFile(source.serviceCaCert, service) ||
            (hasCa && !readTextFile(source.caCert, ca)))
            return false;
        if (!removeFile(layout.active.meta) || fileExists(layout.active.meta))
            return false;
        if (!writeTextFile(layout.active.clientCert, client) ||
            !writeTextFile(layout.active.privateKey, priv) ||
            !writeTextFile(layout.active.serviceCaCert, service))
            return false;
        if (hasCa)
        {
            if (!writeTextFile(layout.active.caCert, ca))
                return false;
        }
        else if (!removeFile(layout.active.caCert))
        {
            return false;
        }
        if (!writeTextFile(layout.active.meta, meta))
            return false;
        FirmnginIdentityRecord installed;
        return loadRecord(layout.active, installed, true);
    }

    // True when the caller may proceed: active is usable or nothing validated.
    // False only when a valid source could not be installed or leftovers of a
    // successful recovery could not be cleared.
    bool recoverInterruptedCommit()
    {
        IdentityRecoveryState state;
        state.commitMarker = fileExists(layout.marker);
        if (!state.commitMarker)
            return true;
        state.active = classifyPathSet(layout.active);
        state.backup = classifyPathSet(layout.backup);
        state.staged = classifyPathSet(layout.staged);
        const IdentityRecoveryAction action = fng_identity_recovery_decide(state);
        switch (action)
        {
        case ID_RECOVER_KEEP_ACTIVE:
            break;
        case ID_RECOVER_INSTALL_STAGED:
            if (!installPathSet(layout.staged))
                return false;
            break;
        case ID_RECOVER_RESTORE_BACKUP:
            if (!installPathSet(layout.backup))
                return false;
            break;
        case ID_RECOVER_NONE:
            return true;
        case ID_RECOVER_LEAVE_UNTOUCHED:
        default:
            // Keep every file and the marker: load() fails, and a later save()
            // or provisioning replaces the state from a fresh validated stage.
            return true;
        }
        const bool backupCleared = removePathSet(layout.backup);
        const bool stagedCleared = removePathSet(layout.staged);
        const bool markerCleared = removeFile(layout.marker);
        return backupCleared && stagedCleared && markerCleared;
    }

    bool commitStagedIdentity()
    {
        FirmnginIdentityRecord staged;
        if (!loadRecord(layout.staged, staged))
            return false;
        if (!removePathSet(layout.backup))
            return false;
        if (!writeTextFile(layout.marker, FngText("1")))
            return false;

        bool backupOK = true;
        backupOK = renameFile(layout.active.clientCert, layout.backup.clientCert) && backupOK;
        backupOK = renameFile(layout.active.privateKey, layout.backup.privateKey) && backupOK;
        backupOK = renameFile(layout.active.caCert, layout.backup.caCert) && backupOK;
        backupOK = renameFile(layout.active.serviceCaCert, layout.backup.serviceCaCert) && backupOK;
        backupOK = renameFile(layout.active.meta, layout.backup.meta) && backupOK;
        if (!backupOK)
        {
            if (restoreBackupOverActive())
            {
                if (!removePathSet(layout.backup) || !removePathSet(layout.staged) || !removeFile(layout.marker))
                    return false;
            }
            // Otherwise leave marker + intact .next: next boot installs it.
            return false;
        }

        bool commitOK = true;
        commitOK = renameFile(layout.staged.clientCert, layout.active.clientCert) && commitOK;
        commitOK = renameFile(layout.staged.privateKey, layout.active.privateKey) && commitOK;
        commitOK = renameFile(layout.staged.caCert, layout.active.caCert) && commitOK;
        commitOK = renameFile(layout.staged.serviceCaCert, layout.active.serviceCaCert) && commitOK;
        commitOK = renameFile(layout.staged.meta, layout.active.meta) && commitOK;

        FirmnginIdentityRecord committed;
        if (!commitOK || !loadRecord(layout.active, committed))
        {
            // Only restore a backup that itself validates; never delete active
            // files without a complete valid replacement.
            if (classifyPathSet(layout.backup) == ID_SET_VALID && installPathSet(layout.backup))
            {
                if (!removePathSet(layout.backup) || !removePathSet(layout.staged) || !removeFile(layout.marker))
                    return false;
            }
            return false;
        }
        if (!removePathSet(layout.backup))
            return false;
        return removeFile(layout.marker);
    }

    bool save(const FirmnginIdentityRecord &record)
    {
        if (!validate(record))
            return false;
        if (!recoverInterruptedCommit())
            return false;
        if (!removePathSet(layout.staged))
            return false;

        FngText meta;
        meta += "device_id=" + record.deviceId + "\n";
        meta += "device_key=" + record.deviceKey + "\n";
        if (record.decryptor.length() > 0)
            meta += "decryptor=" + record.decryptor + "\n";
        meta += "tls=" + record.tlsMode + "\n";
        if (record.fingerprintHex.length() > 0)
            meta += "fingerprint=" + record.fingerprintHex + "\n";
        if (record.brokerAddr.length() > 0)
            meta += "broker=" + record.brokerAddr + "\n";
        meta += "broker_port=" + FngText(record.brokerPort > 0 ? record.brokerPort : DEFAULT_MQTT_PORT) + "\n";
        meta += "api_base_url=" + record.apiBaseUrl + "\n";
        meta += "ota_base_url=" + record.otaBaseUrl + "\n";
        if (record.audioStreamUrl.length() > 0)
            meta += "audio_stream_url=" + record.audioStreamUrl + "\n";
        if (record.audioStreamToken.length() > 0)
            meta += "audio_stream_token=" + record.audioStreamToken + "\n";

        const bool staged =
            writeTextFile(layout.staged.clientCert, record.clientCert) &&
            writeTextFile(layout.staged.privateKey, record.privateKey) &&
            (record.caCert.length() == 0 || writeTextFile(layout.staged.caCert, record.caCert)) &&
            writeTextFile(layout.staged.serviceCaCert, record.serviceCaCert) &&
            writeTextFile(layout.staged.meta, meta);
        const bool saved = staged && commitStagedIdentity();
        if (!staged || (!saved && !fileExists(layout.marker)))
        {
            if (!removePathSet(layout.staged))
                return false;
        }
        return saved;
    }

    bool load(FirmnginIdentityRecord &out)
    {
        recoverInterruptedCommit();
        return loadRecord(layout.active, out, true);
    }
};

#endif // FNG_IDENTITY_STORE_H
