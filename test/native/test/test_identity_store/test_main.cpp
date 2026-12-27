#include <unity.h>

#include <map>
#include <string>

#include "identity_store.h"

namespace
{
    struct PowerLoss
    {
    };

    // In-memory file system injected into the shipped IdentityStore sequencing.
    // crashAt throws after the Nth mutating op (power cut); failAt returns false
    // on the Nth mutating op without applying it (injected write/remove/rename
    // failure) and lets the failure paths run.
    struct MemoryFs
    {
        std::map<std::string, std::string> files;
        int mutations = 0;
        int crashAt = -1;
        int failAt = -1;
        int failures = 0;
    };

    struct MemoryOps
    {
        MemoryFs *fs;

        bool exists(const char *path) { return fs->files.count(path) != 0; }

        bool read(const char *path, FngText &out)
        {
            auto it = fs->files.find(path);
            if (it == fs->files.end())
                return false;
            out = it->second.c_str();
            return true;
        }

        bool write(const char *path, const FngText &content)
        {
            const int index = ++fs->mutations;
            if (index == fs->failAt)
            {
                ++fs->failures;
                return false;
            }
            fs->files[path] = std::string(content.c_str(), content.length());
            if (index == fs->crashAt)
                throw PowerLoss{};
            return true;
        }

        bool remove(const char *path)
        {
            const int index = ++fs->mutations;
            if (index == fs->failAt)
            {
                ++fs->failures;
                return false;
            }
            fs->files.erase(path);
            if (index == fs->crashAt)
                throw PowerLoss{};
            return true;
        }

        bool rename(const char *from, const char *to)
        {
            const int index = ++fs->mutations;
            if (index == fs->failAt)
            {
                ++fs->failures;
                return false;
            }
            auto it = fs->files.find(from);
            if (it != fs->files.end())
            {
                std::string value = it->second;
                fs->files.erase(it);
                fs->files[to] = value;
            }
            if (index == fs->crashAt)
                throw PowerLoss{};
            return true;
        }
    };

    MemoryFs cleanCopy(const MemoryFs &state)
    {
        MemoryFs out;
        out.files = state.files;
        return out;
    }

    // git HEAD's record contract: tls=fingerprint is valid without a CA file
    // (save() skips writing an empty CA). The working tree's validateIdentityRecord
    // currently accepts tls=ca only; the storage sequencing is shared.
    bool validateFingerprintCapable(const FirmnginIdentityRecord &record)
    {
        if (record.deviceId.length() == 0 || record.deviceKey.length() == 0)
            return false;
        if (record.tlsMode != "ca" && record.tlsMode != "fingerprint")
            return false;
        if (!isValidHttpsBaseUrl(record.apiBaseUrl) || !isValidHttpsBaseUrl(record.otaBaseUrl))
            return false;
        if (!isCertificatePEM(record.clientCert) || !isPrivateKeyPEM(record.privateKey))
            return false;
        if (!isCertificatePEM(record.serviceCaCert))
            return false;
        if (record.tlsMode == "ca" && !isCertificatePEM(record.caCert))
            return false;
        if (record.tlsMode == "fingerprint" && !isHexValue(record.fingerprintHex, 40))
            return false;
        return true;
    }

    std::string tagged(const char *prefix, const char *tag)
    {
        return std::string(prefix) + "-" + tag;
    }

    FngText pemText(const char *beginMarker, const char *kind, const char *tag, const char *endMarker)
    {
        std::string s = std::string(beginMarker) + "\n" + tagged(kind, tag) + "\n" + endMarker + "\n";
        return FngText(s.c_str());
    }

