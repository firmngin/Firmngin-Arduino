#include <unity.h>

#include "identity_meta.h"
#include "fng_fs.h"

void test_trim_strips_spaces_and_newline()
{
    TEST_ASSERT_EQUAL_STRING("value", fng_trim(FngText(" value \n")).c_str());
}

void test_split_meta_line()
{
    FngText key, value;
    TEST_ASSERT_TRUE(splitMetaLine(FngText("device_id=abc"), key, value));
    TEST_ASSERT_EQUAL_STRING("device_id", key.c_str());
    TEST_ASSERT_EQUAL_STRING("abc", value.c_str());
}

void test_split_meta_line_trims()
{
    FngText key, value;
    TEST_ASSERT_TRUE(splitMetaLine(FngText(" tls = ca "), key, value));
    TEST_ASSERT_EQUAL_STRING("tls", key.c_str());
    TEST_ASSERT_EQUAL_STRING("ca", value.c_str());
}

void test_split_meta_line_no_key_rejected()
{
    FngText key, value;
    TEST_ASSERT_FALSE(splitMetaLine(FngText("=value"), key, value));
}

void test_https_url_accepts_valid()
{
    TEST_ASSERT_TRUE(isValidHttpsBaseUrl(FngText("https://ota.firmngin.dev/api/v1")));
    TEST_ASSERT_TRUE(isValidHttpsBaseUrl(FngText("https://ota.firmngin.dev")));
}

void test_https_url_rejects_trailing_slash()
{
    TEST_ASSERT_FALSE(isValidHttpsBaseUrl(FngText("https://ota.firmngin.dev/api/v1/")));
}

void test_https_url_rejects_plain_http()
{
    TEST_ASSERT_FALSE(isValidHttpsBaseUrl(FngText("http://ota.firmngin.dev")));
}

void test_https_url_rejects_userinfo()
{
    TEST_ASSERT_FALSE(isValidHttpsBaseUrl(FngText("https://user@ota.firmngin.dev/api")));
}

void test_https_url_rejects_query_or_space()
{
    TEST_ASSERT_FALSE(isValidHttpsBaseUrl(FngText("https://ota.firmngin.dev/api?a=1")));
    TEST_ASSERT_FALSE(isValidHttpsBaseUrl(FngText("https://ota.firmngin.dev/api x")));
}

void test_stream_endpoint_accepts_wss_and_ws()
{
    TEST_ASSERT_TRUE(isValidStreamEndpoint(FngText("wss://astream.firmngin.dev/v1")));
    TEST_ASSERT_TRUE(isValidStreamEndpoint(FngText("ws://192.168.1.5:9000/stream")));
}

void test_stream_endpoint_rejects_ftp()
{
    TEST_ASSERT_FALSE(isValidStreamEndpoint(FngText("ftp://astream.firmngin.dev/v1")));
}

void test_stream_endpoint_rejects_empty_authority()
{
    TEST_ASSERT_FALSE(isValidStreamEndpoint(FngText("wss:///v1")));
}

void test_stream_endpoint_rejects_userinfo()
{
    TEST_ASSERT_FALSE(isValidStreamEndpoint(FngText("wss://user@astream.firmngin.dev/v1")));
}

void test_find_meta_value_returns_match()
{
    FngText meta = "device_id=abc\ntls=ca\nbroker_port=58884\n";
    FngText out;
    TEST_ASSERT_TRUE(findMetaValue(meta, "tls", out));
    TEST_ASSERT_EQUAL_STRING("ca", out.c_str());
    TEST_ASSERT_TRUE(findMetaValue(meta, "broker_port", out));
    TEST_ASSERT_EQUAL_STRING("58884", out.c_str());
    TEST_ASSERT_FALSE(findMetaValue(meta, "missing", out));
}

void test_parse_meta_full_record()
{
    FirmnginIdentityRecord out;
    FngText meta = "device_id=d1\ndevice_key=k1\ndecryptor=00112233445566778899aabbccddeeff\n"
                  "tls=ca\nbroker=asia-jkt1.firmngin.dev\nbroker_port=58884\n"
                  "api_base_url=https://api.firmngin.dev/api/v1\n"
                  "ota_base_url=https://ota.firmngin.dev/api/v1/ota\n";
    TEST_ASSERT_TRUE(parseMeta(meta, out));
    TEST_ASSERT_EQUAL_STRING("d1", out.deviceId.c_str());
    TEST_ASSERT_EQUAL_INT(58884, out.brokerPort);
    TEST_ASSERT_EQUAL_STRING("https://api.firmngin.dev/api/v1", out.apiBaseUrl.c_str());
}

