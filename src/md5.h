#ifndef FNG_MD5_H
#define FNG_MD5_H

#include <stddef.h>
#include <stdint.h>

void fng_md5_hex(const uint8_t *data, size_t len, char *out, size_t out_len);

#endif // FNG_MD5_H