    FirmnginIdentityRecord makeRecord(const char *tag, bool withCa)
    {
        FirmnginIdentityRecord r;
        r.deviceId = FngText(tagged("device", tag).c_str());
        r.deviceKey = FngText(tagged("key", tag).c_str());
        r.tlsMode = withCa ? "ca" : "fingerprint";
        if (withCa)
            r.caCert = pemText("-----BEGIN CERTIFICATE-----", "CA", tag, "-----END CERTIFICATE-----");
        else
            r.fingerprintHex = FngText(std::string(40, tag[0] == 'o' ? 'a' : 'b').c_str());
        r.clientCert = pemText("-----BEGIN CERTIFICATE-----", "CLIENT", tag, "-----END CERTIFICATE-----");
        r.privateKey = pemText("-----BEGIN PRIVATE KEY-----", "PRIVATE", tag, "-----END PRIVATE KEY-----");
        r.serviceCaCert = pemText("-----BEGIN CERTIFICATE-----", "SERVICE", tag, "-----END CERTIFICATE-----");
        r.apiBaseUrl = "https://api.firmngin.dev/api/v1";
        r.otaBaseUrl = "https://ota.firmngin.dev/api/v1/ota";
        r.brokerPort = DEFAULT_MQTT_PORT;
        return r;
    }

    bool sameIdentity(const FirmnginIdentityRecord &got, const FirmnginIdentityRecord &want)
    {
        return got.deviceId == want.deviceId && got.deviceKey == want.deviceKey &&
               got.tlsMode == want.tlsMode && got.fingerprintHex == want.fingerprintHex &&
               got.caCert == want.caCert && got.serviceCaCert == want.serviceCaCert &&
               got.clientCert == want.clientCert && got.privateKey == want.privateKey &&
               got.apiBaseUrl == want.apiBaseUrl && got.otaBaseUrl == want.otaBaseUrl &&
               got.brokerPort == want.brokerPort;
    }

    bool recoverAndLoad(const MemoryFs &state, IdentityRecordValidator validator, FirmnginIdentityRecord &out)
    {
        MemoryFs fs = cleanCopy(state);
        MemoryOps ops{&fs};
        IdentityStore<MemoryOps> store(ops, defaultIdentityLayout(), validator);
        return store.load(out);
    }

    // After a clean reboot recovery, load() must yield exactly the complete OLD
    // or complete NEW identity. Nothing is allowed only when no old existed.
    void assertRecoversTo(const MemoryFs &state, const FirmnginIdentityRecord &oldRecord, bool oldValid,
                          const FirmnginIdentityRecord &newRecord, IdentityRecordValidator validator,
                          const char *context)
    {
        FirmnginIdentityRecord got;
        const bool loaded = recoverAndLoad(state, validator, got);
        if (!loaded)
            TEST_ASSERT_FALSE_MESSAGE(oldValid, context);
        else
            TEST_ASSERT_TRUE_MESSAGE((oldValid && sameIdentity(got, oldRecord)) || sameIdentity(got, newRecord), context);
    }

    void assertSaveSucceedsAndLoads(const MemoryFs &state, const FirmnginIdentityRecord &fresh,
                                    IdentityRecordValidator validator)
    {
        MemoryFs fs = cleanCopy(state);
        MemoryOps ops{&fs};
        IdentityStore<MemoryOps> store(ops, defaultIdentityLayout(), validator);
        TEST_ASSERT_TRUE_MESSAGE(store.save(fresh), "save() must succeed from every reachable state");
        FirmnginIdentityRecord got;
        MemoryFs post = cleanCopy(fs);
        MemoryOps ops2{&post};
        IdentityStore<MemoryOps> store2(ops2, defaultIdentityLayout(), validator);
        TEST_ASSERT_TRUE(store2.load(got));
        TEST_ASSERT_TRUE_MESSAGE(sameIdentity(got, fresh), "saved identity must load back complete");
    }

