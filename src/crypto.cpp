#include "crypto.h"

#if defined(ESP_PLATFORM)
#include <esp_system.h>
#include <esp_random.h> // IDF 5.x home of esp_fill_random; present in 4.4 too
#include <mbedtls/gcm.h>
#endif

void fng_fill_e2ee_nonce(uint8_t *iv, size_t len)
{
#if defined(ESP_PLATFORM)
    esp_fill_random(iv, len);
#else
    for (size_t i = 0; i < len; i++)
        iv[i] = (uint8_t)random(0, 256);
#endif
}

#if defined(ESP_PLATFORM)
// AES-GCM with a 128- or 256-bit key; every other key length is rejected.
static bool gcmKeyBits(size_t key_len, int *bits)
{
    if (key_len == 16)
        *bits = 128;
    else if (key_len == 32)
        *bits = 256;
    else
        return false;
    return true;
}
#endif

bool fng_encrypt_e2ee(const uint8_t *plaintext, size_t plain_len, const uint8_t *key, size_t key_len,
                           uint8_t *packet, size_t *packet_len)
{
    *packet_len = 0;

    uint8_t *iv = packet;
    uint8_t *ciphertext = packet + FNG_E2EE_IV_SIZE;
    uint8_t *tag = ciphertext + plain_len;
    fng_fill_e2ee_nonce(iv, FNG_E2EE_IV_SIZE);

#if defined(ESP_PLATFORM)
    int bits = 0;
    if (!gcmKeyBits(key_len, &bits))
        return false;

    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);

    int ret = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, bits);
    if (ret == 0)
        ret = mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, plain_len, iv, FNG_E2EE_IV_SIZE,
                                        NULL, 0, plaintext, ciphertext, FNG_E2EE_TAG_SIZE, tag);
    mbedtls_gcm_free(&gcm);

    if (ret != 0)
        return false;

    *packet_len = FNG_E2EE_IV_SIZE + plain_len + FNG_E2EE_TAG_SIZE;
    return true;

#else
    (void)plaintext;
    (void)plain_len;
    (void)key;
    (void)key_len;
    (void)packet;
    return false;
#endif
}

bool fng_decrypt_e2ee(const uint8_t *packet, size_t packet_len, const uint8_t *key, size_t key_len,
                           uint8_t *plaintext, size_t *plain_len)
{
    *plain_len = 0;

    if (packet_len < FNG_E2EE_OVERHEAD)
        return false;

    const uint8_t *iv = packet;
    const size_t cipher_len = packet_len - FNG_E2EE_OVERHEAD;
    const uint8_t *ciphertext = packet + FNG_E2EE_IV_SIZE;
    const uint8_t *tag = ciphertext + cipher_len;

#if defined(ESP_PLATFORM)
    int bits = 0;
    if (!gcmKeyBits(key_len, &bits))
        return false;

    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);

    int ret = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, bits);
    if (ret == 0)
        ret = mbedtls_gcm_auth_decrypt(&gcm, cipher_len, iv, FNG_E2EE_IV_SIZE, NULL, 0,
                                       tag, FNG_E2EE_TAG_SIZE, ciphertext, plaintext);
    mbedtls_gcm_free(&gcm);

    if (ret != 0)
        return false;

    *plain_len = cipher_len;
    return true;

#else
    (void)iv;
    (void)ciphertext;
    (void)tag;
    (void)key;
    (void)key_len;
    (void)plaintext;
    return false;
#endif
}
