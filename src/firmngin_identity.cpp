#include "firmngin_identity.h"
#include "fng_fs.h"
#include "identity_meta.h"
#include "identity_store.h"

#if defined(ESP_PLATFORM)
#include <sys/stat.h>
#include <sys/types.h>
#include <cstdio>
#endif

namespace
{
    static const char *IDENTITY_DIR = "/firmnginfs";

    static const char *LEGACY_META_PATH = "/firmngin/meta.txt";
    static const char *LEGACY_CLIENT_CERT_PATH = "/firmngin/client.pem";
    static const char *LEGACY_PRIVATE_KEY_PATH = "/firmngin/private.pem";
    static const char *LEGACY_CA_CERT_PATH = "/firmngin/ca.pem";
    static const char *LEGACY_SERVICE_CA_CERT_PATH = "/firmngin/service_ca.pem";

    bool isDirectory(const char *path)
    {
#if defined(ESP_PLATFORM)
        struct stat st = {};
        return stat(fng_fs_path(path).c_str(), &st) == 0 && S_ISDIR(st.st_mode);
#else
        (void)path;
        return false;
#endif
    }

    bool mountFS(bool allowFormat = false)
    {
#if defined(ESP_PLATFORM)
        return fng_fs_mount(allowFormat);
#else
        (void)allowFormat;
        return false;
#endif
    }

    void unmountFS()
    {
#if defined(ESP_PLATFORM)
        fng_fs_unmount();
#endif
    }

    bool fileExists(const char *path)
    {
#if defined(ESP_PLATFORM)
        struct stat st = {};
        return stat(fng_fs_path(path).c_str(), &st) == 0;
#else
        (void)path;
        return false;
#endif
    }

    bool ensureIdentityDirectory()
    {
#if defined(ESP_PLATFORM)
        if (isDirectory(IDENTITY_DIR))
            return true;
        return mkdir(fng_fs_path(IDENTITY_DIR).c_str(), 0775) == 0 || isDirectory(IDENTITY_DIR);
#else
        return false;
#endif
    }

    bool readTextFile(const char *path, FngText &out)
    {
#if defined(ESP_PLATFORM)
        if (!fileExists(path))
        {
            out = "";
            return false;
        }
        FILE *file = fopen(fng_fs_path(path).c_str(), "r");
        if (file == nullptr)
            return false;
        out = "";
        char buf[512];
        size_t read = 0;
        while ((read = fread(buf, 1, sizeof(buf), file)) > 0)
        {
            // Cap identity files: PEM bundles are a few KB; a flash-corrupted
            // giant file must not churn the heap on a 320 KB device.
            if (out.length() > 16384)
            {
                fclose(file);
                return false;
            }
            fng_append(out, buf, read);
        }
        fclose(file);
        return out.length() > 0;
#else
        (void)path;
        (void)out;
        return false;
#endif
    }

    bool writeTextFile(const char *path, const FngText &content)
    {
#if defined(ESP_PLATFORM)
        if (!ensureIdentityDirectory())
            return false;
        FILE *file = fopen(fng_fs_path(path).c_str(), "w");
        if (file == nullptr)
            return false;
        const size_t written = content.length() == 0 ? 0u : fwrite(content.c_str(), 1, content.length(), file);
        const bool closeOK = fclose(file) == 0;
        return written == content.length() && closeOK;
#else
        (void)path;
        (void)content;
        return false;
#endif
    }

    struct EspFileOps
    {
        bool exists(const char *path) { return fileExists(path); }
        bool read(const char *path, FngText &out) { return readTextFile(path, out); }
        bool write(const char *path, const FngText &content) { return writeTextFile(path, content); }

        bool remove(const char *path)
        {
#if defined(ESP_PLATFORM)
            return ::remove(fng_fs_path(path).c_str()) == 0;
#else
            (void)path;
            return false;
#endif
        }

        bool rename(const char *from, const char *to)
        {
#if defined(ESP_PLATFORM)
            return ::rename(fng_fs_path(from).c_str(), fng_fs_path(to).c_str()) == 0;
#else
            (void)from;
            (void)to;
            return false;
#endif
        }
    };