void test_parse_meta_rejects_bad_endpoint()
{
    FirmnginIdentityRecord out;
    FngText meta = "device_id=d1\ndevice_key=k1\ndecryptor=00112233445566778899aabbccddeeff\n"
                  "tls=ca\napi_base_url=https://bad.api/\notа_base_url=https://ota.firmngin.dev\n";
    TEST_ASSERT_FALSE(parseMeta(meta, out));
}

void test_validate_record_accepts_complete()
{
    FirmnginIdentityRecord r;
    r.deviceId = "d1";
    r.deviceKey = "k1";
    r.decryptor = "00112233445566778899aabbccddeeff";
    r.tlsMode = "ca";
    r.caCert = "-----BEGIN CERTIFICATE-----\nx\n-----END CERTIFICATE-----";
    r.apiBaseUrl = "https://api.firmngin.dev/api/v1";
    r.otaBaseUrl = "https://ota.firmngin.dev/api/v1/ota";
    r.clientCert = "-----BEGIN CERTIFICATE-----\nx\n-----END CERTIFICATE-----";
    r.privateKey = "-----BEGIN PRIVATE KEY-----\nx\n-----END PRIVATE KEY-----";
    r.serviceCaCert = "-----BEGIN CERTIFICATE-----\nx\n-----END CERTIFICATE-----";
    TEST_ASSERT_TRUE(validateIdentityRecord(r));
    r.tlsMode = "fingerprint";
    r.fingerprintHex = "0011223344556677889900112233445566778899";
    TEST_ASSERT_FALSE(validateIdentityRecord(r));
    r.fingerprintHex = "00:11:22:33:44:55:66:77:88:99:00:11:22:33:44:55:66:77:88:99";
    TEST_ASSERT_FALSE(validateIdentityRecord(r));
    r.tlsMode = "ca";
    r.caCert = "";
    TEST_ASSERT_FALSE(validateIdentityRecord(r));
}

void test_validate_record_accepts_absent_or_empty_decryptor()
{
    FirmnginIdentityRecord r;
    r.deviceId = "d1";
    r.deviceKey = "k1";
    r.decryptor = "";
    r.tlsMode = "ca";
    r.caCert = "-----BEGIN CERTIFICATE-----\nx\n-----END CERTIFICATE-----";
    r.apiBaseUrl = "https://api.firmngin.dev/api/v1";
    r.otaBaseUrl = "https://ota.firmngin.dev/api/v1/ota";
    r.clientCert = "-----BEGIN CERTIFICATE-----\nx\n-----END CERTIFICATE-----";
    r.privateKey = "-----BEGIN PRIVATE KEY-----\nx\n-----END PRIVATE KEY-----";
    r.serviceCaCert = "-----BEGIN CERTIFICATE-----\nx\n-----END CERTIFICATE-----";
    TEST_ASSERT_TRUE(validateIdentityRecord(r));
    // An explicit strict caller can still require it, but flash identity does not.
    TEST_ASSERT_FALSE(validateIdentityRecord(r, true));
}

void test_validate_record_rejects_present_bad_decryptor()
{
    FirmnginIdentityRecord r;
    r.deviceId = "d1";
    r.deviceKey = "k1";
    r.decryptor = "abc";
    r.tlsMode = "ca";
    r.caCert = "-----BEGIN CERTIFICATE-----\nx\n-----END CERTIFICATE-----";
    r.apiBaseUrl = "https://api.firmngin.dev/api/v1";
    r.otaBaseUrl = "https://ota.firmngin.dev/api/v1/ota";
    r.clientCert = "-----BEGIN CERTIFICATE-----\nx\n-----END CERTIFICATE-----";
    r.privateKey = "-----BEGIN PRIVATE KEY-----\nx\n-----END PRIVATE KEY-----";
    r.serviceCaCert = "-----BEGIN CERTIFICATE-----\nx\n-----END CERTIFICATE-----";
    TEST_ASSERT_FALSE(validateIdentityRecord(r));
    TEST_ASSERT_FALSE(validateIdentityRecord(r, true));
}

