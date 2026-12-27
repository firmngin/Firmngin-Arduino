#ifndef FNG_CRYPTO_H
#define FNG_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

// Wire format: 12-byte IV, ciphertext, 16-byte GCM tag.
#define FNG_E2EE_IV_SIZE 12
#define FNG_E2EE_TAG_SIZE 16
#define FNG_E2EE_OVERHEAD (FNG_E2EE_IV_SIZE + FNG_E2EE_TAG_SIZE)

void fng_fill_e2ee_nonce(uint8_t *iv, size_t len);
bool fng_encrypt_e2ee(const uint8_t *plaintext, size_t plain_len, const uint8_t *key, size_t key_len,
                           uint8_t *packet, size_t *packet_len);
bool fng_decrypt_e2ee(const uint8_t *packet, size_t packet_len, const uint8_t *key, size_t key_len,
                           uint8_t *plaintext, size_t *plain_len);

#endif
