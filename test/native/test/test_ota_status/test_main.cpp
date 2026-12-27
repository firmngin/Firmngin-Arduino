#include <unity.h>

#include "ota_status.h"

void test_verification_codes_map_to_wire_otc()
{
    TEST_ASSERT_EQUAL_STRING("KEY_UNTRUSTED",
                             fng_ota_failure_code_for_verification(
                                 "OTA_MANIFEST_KEY_UNKNOWN: Manifest signing key is not trusted"));
    TEST_ASSERT_EQUAL_STRING("SIGNATURE_INVALID",
                             fng_ota_failure_code_for_verification(
                                 "OTA_MANIFEST_SIGNATURE_INVALID: Manifest signature is invalid"));
    TEST_ASSERT_EQUAL_STRING("TARGET_MISMATCH",
                             fng_ota_failure_code_for_verification(
                                 "OTA_MANIFEST_TARGET_MISMATCH: Manifest target does not match this device"));
    TEST_ASSERT_EQUAL_STRING("DOWNGRADE_REFUSED",
                             fng_ota_failure_code_for_verification(
                                 "OTA_SECURITY_VERSION_ROLLBACK: Manifest security version is lower than installed"));
    TEST_ASSERT_EQUAL_STRING("HASH_MISMATCH",
                             fng_ota_failure_code_for_verification(
                                 "OTA_MANIFEST_INVALID: Manifest fields are missing or invalid"));
    TEST_ASSERT_EQUAL_STRING("KEY_UNTRUSTED",
                             fng_ota_failure_code_for_verification(
                                 "OTA_PUBLISHER_KEY_MISMATCH: Device publisher key differs from server"));
    TEST_ASSERT_EQUAL_STRING("SIGNATURE_INVALID",
                             fng_ota_failure_code_for_verification(
                                 "OTA_SIGNATURE_INVALID: Firmware signature verification failed"));
}

void test_unknown_or_missing_code_is_omitted()
{
    TEST_ASSERT_EQUAL_STRING("", fng_ota_failure_code_for_verification(nullptr));
    TEST_ASSERT_EQUAL_STRING("", fng_ota_failure_code_for_verification(""));
    TEST_ASSERT_EQUAL_STRING("", fng_ota_failure_code_for_verification("OTA requires HTTPS"));
}

void test_confirmed_version_prefers_last_ok_while_pending()
{
    TEST_ASSERT_EQUAL_STRING("1.0.0", fng_ota_confirmed_version("1.0.0", "1.1.0", true));
    TEST_ASSERT_EQUAL_STRING("", fng_ota_confirmed_version("", "1.1.0", true));
    TEST_ASSERT_EQUAL_STRING("1.1.0", fng_ota_confirmed_version("1.0.0", "1.1.0", false));
    TEST_ASSERT_EQUAL_STRING("1.1.0", fng_ota_confirmed_version("", "1.1.0", false));
    TEST_ASSERT_EQUAL_STRING("", fng_ota_confirmed_version(nullptr, nullptr, false));
}

void test_copy_bounded_truncates_and_handles_null()
{
    char out[5] = "xxxx";
    fng_ota_copy_bounded(out, sizeof(out), "ABCDEFGH");
    TEST_ASSERT_EQUAL_STRING("ABCD", out);
    fng_ota_copy_bounded(out, sizeof(out), "AB");
    TEST_ASSERT_EQUAL_STRING("AB", out);
    fng_ota_copy_bounded(out, sizeof(out), nullptr);
    TEST_ASSERT_EQUAL_STRING("", out);
}

void setUp(void) {}
void tearDown(void) {}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_verification_codes_map_to_wire_otc);
    RUN_TEST(test_unknown_or_missing_code_is_omitted);
    RUN_TEST(test_confirmed_version_prefers_last_ok_while_pending);
    RUN_TEST(test_copy_bounded_truncates_and_handles_null);
    return UNITY_END();
}