    void exerciseCrashPoints(const MemoryFs &base, const FirmnginIdentityRecord &oldRecord, bool oldValid,
                             const FirmnginIdentityRecord &newRecord, IdentityRecordValidator validator,
                             const FirmnginIdentityRecord &fresh)
    {
        bool anyCrash = false;
        for (int n = 1; n <= 200; n++)
        {
            MemoryFs fs = cleanCopy(base);
            fs.crashAt = n;
            MemoryOps ops{&fs};
            IdentityStore<MemoryOps> store(ops, defaultIdentityLayout(), validator);
            bool crashed = false;
            try
            {
                store.save(newRecord);
            }
            catch (const PowerLoss &)
            {
                crashed = true;
            }
            if (!crashed)
                break;
            anyCrash = true;
            assertRecoversTo(fs, oldRecord, oldValid, newRecord, validator, "power loss during save");
            assertSaveSucceedsAndLoads(fs, fresh, validator);

            // Nested: power loss at every M during the recovery that follows.
            for (int m = 1; m <= 200; m++)
            {
                MemoryFs nested = cleanCopy(fs);
                nested.crashAt = m;
                MemoryOps ops2{&nested};
                IdentityStore<MemoryOps> store2(ops2, defaultIdentityLayout(), validator);
                FirmnginIdentityRecord ignored;
                bool crashedAgain = false;
                try
                {
                    store2.load(ignored);
                }
                catch (const PowerLoss &)
                {
                    crashedAgain = true;
                }
                if (!crashedAgain)
                    break;
                assertRecoversTo(nested, oldRecord, oldValid, newRecord, validator, "nested power loss during recovery");
                assertSaveSucceedsAndLoads(nested, fresh, validator);
            }

            // Nested: injected mutation failure at every M during recovery.
            for (int m = 1; m <= 200; m++)
            {
                MemoryFs nested = cleanCopy(fs);
                nested.failAt = m;
                MemoryOps ops3{&nested};
                IdentityStore<MemoryOps> store3(ops3, defaultIdentityLayout(), validator);
                FirmnginIdentityRecord ignored;
                store3.load(ignored);
                if (nested.failures == 0)
                    break;
                assertRecoversTo(nested, oldRecord, oldValid, newRecord, validator,
                                 "injected mutation failure during recovery");
                assertSaveSucceedsAndLoads(nested, fresh, validator);
            }
        }
        TEST_ASSERT_TRUE_MESSAGE(anyCrash, "save() must perform mutating operations");
    }

    void exerciseFailurePoints(const MemoryFs &base, const FirmnginIdentityRecord &oldRecord, bool oldValid,
                               const FirmnginIdentityRecord &newRecord, IdentityRecordValidator validator,
                               const FirmnginIdentityRecord &fresh)
    {
        bool anyFailure = false;
        for (int n = 1; n <= 200; n++)
        {
            MemoryFs fs = cleanCopy(base);
            fs.failAt = n;
            MemoryOps ops{&fs};
            IdentityStore<MemoryOps> store(ops, defaultIdentityLayout(), validator);
            const bool saved = store.save(newRecord);
            if (fs.failures == 0)
                break;
            anyFailure = true;
            TEST_ASSERT_FALSE_MESSAGE(saved, "injected mutation failure must fail save()");
            assertRecoversTo(fs, oldRecord, oldValid, newRecord, validator, "injected mutation failure during save");
            assertSaveSucceedsAndLoads(fs, fresh, validator);
        }
        TEST_ASSERT_TRUE_MESSAGE(anyFailure, "save() must exercise mutating operations");
    }
}

void test_save_over_existing_power_loss_and_failure_matrix()
{
    const FirmnginIdentityRecord oldRecord = makeRecord("old", true);
    const FirmnginIdentityRecord newRecord = makeRecord("new", true);
    const FirmnginIdentityRecord fresh = makeRecord("fresh", true);
    MemoryFs base;
    MemoryOps ops{&base};
    IdentityStore<MemoryOps> store(ops);
    TEST_ASSERT_TRUE(store.save(oldRecord));
    exerciseCrashPoints(base, oldRecord, true, newRecord, fng_identity_record_valid, fresh);
    exerciseFailurePoints(base, oldRecord, true, newRecord, fng_identity_record_valid, fresh);
}

void test_first_save_power_loss_and_failure_matrix()
{
    const FirmnginIdentityRecord oldRecord = makeRecord("old", true); // never installed
    const FirmnginIdentityRecord newRecord = makeRecord("new", true);
    const FirmnginIdentityRecord fresh = makeRecord("fresh", true);
    MemoryFs base; // empty file system
    exerciseCrashPoints(base, oldRecord, false, newRecord, fng_identity_record_valid, fresh);
    exerciseFailurePoints(base, oldRecord, false, newRecord, fng_identity_record_valid, fresh);
}

