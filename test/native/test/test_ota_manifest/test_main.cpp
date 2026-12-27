#include <unity.h>

#include <string.h>

#include "ota_manifest.h"
#include "ota_progress.h"
#include "ota_rollback.h"

void test_valid_sha256_accepted()
{
    FngText h = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    TEST_ASSERT_TRUE(isValidOTAHash(h));
}

void test_short_sha256_rejected()
{
    FngText h = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcde";
    TEST_ASSERT_FALSE(isValidOTAHash(h));
}

void test_long_sha256_rejected()
{
    FngText h = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdefff";
    TEST_ASSERT_FALSE(isValidOTAHash(h));
}

void test_uppercase_sha256_accepted()
{
    FngText h = "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF";
    TEST_ASSERT_TRUE(isValidOTAHash(h));
}

void test_non_hex_sha256_rejected()
{
    FngText h = "0123456789ggdef0123456789abcdef0123456789abcdef0123456789abcdef";
    TEST_ASSERT_FALSE(isValidOTAHash(h));
}

void test_valid_firmware_id_accepted()
{
    TEST_ASSERT_TRUE(isValidFirmwareID("2f6a3c1e-8b4d-4e2a-9c10-7a55d1e0f2b3"));
}

void test_short_firmware_id_rejected()
{
    TEST_ASSERT_FALSE(isValidFirmwareID("2f6a3c1e-8b4d-4e2a-9c10-7a55d1e0f2b"));
}

void test_wrong_dash_positions_rejected()
{
    // dash at index 7 instead of 8
    TEST_ASSERT_FALSE(isValidFirmwareID("2f6a3c1-e8b4d-4e2a-9c10-7a55d1e0f2b3"));
}

void test_non_hex_firmware_id_rejected()
{
    TEST_ASSERT_FALSE(isValidFirmwareID("2f6a3c1e-8b4d-4e2a-9c10-7a55d1e0f2bg"));
}

void test_null_firmware_id_rejected()
{
    TEST_ASSERT_FALSE(isValidFirmwareID(nullptr));
}

void test_query_params_encode_specials()
{
    char query[64] = {};
    size_t length = 0;
    TEST_ASSERT_TRUE(appendOTAQueryParameter(query, sizeof(query), length, "v", "1 2&3"));
    // space -> %20, & -> %26
    TEST_ASSERT_EQUAL_STRING("v=1%202%263", query);
}

void test_query_params_first_needs_no_separator()
{
    char query[16] = {};
    size_t length = 0;
    TEST_ASSERT_TRUE(appendOTAQueryParameter(query, sizeof(query), length, "a", "b"));
    TEST_ASSERT_EQUAL_STRING("a=b", query);
}

void test_query_params_chain_with_ampersand()
{
    char query[32] = {};
    size_t length = 0;
    TEST_ASSERT_TRUE(appendOTAQueryParameter(query, sizeof(query), length, "a", "1"));
    TEST_ASSERT_TRUE(appendOTAQueryParameter(query, sizeof(query), length, "b", "2"));
    TEST_ASSERT_EQUAL_STRING("a=1&b=2", query);
}

void test_query_params_overflow_rejected()
{
    char query[8] = {};
    size_t length = 0;
    TEST_ASSERT_TRUE(appendOTAQueryParameter(query, sizeof(query), length, "a", "1"));
    // b=22 does not fit into 8 bytes
    TEST_ASSERT_FALSE(appendOTAQueryParameter(query, sizeof(query), length, "b", "22"));
}

void test_empty_value_encodes_nothing()
{
    char query[16] = {};
    size_t length = 0;
    TEST_ASSERT_TRUE(appendOTAQueryParameter(query, sizeof(query), length, "k", ""));
    TEST_ASSERT_EQUAL_STRING("k=", query);
}

void test_stall_not_exceeded_before_budget()
{
    TEST_ASSERT_FALSE(otaStallExceeded(14000UL, 0UL, 15000UL));
}

void test_stall_exceeded_after_budget()
{
    TEST_ASSERT_TRUE(otaStallExceeded(16000UL, 0UL, 15000UL));
}

void test_stall_check_is_wrap_safe()
{
    // millis() wraps after ~49.7 days on the 32-bit device (unsigned long is
    // 32-bit there, 64-bit on this host). The constants below carry the same
    // verdict whichever width: wrap-true (66536 ms), wrap-false (1016 ms).
    TEST_ASSERT_TRUE(otaStallExceeded(1000UL, 0xFFFFFFFFFFFF0000UL, 15000UL));  // far past wrap
    TEST_ASSERT_FALSE(otaStallExceeded(1000UL, 0xFFFFFFFFFFFFFFF0UL, 15000UL)); // just past wrap
}

struct ReportStore
{
    bool report = false;
    bool message = false;
    bool code = false;
    bool failErase = false;
    int erases = 0;