void test_runtime_identity_allows_explicitly_disabled_e2ee_but_not_bad_tls()
{
    FirmnginIdentityRecord r;
    r.deviceId = "d1";
    r.deviceKey = "k1";
    r.tlsMode = "ca";
    r.apiBaseUrl = "https://api.firmngin.dev/api/v1";
    r.otaBaseUrl = "https://ota.firmngin.dev/api/v1/ota";
    r.caCert = r.clientCert = r.serviceCaCert = "-----BEGIN CERTIFICATE-----\nx\n-----END CERTIFICATE-----";
    r.privateKey = "-----BEGIN PRIVATE KEY-----\nx\n-----END PRIVATE KEY-----";
    TEST_ASSERT_TRUE(validateIdentityRecord(r, false));
    TEST_ASSERT_TRUE(validateIdentityRecord(r)); // decryptor is optional now
    r.decryptor = "not hex";
    TEST_ASSERT_FALSE(validateIdentityRecord(r, false));
    TEST_ASSERT_FALSE(validateIdentityRecord(r));
    r.decryptor = "";
    r.serviceCaCert = "";
    TEST_ASSERT_FALSE(validateIdentityRecord(r, false));
}

void test_parse_meta_without_decryptor_validates()
{
    FirmnginIdentityRecord r;
    FngText meta = "device_id=d1\ndevice_key=k1\ntls=ca\n"
                  "api_base_url=https://api.firmngin.dev/api/v1\n"
                  "ota_base_url=https://ota.firmngin.dev/api/v1/ota\n";
    TEST_ASSERT_TRUE(parseMeta(meta, r));
    TEST_ASSERT_EQUAL_UINT(0, r.decryptor.length());
    r.caCert = r.clientCert = r.serviceCaCert =
        "-----BEGIN CERTIFICATE-----\nx\n-----END CERTIFICATE-----";
    r.privateKey = "-----BEGIN PRIVATE KEY-----\nx\n-----END PRIVATE KEY-----";
    TEST_ASSERT_TRUE(validateIdentityRecord(r));
}

void test_fs_mount_formats_only_blank_or_explicit_provisioning()
{
    TEST_ASSERT_FALSE(fng_fs_mount_needs_format(false, true, true));
    TEST_ASSERT_FALSE(fng_fs_mount_needs_format(true, false, false));
    TEST_ASSERT_TRUE(fng_fs_mount_needs_format(true, true, false));
    TEST_ASSERT_TRUE(fng_fs_mount_needs_format(true, false, true));
}

void test_identity_recovery_no_marker_is_noop()
{
    IdentityRecoveryState st;
    st.commitMarker = false;
    st.active = ID_SET_INVALID;
    st.backup = ID_SET_VALID;
    st.staged = ID_SET_VALID;
    TEST_ASSERT_EQUAL_INT(ID_RECOVER_NONE, fng_identity_recovery_decide(st));
}

void test_identity_recovery_keeps_valid_active()
{
    IdentityRecoveryState st;
    st.commitMarker = true;
    st.active = ID_SET_VALID;
    st.backup = ID_SET_VALID;
    st.staged = ID_SET_VALID;
    TEST_ASSERT_EQUAL_INT(ID_RECOVER_KEEP_ACTIVE, fng_identity_recovery_decide(st));
}

void test_identity_recovery_never_deletes_unparseable_active_without_replacement()
{
    // Older firmware after a rollback may not parse a newer active format; with
    // no usable backup or staged set the destructive recovery must not delete it.
    IdentityRecoveryState st;
    st.commitMarker = true;
    st.active = ID_SET_INVALID;
    st.backup = ID_SET_NONE;
    st.staged = ID_SET_NONE;
    TEST_ASSERT_EQUAL_INT(ID_RECOVER_LEAVE_UNTOUCHED, fng_identity_recovery_decide(st));
}

void test_identity_recovery_ignores_invalid_backup_and_staged()
{
    IdentityRecoveryState st;
    st.commitMarker = true;
    st.active = ID_SET_INVALID;
    st.backup = ID_SET_INVALID;
    st.staged = ID_SET_PARTIAL;
    TEST_ASSERT_EQUAL_INT(ID_RECOVER_LEAVE_UNTOUCHED, fng_identity_recovery_decide(st));
}

void test_identity_recovery_installs_valid_staged_after_backup_interruption()
{
    // Power loss mid backup-rename: active and backup are partial, .next is whole.
    IdentityRecoveryState st;
    st.commitMarker = true;
    st.active = ID_SET_PARTIAL;
    st.backup = ID_SET_PARTIAL;
    st.staged = ID_SET_VALID;
    TEST_ASSERT_EQUAL_INT(ID_RECOVER_INSTALL_STAGED, fng_identity_recovery_decide(st));
}

void test_identity_recovery_installs_valid_staged_over_valid_backup()
{
    // Power loss after the backup phase and before the first staged rename.
    IdentityRecoveryState st;
    st.commitMarker = true;
    st.active = ID_SET_NONE;
    st.backup = ID_SET_VALID;
    st.staged = ID_SET_VALID;
    TEST_ASSERT_EQUAL_INT(ID_RECOVER_INSTALL_STAGED, fng_identity_recovery_decide(st));
}