    IdentityStore<EspFileOps> &identityStore()
    {
        static EspFileOps ops;
        static IdentityStore<EspFileOps> store(ops);
        return store;
    }

#if defined(ARDUINO) && defined(FIRMNGIN_FACTORY_SERIAL) && (FIRMNGIN_FACTORY_SERIAL != 0)
    FngText gMetaBuffer;
    FngText gPendingCertKind;
    FngText gPendingCertBody;
#endif
}

namespace FirmnginIdentity
{
    bool isProvisioned()
    {
        FirmnginIdentityRecord record;
        return load(record);
    }

    bool load(FirmnginIdentityRecord &out)
    {
#if !defined(ESP_PLATFORM)
        (void)out;
        return false;
#else
        if (!mountFS())
            return false;
        const bool loaded = identityStore().load(out);
        unmountFS();
        return loaded;
#endif
    }

    bool save(const FirmnginIdentityRecord &record)
    {
#if !defined(ESP_PLATFORM)
        (void)record;
        return false;
#else
        if (!validateIdentityRecord(record))
            return false;
        if (!mountFS(true))
            return false;
        const bool saved = identityStore().save(record);
        unmountFS();
        return saved;
#endif
    }

    bool clear()
    {
#if !defined(ESP_PLATFORM)
        return false;
#else
        if (!mountFS())
            return false;
        IdentityStore<EspFileOps> &store = identityStore();
        store.removePathSet(store.layout.active);
        store.removePathSet(store.layout.staged);
        store.removePathSet(store.layout.backup);
        store.removeFile(store.layout.marker);
        store.removeFile(LEGACY_META_PATH);
        store.removeFile(LEGACY_CLIENT_CERT_PATH);
        store.removeFile(LEGACY_PRIVATE_KEY_PATH);
        store.removeFile(LEGACY_CA_CERT_PATH);
        store.removeFile(LEGACY_SERVICE_CA_CERT_PATH);
        const bool cleared =
            !store.anyPathExists(store.layout.active) &&
            !store.anyPathExists(store.layout.staged) &&
            !store.anyPathExists(store.layout.backup) &&
            !store.fileExists(store.layout.marker) &&
            !store.fileExists(LEGACY_META_PATH) &&
            !store.fileExists(LEGACY_CLIENT_CERT_PATH) &&
            !store.fileExists(LEGACY_PRIVATE_KEY_PATH) &&
            !store.fileExists(LEGACY_CA_CERT_PATH) &&
            !store.fileExists(LEGACY_SERVICE_CA_CERT_PATH);
        unmountFS();
        return cleared;
#endif
    }