    bool isKey(const char *key) const
    {
        if (strcmp(key, "boot_report") == 0)
            return report;
        if (strcmp(key, "boot_message") == 0)
            return message;
        return strcmp(key, "boot_code") == 0 ? code : false;
    }

    bool remove(const char *key)
    {
        ++erases;
        if (failErase || !isKey(key))
            return false; // Match Arduino Preferences, not the permissive IDF shim.
        if (strcmp(key, "boot_report") == 0)
            report = false;
        else if (strcmp(key, "boot_message") == 0)
            message = false;
        else
            code = false;
        return true;
    }
};

void test_missing_boot_report_needs_no_erase()
{
    ReportStore store;
    TEST_ASSERT_TRUE(fng_clear_ota_boot_report(store));
    TEST_ASSERT_EQUAL_INT(0, store.erases);
}

void test_partial_boot_report_clears_and_can_be_cleared_again()
{
    ReportStore store;
    store.message = true;
    TEST_ASSERT_TRUE(fng_clear_ota_boot_report(store));
    TEST_ASSERT_FALSE(store.message);
    TEST_ASSERT_TRUE(fng_clear_ota_boot_report(store));
    TEST_ASSERT_EQUAL_INT(1, store.erases);
}

void test_boot_report_erase_errors_are_not_ignored()
{
    ReportStore store;
    store.report = store.message = true;
    store.failErase = true;
    TEST_ASSERT_FALSE(fng_clear_ota_boot_report(store));
    TEST_ASSERT_TRUE(store.report);
    TEST_ASSERT_TRUE(store.message);
    store.failErase = false;
    TEST_ASSERT_TRUE(fng_clear_ota_boot_report(store));
    TEST_ASSERT_FALSE(store.report);
    TEST_ASSERT_FALSE(store.message);
}

void test_boot_report_clears_failure_code()
{
    ReportStore store;
    store.report = store.message = store.code = true;
    TEST_ASSERT_TRUE(fng_clear_ota_boot_report(store));
    TEST_ASSERT_FALSE(store.report);
    TEST_ASSERT_FALSE(store.message);
    TEST_ASSERT_FALSE(store.code);
    TEST_ASSERT_EQUAL_INT(3, store.erases);
}

void test_stall_failure_allows_a_new_download_but_busy_states_do_not()
{
    OTAAsyncState state = OTA_ASYNC_DOWNLOADING;
    TEST_ASSERT_FALSE(fng_ota_can_start(state));
    TEST_ASSERT_TRUE(otaStallExceeded(16000UL, 0UL, 15000UL));
    state = OTA_ASYNC_FAILED; // _otaCleanup() releases the failed transfer.
    TEST_ASSERT_TRUE(fng_ota_can_start(state));
    state = OTA_ASYNC_DOWNLOADING; // The next request starts a new transfer.
    TEST_ASSERT_FALSE(fng_ota_can_start(state));
    TEST_ASSERT_FALSE(fng_ota_can_start(OTA_ASYNC_VERIFYING));
    TEST_ASSERT_FALSE(fng_ota_can_start(OTA_ASYNC_INSTALLING));
    TEST_ASSERT_TRUE(fng_ota_can_start(OTA_ASYNC_IDLE));
}

void test_signature_headers_match_any_http_case()
{
    TEST_ASSERT_TRUE(otaHeaderMatches("X-Firmware-Signature", "X-Firmware-Signature"));
    TEST_ASSERT_TRUE(otaHeaderMatches("x-firmware-signature", "X-Firmware-Signature"));
    TEST_ASSERT_TRUE(otaHeaderMatches("x-FIRMWARE-key-sha256", "X-Firmware-Key-Sha256"));
    TEST_ASSERT_FALSE(otaHeaderMatches("x-firmware-signature-extra", "X-Firmware-Signature"));
    TEST_ASSERT_FALSE(otaHeaderMatches(nullptr, "X-Firmware-Signature"));
}

void test_manifest_parser_clears_old_artifacts_on_invalid_or_no_update()
{
    FirmnginOtaManifest manifest;
    const FngText body = FngText("{\"firmware_id\":\"2f6a3c1e-8b4d-4e2a-9c10-7a55d1e0f2b3\",\"version\":\"1.4.0\",\"sha256\":\"") +
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}";
    TEST_ASSERT_TRUE(fng_parse_ota_manifest(body, manifest) == FirmnginOtaManifestResult::Available);
    TEST_ASSERT_EQUAL_STRING("1.4.0", manifest.version.c_str());
    TEST_ASSERT_TRUE(fng_parse_ota_manifest("{\"data\":null}", manifest) == FirmnginOtaManifestResult::UpToDate);
    TEST_ASSERT_EQUAL_UINT(0, manifest.id.length());
    manifest.id = "old artifact";
    TEST_ASSERT_TRUE(fng_parse_ota_manifest("{\"firmware_id\":\"invalid\"}", manifest) == FirmnginOtaManifestResult::Invalid);
    TEST_ASSERT_EQUAL_UINT(0, manifest.id.length());
}