void test_identity_recovery_restores_valid_backup_after_staged_interruption()
{
    // Power loss mid commit-rename: active and .next are partial, .bak is whole.
    IdentityRecoveryState st;
    st.commitMarker = true;
    st.active = ID_SET_PARTIAL;
    st.backup = ID_SET_VALID;
    st.staged = ID_SET_PARTIAL;
    TEST_ASSERT_EQUAL_INT(ID_RECOVER_RESTORE_BACKUP, fng_identity_recovery_decide(st));
}

void test_identity_recovery_requires_valid_backup_to_restore()
{
    IdentityRecoveryState st;
    st.commitMarker = true;
    st.active = ID_SET_PARTIAL;
    st.backup = ID_SET_PARTIAL;
    st.staged = ID_SET_PARTIAL;
    TEST_ASSERT_EQUAL_INT(ID_RECOVER_LEAVE_UNTOUCHED, fng_identity_recovery_decide(st));
}

void test_identity_recovery_exhaustive_state_table()
{
    const IdentitySetStatus statuses[] = {ID_SET_NONE, ID_SET_PARTIAL, ID_SET_INVALID, ID_SET_VALID};
    for (int marker = 0; marker <= 1; marker++)
    {
        for (int a = 0; a < 4; a++)
        {
            for (int b = 0; b < 4; b++)
            {
                for (int s = 0; s < 4; s++)
                {
                    IdentityRecoveryState st;
                    st.commitMarker = marker != 0;
                    st.active = statuses[a];
                    st.backup = statuses[b];
                    st.staged = statuses[s];
                    IdentityRecoveryAction expected;
                    if (!st.commitMarker)
                        expected = ID_RECOVER_NONE;
                    else if (st.active == ID_SET_VALID)
                        expected = ID_RECOVER_KEEP_ACTIVE;
                    else if (st.staged == ID_SET_VALID)
                        expected = ID_RECOVER_INSTALL_STAGED;
                    else if (st.backup == ID_SET_VALID)
                        expected = ID_RECOVER_RESTORE_BACKUP;
                    else
                        expected = ID_RECOVER_LEAVE_UNTOUCHED;
                    TEST_ASSERT_EQUAL_INT(expected, fng_identity_recovery_decide(st));
                }
            }
        }
    }
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_trim_strips_spaces_and_newline);
    RUN_TEST(test_split_meta_line);
    RUN_TEST(test_split_meta_line_trims);
    RUN_TEST(test_split_meta_line_no_key_rejected);
    RUN_TEST(test_https_url_accepts_valid);
    RUN_TEST(test_https_url_rejects_trailing_slash);
    RUN_TEST(test_https_url_rejects_plain_http);
    RUN_TEST(test_https_url_rejects_userinfo);
    RUN_TEST(test_https_url_rejects_query_or_space);
    RUN_TEST(test_stream_endpoint_accepts_wss_and_ws);
    RUN_TEST(test_stream_endpoint_rejects_ftp);
    RUN_TEST(test_stream_endpoint_rejects_empty_authority);
    RUN_TEST(test_stream_endpoint_rejects_userinfo);
    RUN_TEST(test_find_meta_value_returns_match);
    RUN_TEST(test_parse_meta_full_record);
    RUN_TEST(test_parse_meta_rejects_bad_endpoint);
    RUN_TEST(test_validate_record_accepts_complete);
    RUN_TEST(test_validate_record_accepts_absent_or_empty_decryptor);
    RUN_TEST(test_validate_record_rejects_present_bad_decryptor);
    RUN_TEST(test_runtime_identity_allows_explicitly_disabled_e2ee_but_not_bad_tls);
    RUN_TEST(test_parse_meta_without_decryptor_validates);
    RUN_TEST(test_fs_mount_formats_only_blank_or_explicit_provisioning);
    RUN_TEST(test_identity_recovery_no_marker_is_noop);
    RUN_TEST(test_identity_recovery_keeps_valid_active);
    RUN_TEST(test_identity_recovery_never_deletes_unparseable_active_without_replacement);
    RUN_TEST(test_identity_recovery_ignores_invalid_backup_and_staged);
    RUN_TEST(test_identity_recovery_installs_valid_staged_after_backup_interruption);
    RUN_TEST(test_identity_recovery_installs_valid_staged_over_valid_backup);
    RUN_TEST(test_identity_recovery_restores_valid_backup_after_staged_interruption);
    RUN_TEST(test_identity_recovery_requires_valid_backup_to_restore);
    RUN_TEST(test_identity_recovery_exhaustive_state_table);
    return UNITY_END();
}