void test_fingerprint_without_ca_is_valid_and_survives_power_loss()
{
    const FirmnginIdentityRecord oldFp = makeRecord("old", false);
    const FirmnginIdentityRecord newFp = makeRecord("new", false);
    const FirmnginIdentityRecord oldCa = makeRecord("old", true);
    const FirmnginIdentityRecord newCa = makeRecord("new", true);
    const FirmnginIdentityRecord fresh = makeRecord("fresh", false);

    MemoryFs fpBase;
    MemoryOps ops{&fpBase};
    IdentityStore<MemoryOps> store(ops, defaultIdentityLayout(), validateFingerprintCapable);
    TEST_ASSERT_TRUE(store.save(oldFp));
    TEST_ASSERT_EQUAL_INT(ID_SET_VALID, store.classifyPathSet(store.layout.active));
    TEST_ASSERT_FALSE(store.fileExists(store.layout.active.caCert));
    FirmnginIdentityRecord loaded;
    TEST_ASSERT_TRUE(store.load(loaded));
    TEST_ASSERT_TRUE(sameIdentity(loaded, oldFp));

    exerciseCrashPoints(fpBase, oldFp, true, newFp, validateFingerprintCapable, fresh);

    // Fingerprint old (no CA) -> CA new.
    exerciseCrashPoints(fpBase, oldFp, true, newCa, validateFingerprintCapable, fresh);

    // CA old (with CA) -> fingerprint new: a stale CA file must not survive.
    MemoryFs caBase;
    MemoryOps caOps{&caBase};
    IdentityStore<MemoryOps> caStore(caOps, defaultIdentityLayout(), validateFingerprintCapable);
    TEST_ASSERT_TRUE(caStore.save(oldCa));
    exerciseCrashPoints(caBase, oldCa, true, newFp, validateFingerprintCapable, fresh);
}

void test_unparseable_active_without_valid_source_is_untouched()
{
    MemoryFs base;
    const std::string paths[] = {
        "/firmnginfs/meta.txt",
        "/firmnginfs/client.pem",
        "/firmnginfs/private.pem",
        "/firmnginfs/ca.pem",
        "/firmnginfs/service_ca.pem",
        "/firmnginfs/commit.pending"};
    for (const auto &path : paths)
        base.files[path] = "garbage-not-a-valid-identity-" + path;
    const auto before = base.files;

    MemoryFs fs = cleanCopy(base);
    MemoryOps ops{&fs};
    IdentityStore<MemoryOps> store(ops);
    FirmnginIdentityRecord ignore;
    TEST_ASSERT_FALSE(store.load(ignore));
    TEST_ASSERT_TRUE(fs.files == before);

    assertSaveSucceedsAndLoads(base, makeRecord("fresh", true), fng_identity_record_valid);
}

void test_upgrade_loads_legacy_identity_with_broker_ca_without_writing_flash()
{
    MemoryFs fs;
    MemoryOps ops{&fs};
    IdentityStore<MemoryOps> oldStore(ops, defaultIdentityLayout(), validateFingerprintCapable);
    FirmnginIdentityRecord legacy = makeRecord("old", false);
    legacy.caCert = makeRecord("old", true).caCert;
    TEST_ASSERT_TRUE(oldStore.save(legacy));
    const auto before = fs.files;

    IdentityStore<MemoryOps> store(ops);
    FirmnginIdentityRecord loaded;
    TEST_ASSERT_TRUE(store.load(loaded));
    FirmnginIdentityRecord expected = legacy;
    expected.tlsMode = "ca";
    expected.fingerprintHex = "";
    TEST_ASSERT_TRUE(sameIdentity(loaded, expected));
    TEST_ASSERT_TRUE(fs.files == before);
    TEST_ASSERT_FALSE(store.save(legacy));
    TEST_ASSERT_TRUE(fs.files == before);
}