    bool applyRuntimeCredentials(FirmnginIdentityRecord &record)
    {
        return load(record);
    }

#if defined(ARDUINO) && defined(FIRMNGIN_FACTORY_SERIAL) && (FIRMNGIN_FACTORY_SERIAL != 0)
    void pollSerialProvision()
    {
        // loop() calls this every pass: a half-sent line must not block it for the
        // Stream default of 1 s, so the read waits at most 50 ms for the newline.
        Serial.setTimeout(50);
        while (Serial.available() > 0)
        {
            FngText line = Serial.readStringUntil('\n');
            line = fng_trim(line);
            if (line.length() == 0)
                continue;

            if (line == "FNGIN_HELLO")
            {
                Serial.println("FNGIN:hello protocol=3 service_ca service_endpoint");
                continue;
            }

            if (fng_startsWith(line, "FNGIN_META "))
            {
                FngText metaLine = fng_substring(line, static_cast<int>(FngText("FNGIN_META ").length()));
                if (fng_startsWith(metaLine, "device_id="))
                {
                    if (!mountFS(true))
                    {
                        Serial.println("FNGIN:provision_failed storage");
                        continue;
                    }
                    IdentityStore<EspFileOps> &store = identityStore();
                    if (!store.recoverInterruptedCommit() || !store.removePathSet(store.layout.staged))
                    {
                        unmountFS();
                        Serial.println("FNGIN:provision_failed storage");
                        continue;
                    }
                    unmountFS();
                    gMetaBuffer = "";
                    gPendingCertKind = "";
                    gPendingCertBody = "";
                }
                gMetaBuffer += metaLine;
                gMetaBuffer += "\n";
                Serial.println("FNGIN:meta_ok");
                continue;
            }

            if (fng_startsWith(line, "FNGIN_CERT "))
            {
                int kindStart = static_cast<int>(FngText("FNGIN_CERT ").length());
                int space = fng_indexOf(line, ' ', kindStart);
                if (space < 0)
                    continue;
                gPendingCertKind = fng_substring(line, kindStart, space);
                gPendingCertBody = fng_substring(line, space + 1);
                Serial.println("FNGIN:cert_part");
                continue;
            }

            if (line == "FNGIN_CERT_END")
            {
                gPendingCertBody = fng_replace_all(gPendingCertBody, "\\n", "\n");
                if (!mountFS(true))
                {
                    Serial.println("FNGIN:provision_failed storage");
                    continue;
                }
                IdentityStore<EspFileOps> &store = identityStore();
                bool stored = false;
                bool supportedKind = true;
                if (gPendingCertKind == "client")
                    stored = isCertificatePEM(gPendingCertBody) &&
                             store.writeTextFile(store.layout.staged.clientCert, gPendingCertBody);
                else if (gPendingCertKind == "private")
                    stored = isPrivateKeyPEM(gPendingCertBody) &&
                             store.writeTextFile(store.layout.staged.privateKey, gPendingCertBody);
                else if (gPendingCertKind == "ca")
                    stored = isCertificatePEM(gPendingCertBody) &&
                             store.writeTextFile(store.layout.staged.caCert, gPendingCertBody);
                else if (gPendingCertKind == "service_ca")
                    stored = isCertificatePEM(gPendingCertBody) &&
                             store.writeTextFile(store.layout.staged.serviceCaCert, gPendingCertBody);
                else
                    supportedKind = false;
                unmountFS();
                gPendingCertKind = "";
                gPendingCertBody = "";
                if (!supportedKind)
                {
                    Serial.println("FNGIN:provision_failed certificate");
                    continue;
                }
                if (!stored)
                {
                    Serial.println("FNGIN:provision_failed certificate");
                    continue;
                }
                Serial.println("FNGIN:cert_ok");
                continue;
            }

            if (line == "FNGIN_DONE")
            {
                FngText apiBaseUrl;
                FngText otaBaseUrl;
                if (!findMetaValue(gMetaBuffer, "api_base_url", apiBaseUrl) || !isValidHttpsBaseUrl(apiBaseUrl))
                {
                    Serial.println("FNGIN:provision_failed endpoint");
                    continue;
                }
                if (!findMetaValue(gMetaBuffer, "ota_base_url", otaBaseUrl) || !isValidHttpsBaseUrl(otaBaseUrl))
                {
                    Serial.println("FNGIN:provision_failed endpoint");
                    continue;
                }
                if (!mountFS(true))
                {
                    Serial.println("FNGIN:provision_failed storage");
                    continue;
                }
                IdentityStore<EspFileOps> &store = identityStore();
                if (!store.writeTextFile(store.layout.staged.meta, gMetaBuffer))
                {
                    unmountFS();
                    Serial.println("FNGIN:provision_failed storage");
                    continue;
                }

                FirmnginIdentityRecord staged;
                if (!store.loadRecord(store.layout.staged, staged))
                {
                    store.removeFile(store.layout.staged.meta);
                    unmountFS();
                    Serial.println("FNGIN:provision_failed identity");
                    continue;
                }

                if (!store.commitStagedIdentity())
                {
                    unmountFS();
                    Serial.println("FNGIN:provision_failed storage");
                    continue;
                }
                unmountFS();
                gMetaBuffer = "";
                Serial.println("FNGIN:identity_saved");
                fng_delay_ms(250);
                fng_restart();
            }
        }
    }
#else
    void pollSerialProvision()
    {
#if defined(FIRMNGIN_FACTORY_SERIAL) && (FIRMNGIN_FACTORY_SERIAL != 0)
        // Factory serial provisioning is an Arduino-side flow (Serial-based).
        // Pure IDF firmware provisions out-of-band; nothing to poll here.
#endif
    }
#endif
}