void test_worker_manifest_query_is_encoded_and_bounded()
{
    FngText path;
    TEST_ASSERT_TRUE(fng_ota_manifest_path("ESP32", "a b", "1.4.0", 7, path));
    TEST_ASSERT_EQUAL_STRING(
        "/manifest?target_board=ESP32&target_model=a%20b&current_version=1.4.0&contract=2&security_version=7",
        path.c_str());
    TEST_ASSERT_FALSE(fng_ota_manifest_path("ESP32", FngText(std::string(600, 'x')), "1.4.0", 0, path));
}

// Golden contract=2 vector generated by the backend signer (tests/fixtures
// fng-v2-vec): canonical bytes, RSA-2048 PKCS#1 v1.5 SHA-256 Base64 signature
// and the matching public PEM. Embedded so the test has no /tmp dependency.
static const char OTA_V2_CANONICAL[] =
    "{\"board\":\"ESP32-DEVKIT-V1\",\"firmware_id\":\"3f2b1e0c-1111-4222-8333-444455556666\","
    "\"key_id\":\"ota-test1\",\"min_version\":\"1.3.0\",\"model\":\"FNG-01\",\"protocol\":1,"
    "\"security_version\":3,\"sha256\":\"9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08\","
    "\"size\":1048576,\"version\":\"1.4.2\"}\n";

static const char OTA_V2_SIGNATURE_B64[] =
    "XJX4sq8MshAsoRQx19S9SY4X41s3yv5fJyM69uN34w3v3YdbCeYuzvP+klMYTgLnJpWJkhOl2V1gKBaWNBA2y0UMhhs7IidtpgmDKWyZrGHlgRYjb6AhaiBocI8oCH8WmrPXKUK4GCIbb2KcZDfwaB+CAoI123snqj6Gw+3iCgGyLmrz/2sTaP51tepXcVCyQIUdNB2fpgSx9scLzcDHq9hTCpGZkkJyY7gV965w+5EWW29VF2SGhTRFJVKmKENwig9sYXpm4Gt15yQrxAmEFaWZO6nE64RJkbfAfzAkeON4vLNIJ8fMy/D8penDInFW+c3r3Aj+DYznhS+U7HIDfQ==";

static const char OTA_V2_PUBLIC_PEM[] =
    "-----BEGIN PUBLIC KEY-----\n"
    "MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEArwAXFzQ+38YeDZTJBdqf\n"
    "jcwg4owhOQeBHWWzvrYR1zKzTdVlKt0/aTfVXlJrdBQNl5X70oDDiqaWc1mGnDe4\n"
    "Qlfq7qCALxeoMNBkuJVzPiltzXiMxrLQkT3HlID5am4ZeVatQrVp+jeyiSEOWxHJ\n"
    "gx/b4+noym7UbBRej0qtQZjGODFowMVRpzFhbNUQRFJzkuHXssR5+bzC/wfiV0VZ\n"
    "E7IEcfPUjWaaAKZ6xntUYsNf7CwIQqt1NgvE2ZQqZq/mXWf8T288QilkWK5WouFp\n"
    "SYgNqvxPNuISu+pC5fftst4cKPcEFHwsineHTzY8Axqdux8+CFTqTEiwnbX+R8Oy\n"
    "LwIDAQAB\n"
    "-----END PUBLIC KEY-----\n";

static uint32_t testRoR32(uint32_t x, int n)
{
    return (x >> n) | (x << (32 - n));
}