void test_upgrade_rejects_legacy_identity_without_broker_ca()
{
    MemoryFs fs;
    MemoryOps ops{&fs};
    IdentityStore<MemoryOps> oldStore(ops, defaultIdentityLayout(), validateFingerprintCapable);
    TEST_ASSERT_TRUE(oldStore.save(makeRecord("old", false)));
    const auto before = fs.files;

    IdentityStore<MemoryOps> store(ops);
    FirmnginIdentityRecord loaded;
    TEST_ASSERT_FALSE(store.load(loaded));
    TEST_ASSERT_TRUE(fs.files == before);
}

void test_upgrade_recovers_legacy_backup_with_broker_ca()
{
    MemoryFs fs;
    MemoryOps ops{&fs};
    IdentityStore<MemoryOps> oldStore(ops, defaultIdentityLayout(), validateFingerprintCapable);
    FirmnginIdentityRecord legacy = makeRecord("old", false);
    legacy.caCert = makeRecord("old", true).caCert;
    TEST_ASSERT_TRUE(oldStore.save(legacy));
    const auto &active = oldStore.layout.active;
    const auto &backup = oldStore.layout.backup;
    TEST_ASSERT_TRUE(ops.rename(active.meta, backup.meta));
    TEST_ASSERT_TRUE(ops.rename(active.clientCert, backup.clientCert));
    TEST_ASSERT_TRUE(ops.rename(active.privateKey, backup.privateKey));
    TEST_ASSERT_TRUE(ops.rename(active.caCert, backup.caCert));
    TEST_ASSERT_TRUE(ops.rename(active.serviceCaCert, backup.serviceCaCert));
    TEST_ASSERT_TRUE(ops.write(oldStore.layout.marker, FngText("1")));

    IdentityStore<MemoryOps> store(ops);
    FirmnginIdentityRecord loaded;
    TEST_ASSERT_TRUE(store.load(loaded));
    TEST_ASSERT_EQUAL_STRING("ca", loaded.tlsMode.c_str());
    TEST_ASSERT_EQUAL_STRING(legacy.caCert.c_str(), loaded.caCert.c_str());
    TEST_ASSERT_FALSE(fs.files.count(oldStore.layout.marker));
    // Read the original record with the legacy validator, without applying the
    // current firmware's load-time conversion a second time.
    TEST_ASSERT_TRUE(oldStore.loadRecord(active, loaded));
    TEST_ASSERT_TRUE(sameIdentity(loaded, legacy));
}

void test_save_succeeds_on_top_of_stale_marker_and_unparseable_active()
{
    MemoryFs base;
    base.files["/firmnginfs/meta.txt"] = "newer-format-meta-unparseable-by-old-firmware";
    base.files["/firmnginfs/client.pem"] = "garbage";
    base.files["/firmnginfs/commit.pending"] = "1";
    const auto before = base.files;

    MemoryFs fs = cleanCopy(base);
    MemoryOps ops{&fs};
    IdentityStore<MemoryOps> store(ops);
    FirmnginIdentityRecord ignore;
    TEST_ASSERT_FALSE(store.load(ignore));
    TEST_ASSERT_TRUE(fs.files == before);

    assertSaveSucceedsAndLoads(base, makeRecord("fresh", true), fng_identity_record_valid);
}

void setUp(void) {}
void tearDown(void) {}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_save_over_existing_power_loss_and_failure_matrix);
    RUN_TEST(test_first_save_power_loss_and_failure_matrix);
    RUN_TEST(test_fingerprint_without_ca_is_valid_and_survives_power_loss);
    RUN_TEST(test_unparseable_active_without_valid_source_is_untouched);
    RUN_TEST(test_upgrade_loads_legacy_identity_with_broker_ca_without_writing_flash);
    RUN_TEST(test_upgrade_rejects_legacy_identity_without_broker_ca);
    RUN_TEST(test_upgrade_recovers_legacy_backup_with_broker_ca);
    RUN_TEST(test_save_succeeds_on_top_of_stale_marker_and_unparseable_active);
    return UNITY_END();
}