static void testSha256Block(uint32_t state[8], const uint8_t block[64])
{
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t w[64];
    for (int i = 0; i < 16; ++i)
        w[i] = (static_cast<uint32_t>(block[4 * i]) << 24) |
               (static_cast<uint32_t>(block[4 * i + 1]) << 16) |
               (static_cast<uint32_t>(block[4 * i + 2]) << 8) |
               static_cast<uint32_t>(block[4 * i + 3]);
    for (int i = 16; i < 64; ++i)
    {
        const uint32_t s0 = testRoR32(w[i - 15], 7) ^ testRoR32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const uint32_t s1 = testRoR32(w[i - 2], 17) ^ testRoR32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
    for (int i = 0; i < 64; ++i)
    {
        const uint32_t s1 = testRoR32(e, 6) ^ testRoR32(e, 11) ^ testRoR32(e, 25);
        const uint32_t ch = (e & f) ^ ((~e) & g);
        const uint32_t temp1 = h + s1 + ch + k[i] + w[i];
        const uint32_t s0 = testRoR32(a, 2) ^ testRoR32(a, 13) ^ testRoR32(a, 22);
        const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const uint32_t temp2 = s0 + maj;
        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

static void testSha256(const char *data, size_t length, uint8_t out[32])
{
    uint32_t state[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                         0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint8_t block[64];
    size_t i = 0;
    while (i + 64 <= length)
    {
        memcpy(block, data + i, 64);
        testSha256Block(state, block);
        i += 64;
    }
    const size_t rest = length - i;
    memset(block, 0, sizeof(block));
    if (rest > 0)
        memcpy(block, data + i, rest);
    block[rest] = 0x80;
    if (rest >= 56)
    {
        testSha256Block(state, block);
        memset(block, 0, sizeof(block));
    }
    const uint64_t bits = static_cast<uint64_t>(length) * 8;
    for (int j = 0; j < 8; ++j)
        block[63 - j] = static_cast<uint8_t>(bits >> (8 * j));
    testSha256Block(state, block);
    for (int j = 0; j < 8; ++j)
    {
        out[4 * j] = static_cast<uint8_t>(state[j] >> 24);
        out[4 * j + 1] = static_cast<uint8_t>(state[j] >> 16);
        out[4 * j + 2] = static_cast<uint8_t>(state[j] >> 8);
        out[4 * j + 3] = static_cast<uint8_t>(state[j]);
    }
}

static int testBase64Value(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static size_t testBase64Decode(const char *in, uint8_t *out, size_t capacity)
{
    size_t length = 0;
    uint32_t acc = 0;
    int bits = 0;
    for (const char *p = in; p != nullptr && *p; ++p)
    {
        if (*p == '=')
            break;
        if (*p == '\n' || *p == '\r' || *p == ' ')
            continue;
        const int value = testBase64Value(*p);
        if (value < 0)
            return 0;
        acc = (acc << 6) | static_cast<uint32_t>(value);
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            if (length >= capacity)
                return 0;
            out[length++] = static_cast<uint8_t>((acc >> bits) & 0xFF);
            acc &= bits > 0 ? ((1U << bits) - 1U) : 0U;
        }
    }
    return length;
}

struct TestBig
{
    uint32_t w[64];
};

static void testBigMulMod(const TestBig &a, const TestBig &b, const TestBig &mod, TestBig &out)
{
    uint32_t product[128];
    memset(product, 0, sizeof(product));
    for (int i = 0; i < 64; ++i)
    {
        uint64_t carry = 0;
        for (int j = 0; j < 64; ++j)
        {
            const uint64_t cur = static_cast<uint64_t>(product[i + j]) +
                                 static_cast<uint64_t>(a.w[i]) * b.w[j] + carry;
            product[i + j] = static_cast<uint32_t>(cur);
            carry = cur >> 32;
        }
        product[i + 64] = static_cast<uint32_t>(carry);
    }
    uint32_t rem[65];
    memset(rem, 0, sizeof(rem));
    for (int limb = 127; limb >= 0; --limb)
    {
        for (int bit = 31; bit >= 0; --bit)
        {
            uint32_t carry = (product[limb] >> bit) & 1U;
            for (int i = 0; i < 65; ++i)
            {
                const uint32_t next = rem[i] >> 31;
                rem[i] = (rem[i] << 1) | carry;
                carry = next;
            }
            bool ge = rem[64] != 0;
            if (!ge)
            {
                ge = true;
                for (int i = 63; i >= 0; --i)
                {
                    if (rem[i] > mod.w[i])
                    {
                        ge = true;
                        break;
                    }
                    if (rem[i] < mod.w[i])
                    {
                        ge = false;
                        break;
                    }
                }
            }
            if (ge)
            {
                uint64_t borrow = 0;
                for (int i = 0; i < 65; ++i)
                {
                    const uint32_t m = i < 64 ? mod.w[i] : 0U;
                    const uint64_t sub = static_cast<uint64_t>(m) + borrow;
                    const uint64_t cur = static_cast<uint64_t>(rem[i]);
                    if (cur >= sub)
                    {
                        rem[i] = static_cast<uint32_t>(cur - sub);
                        borrow = 0;
                    }
                    else
                    {
                        rem[i] = static_cast<uint32_t>((1ULL << 32) + cur - sub);
                        borrow = 1;
                    }
                }
            }
        }
    }
    memcpy(out.w, rem, sizeof(out.w));
}

static bool testLoadRsaModulus(const char *pem, uint32_t modulusWords[64])
{
    const char *begin = strstr(pem, "-----BEGIN PUBLIC KEY-----");
    const char *end = strstr(pem, "-----END PUBLIC KEY-----");
    if (begin == nullptr || end == nullptr || end <= begin)
        return false;
    char b64[1024];
    size_t b64Length = 0;
    for (const char *p = begin + strlen("-----BEGIN PUBLIC KEY-----"); p < end; ++p)
    {
        if (*p == '\n' || *p == '\r' || *p == ' ')
            continue;
        if (b64Length + 1 >= sizeof(b64))
            return false;
        b64[b64Length++] = *p;
    }
    b64[b64Length] = '\0';
    uint8_t der[512];
    const size_t derLength = testBase64Decode(b64, der, sizeof(der));
    static const uint8_t marker[5] = {0x02, 0x82, 0x01, 0x01, 0x00};
    for (size_t i = 0; i + sizeof(marker) + 256 <= derLength; ++i)
    {
        if (memcmp(der + i, marker, sizeof(marker)) != 0)
            continue;
        const uint8_t *modulus = der + i + sizeof(marker);
        for (int limb = 0; limb < 64; ++limb)
        {
            const uint8_t *p = modulus + 252 - limb * 4;
            modulusWords[limb] = (static_cast<uint32_t>(p[0]) << 24) |
                                 (static_cast<uint32_t>(p[1]) << 16) |
                                 (static_cast<uint32_t>(p[2]) << 8) |
                                 static_cast<uint32_t>(p[3]);
        }
        return true;
    }
    return false;
}

static int testBigCmp(const TestBig &a, const TestBig &b)
{
    for (int i = 63; i >= 0; --i)
    {
        if (a.w[i] != b.w[i])
            return a.w[i] < b.w[i] ? -1 : 1;
    }
    return 0;
}

static bool testRsaVerifyPkcs1Sha256(const char *pem, const uint8_t digest[32],
                                     const uint8_t *signature, size_t signatureLength)
{
    uint32_t modulusWords[64];
    if (!testLoadRsaModulus(pem, modulusWords))
        return false;
    TestBig mod;
    memcpy(mod.w, modulusWords, sizeof(modulusWords));
    if (signatureLength != 256)
        return false;
    TestBig base;
    for (int limb = 0; limb < 64; ++limb)
    {
        const uint8_t *p = signature + 252 - limb * 4;
        base.w[limb] = (static_cast<uint32_t>(p[0]) << 24) |
                       (static_cast<uint32_t>(p[1]) << 16) |
                       (static_cast<uint32_t>(p[2]) << 8) |
                       static_cast<uint32_t>(p[3]);
    }
    if (testBigCmp(base, mod) >= 0)
        return false;
    TestBig result;
    memset(result.w, 0, sizeof(result.w));
    result.w[0] = 1;
    for (int bit = 16; bit >= 0; --bit)
    {
        TestBig squared;
        testBigMulMod(result, result, mod, squared);
        result = squared;
        if (bit == 16 || bit == 0)
        {
            TestBig multiplied;
            testBigMulMod(result, base, mod, multiplied);
            result = multiplied;
        }
    }
    static const uint8_t digestInfo[19] = {
        0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01,
        0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, 0x04, 0x20};
    uint8_t expected[256];
    memset(expected, 0, sizeof(expected));
    expected[1] = 0x01;
    const size_t psLength = 256 - 3 - sizeof(digestInfo) - 32;
    memset(expected + 2, 0xFF, psLength);
    expected[2 + psLength] = 0x00;
    memcpy(expected + 3 + psLength, digestInfo, sizeof(digestInfo));
    memcpy(expected + 3 + psLength + sizeof(digestInfo), digest, 32);
    uint8_t encoded[256];
    for (int limb = 0; limb < 64; ++limb)
    {
        const uint32_t v = result.w[limb];
        uint8_t *p = encoded + 252 - limb * 4;
        p[0] = static_cast<uint8_t>(v >> 24);
        p[1] = static_cast<uint8_t>(v >> 16);
        p[2] = static_cast<uint8_t>(v >> 8);
        p[3] = static_cast<uint8_t>(v);
    }
    return memcmp(encoded, expected, sizeof(expected)) == 0;
}

static bool testOtaSignatureVerifier(const char *publicKeyPem, const FngText &canonical,
                                     const FngText &signatureBase64)
{
    if (publicKeyPem == nullptr)
        return false;
    uint8_t digest[32];
    testSha256(canonical.c_str(), canonical.length(), digest);
    uint8_t signature[256];
    const size_t length = testBase64Decode(signatureBase64.c_str(), signature, sizeof(signature));
    return testRsaVerifyPkcs1Sha256(publicKeyPem, digest, signature, length);
}

static FngText testV2Body(const FngText &canonical, const char *signature)
{
    char inner[2048];
    fng_json::Builder builder(inner, sizeof(inner));
    builder.reset();
    if (!builder.add("manifest_canonical", canonical.c_str()) ||
        !builder.add("signature", signature))
        return FngText();
    return FngText("{\"data\":") + builder.build() + "}";
}

static OtaTrustedKey testFixtureKey()
{
    OtaTrustedKey key;
    key.keyId = "ota-test1";
    key.publicKeyPem = OTA_V2_PUBLIC_PEM;
    return key;
}

void test_manifest_v2_golden_vector_verifies()
{
    TEST_ASSERT_EQUAL_UINT32(284, static_cast<uint32_t>(strlen(OTA_V2_CANONICAL)));
    const FngText body = testV2Body(FngText(OTA_V2_CANONICAL), OTA_V2_SIGNATURE_B64);
    FirmnginOtaManifestV2 parsed;
    TEST_ASSERT_TRUE(fng_parse_ota_manifest_v2(body, parsed) == FirmnginOtaManifestV2Parse::Parsed);
    TEST_ASSERT_EQUAL_STRING("ESP32-DEVKIT-V1", parsed.manifest.board.c_str());
    TEST_ASSERT_EQUAL_STRING("FNG-01", parsed.manifest.model.c_str());
    TEST_ASSERT_EQUAL_STRING("ota-test1", parsed.manifest.keyId.c_str());
    TEST_ASSERT_EQUAL_STRING("3f2b1e0c-1111-4222-8333-444455556666", parsed.manifest.id.c_str());
    TEST_ASSERT_EQUAL_STRING("1.4.2", parsed.manifest.version.c_str());
    TEST_ASSERT_EQUAL_STRING("1.3.0", parsed.manifest.minVersion.c_str());
    TEST_ASSERT_TRUE(parsed.manifest.size == 1048576ULL);
    TEST_ASSERT_EQUAL_UINT32(3, parsed.manifest.securityVersion);
    TEST_ASSERT_EQUAL_UINT32(1, parsed.manifest.protocol);
    TEST_ASSERT_EQUAL_UINT32(284, static_cast<uint32_t>(parsed.canonical.length()));

    OtaTrustedKey key = testFixtureKey();
    FirmnginOtaManifest manifest;
    const char *error = fng_ota_verify_manifest_v2(parsed, &key, 1, "ESP32-DEVKIT-V1", "FNG-01",
                                                   0, testOtaSignatureVerifier, manifest);
    TEST_ASSERT_NULL(error);
    TEST_ASSERT_EQUAL_STRING("3f2b1e0c-1111-4222-8333-444455556666", manifest.id.c_str());
    TEST_ASSERT_EQUAL_STRING("1.4.2", manifest.version.c_str());
    TEST_ASSERT_TRUE(manifest.size == 1048576ULL);
    TEST_ASSERT_EQUAL_UINT32(3, manifest.securityVersion);
}

void test_manifest_v2_one_byte_tamper_fails()
{
    FngText tampered = fng_replace_all(FngText(OTA_V2_CANONICAL), "1.4.2", "1.4.3");
    TEST_ASSERT_EQUAL_UINT32(284, static_cast<uint32_t>(tampered.length()));
    FirmnginOtaManifestV2 parsed;
    TEST_ASSERT_TRUE(fng_parse_ota_manifest_v2(testV2Body(tampered, OTA_V2_SIGNATURE_B64), parsed) ==
                     FirmnginOtaManifestV2Parse::Parsed);
    OtaTrustedKey key = testFixtureKey();
    FirmnginOtaManifest manifest;
    const char *error = fng_ota_verify_manifest_v2(parsed, &key, 1, "ESP32-DEVKIT-V1", "FNG-01",
                                                   0, testOtaSignatureVerifier, manifest);
    TEST_ASSERT_NOT_NULL(error);
    TEST_ASSERT_EQUAL_STRING(FNG_OTA_ERR_MANIFEST_SIGNATURE_INVALID, error);
    TEST_ASSERT_EQUAL_UINT32(0, manifest.id.length());
}

void test_manifest_v2_unknown_key_id_fails()
{
    FirmnginOtaManifestV2 parsed;
    TEST_ASSERT_TRUE(fng_parse_ota_manifest_v2(testV2Body(FngText(OTA_V2_CANONICAL), OTA_V2_SIGNATURE_B64),
                                               parsed) == FirmnginOtaManifestV2Parse::Parsed);
    OtaTrustedKey wrongKey = testFixtureKey();
    wrongKey.keyId = "some-other-key";
    FirmnginOtaManifest manifest;
    const char *error = fng_ota_verify_manifest_v2(parsed, &wrongKey, 1, "ESP32-DEVKIT-V1", "FNG-01",
                                                   0, testOtaSignatureVerifier, manifest);
    TEST_ASSERT_NOT_NULL(error);
    TEST_ASSERT_EQUAL_STRING(FNG_OTA_ERR_MANIFEST_KEY_UNKNOWN, error);
}

void test_manifest_v2_lower_security_version_rejected()
{
    FirmnginOtaManifestV2 parsed;
    TEST_ASSERT_TRUE(fng_parse_ota_manifest_v2(testV2Body(FngText(OTA_V2_CANONICAL), OTA_V2_SIGNATURE_B64),
                                               parsed) == FirmnginOtaManifestV2Parse::Parsed);
    OtaTrustedKey key = testFixtureKey();
    FirmnginOtaManifest manifest;
    // Stored version 4 supersedes manifest security_version 3.
    const char *error = fng_ota_verify_manifest_v2(parsed, &key, 1, "ESP32-DEVKIT-V1", "FNG-01",
                                                   4, testOtaSignatureVerifier, manifest);
    TEST_ASSERT_NOT_NULL(error);
    TEST_ASSERT_EQUAL_STRING(FNG_OTA_ERR_SECURITY_VERSION_ROLLBACK, error);
}

void test_manifest_v2_target_mismatch_rejected()
{
    FirmnginOtaManifestV2 parsed;
    TEST_ASSERT_TRUE(fng_parse_ota_manifest_v2(testV2Body(FngText(OTA_V2_CANONICAL), OTA_V2_SIGNATURE_B64),
                                               parsed) == FirmnginOtaManifestV2Parse::Parsed);
    OtaTrustedKey key = testFixtureKey();
    FirmnginOtaManifest manifest;
    const char *error = fng_ota_verify_manifest_v2(parsed, &key, 1, "ESP32-DEVKIT-V1", "OTHER-MODEL",
                                                   0, testOtaSignatureVerifier, manifest);
    TEST_ASSERT_NOT_NULL(error);
    TEST_ASSERT_EQUAL_STRING(FNG_OTA_ERR_MANIFEST_TARGET_MISMATCH, error);
}

void test_manifest_v2_partial_shape_rejected_and_v1_still_parses()
{
    FirmnginOtaManifestV2 v2;
    TEST_ASSERT_TRUE(fng_parse_ota_manifest_v2("{\"data\":{\"manifest_canonical\":\"{}\"}}", v2) ==
                     FirmnginOtaManifestV2Parse::Invalid);
    TEST_ASSERT_TRUE(fng_parse_ota_manifest_v2("{\"data\":{\"signature\":\"abc\"}}", v2) ==
                     FirmnginOtaManifestV2Parse::Invalid);
    const FngText legacy = FngText("{\"firmware_id\":\"2f6a3c1e-8b4d-4e2a-9c10-7a55d1e0f2b3\",\"version\":\"1.4.0\",\"sha256\":\"") +
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}";
    TEST_ASSERT_TRUE(fng_parse_ota_manifest_v2(legacy, v2) == FirmnginOtaManifestV2Parse::NotV2);
    FirmnginOtaManifest manifest;
    TEST_ASSERT_TRUE(fng_parse_ota_manifest(legacy, manifest) == FirmnginOtaManifestResult::Available);
}

void test_trigger_manifest_query_includes_firmware_id()
{
    FngText path;
    const FngText firmwareId = "3f2b1e0c-1111-4222-8333-444455556666";
    TEST_ASSERT_TRUE(fng_ota_trigger_manifest_path("ESP32", "a b", "1.4.0", 7, firmwareId, path));
    TEST_ASSERT_EQUAL_STRING(
        "/manifest?target_board=ESP32&target_model=a%20b&current_version=1.4.0&contract=2&security_version=7&firmware_id=3f2b1e0c-1111-4222-8333-444455556666",
        path.c_str());
    TEST_ASSERT_FALSE(fng_ota_trigger_manifest_path("ESP32", "m", "1.4.0", 7, "", path));
}

void test_manifest_v2_required_id_mismatch_rejected()
{
    FirmnginOtaManifestV2 parsed;
    TEST_ASSERT_TRUE(fng_parse_ota_manifest_v2(testV2Body(FngText(OTA_V2_CANONICAL), OTA_V2_SIGNATURE_B64),
                                               parsed) == FirmnginOtaManifestV2Parse::Parsed);
    OtaTrustedKey key = testFixtureKey();
    FirmnginOtaManifest manifest;
    const char *error = fng_ota_verify_manifest_v2(
        parsed, &key, 1, "ESP32-DEVKIT-V1", "FNG-01", 0,
        testOtaSignatureVerifier, manifest,
        "2f6a3c1e-8b4d-4e2a-9c10-7a55d1e0f2b3", true, nullptr);
    TEST_ASSERT_NOT_NULL(error);
    TEST_ASSERT_EQUAL_STRING(FNG_OTA_ERR_MANIFEST_ID_MISMATCH, error);
    TEST_ASSERT_EQUAL_UINT32(0, manifest.id.length());
}

void test_manifest_v2_trigger_reinstall_equal_security_version()
{
    FirmnginOtaManifestV2 parsed;
    TEST_ASSERT_TRUE(fng_parse_ota_manifest_v2(testV2Body(FngText(OTA_V2_CANONICAL), OTA_V2_SIGNATURE_B64),
                                               parsed) == FirmnginOtaManifestV2Parse::Parsed);
    OtaTrustedKey key = testFixtureKey();
    FirmnginOtaManifest manifest;
    bool alias = false;
    // Explicit trigger may reinstall an older version with an equal security
    // version; nothing in the manifest check treats it as "up to date".
    const char *error = fng_ota_verify_manifest_v2(
        parsed, &key, 1, "ESP32", "FNG-01", 3,
        testOtaSignatureVerifier, manifest,
        "3f2b1e0c-1111-4222-8333-444455556666", true, &alias);
    TEST_ASSERT_NULL(error);
    TEST_ASSERT_EQUAL_STRING("1.4.2", manifest.version.c_str());
    TEST_ASSERT_TRUE(alias);
    TEST_ASSERT_EQUAL_UINT32(3, manifest.securityVersion);
}

void test_manifest_v2_trigger_board_alias_allowed_model_mismatch_refused()
{
    FirmnginOtaManifestV2 parsed;
    TEST_ASSERT_TRUE(fng_parse_ota_manifest_v2(testV2Body(FngText(OTA_V2_CANONICAL), OTA_V2_SIGNATURE_B64),
                                               parsed) == FirmnginOtaManifestV2Parse::Parsed);
    OtaTrustedKey key = testFixtureKey();
    FirmnginOtaManifest manifest;
    bool alias = false;
    // "arduino" vs manifest board "ESP32-DEVKIT-V1": alias logged, not refused.
    const char *error = fng_ota_verify_manifest_v2(
        parsed, &key, 1, "arduino", "FNG-01", 0,
        testOtaSignatureVerifier, manifest,
        "3f2b1e0c-1111-4222-8333-444455556666", true, &alias);
    TEST_ASSERT_NULL(error);
    TEST_ASSERT_TRUE(alias);
    // Non-empty device model differing from manifest model is refused.
    alias = false;
    error = fng_ota_verify_manifest_v2(
        parsed, &key, 1, "arduino", "OTHER-MODEL", 0,
        testOtaSignatureVerifier, manifest,
        "3f2b1e0c-1111-4222-8333-444455556666", true, &alias);
    TEST_ASSERT_NOT_NULL(error);
    TEST_ASSERT_EQUAL_STRING(FNG_OTA_ERR_MANIFEST_TARGET_MISMATCH, error);
    // Empty device model does not refuse the manifest model.
    error = fng_ota_verify_manifest_v2(
        parsed, &key, 1, "arduino", "", 0,
        testOtaSignatureVerifier, manifest,
        "3f2b1e0c-1111-4222-8333-444455556666", true, &alias);
    TEST_ASSERT_NULL(error);
    // Pull path (no trigger) still enforces exact board+model.
    error = fng_ota_verify_manifest_v2(parsed, &key, 1, "arduino", "FNG-01", 0,
                                       testOtaSignatureVerifier, manifest);
    TEST_ASSERT_NOT_NULL(error);
    TEST_ASSERT_EQUAL_STRING(FNG_OTA_ERR_MANIFEST_TARGET_MISMATCH, error);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_valid_sha256_accepted);
    RUN_TEST(test_short_sha256_rejected);
    RUN_TEST(test_long_sha256_rejected);
    RUN_TEST(test_uppercase_sha256_accepted);
    RUN_TEST(test_non_hex_sha256_rejected);
    RUN_TEST(test_valid_firmware_id_accepted);
    RUN_TEST(test_short_firmware_id_rejected);
    RUN_TEST(test_wrong_dash_positions_rejected);
    RUN_TEST(test_non_hex_firmware_id_rejected);
    RUN_TEST(test_null_firmware_id_rejected);
    RUN_TEST(test_query_params_encode_specials);
    RUN_TEST(test_query_params_first_needs_no_separator);
    RUN_TEST(test_query_params_chain_with_ampersand);
    RUN_TEST(test_query_params_overflow_rejected);
    RUN_TEST(test_empty_value_encodes_nothing);
    RUN_TEST(test_stall_not_exceeded_before_budget);
    RUN_TEST(test_stall_exceeded_after_budget);
    RUN_TEST(test_stall_check_is_wrap_safe);
    RUN_TEST(test_missing_boot_report_needs_no_erase);
    RUN_TEST(test_partial_boot_report_clears_and_can_be_cleared_again);
    RUN_TEST(test_boot_report_erase_errors_are_not_ignored);
    RUN_TEST(test_boot_report_clears_failure_code);
    RUN_TEST(test_stall_failure_allows_a_new_download_but_busy_states_do_not);
    RUN_TEST(test_signature_headers_match_any_http_case);
    RUN_TEST(test_manifest_parser_clears_old_artifacts_on_invalid_or_no_update);
    RUN_TEST(test_worker_manifest_query_is_encoded_and_bounded);
    RUN_TEST(test_manifest_v2_golden_vector_verifies);
    RUN_TEST(test_manifest_v2_one_byte_tamper_fails);
    RUN_TEST(test_manifest_v2_unknown_key_id_fails);
    RUN_TEST(test_manifest_v2_lower_security_version_rejected);
    RUN_TEST(test_manifest_v2_target_mismatch_rejected);
    RUN_TEST(test_manifest_v2_partial_shape_rejected_and_v1_still_parses);
    RUN_TEST(test_trigger_manifest_query_includes_firmware_id);
    RUN_TEST(test_manifest_v2_required_id_mismatch_rejected);
    RUN_TEST(test_manifest_v2_trigger_reinstall_equal_security_version);
    RUN_TEST(test_manifest_v2_trigger_board_alias_allowed_model_mismatch_refused);
    return UNITY_END();
}
