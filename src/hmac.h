#ifndef FNG_HMAC_H
#define FNG_HMAC_H

#include "fng_compat.h"

FngText fng_hmac_sha256_hex(const char *key, const char *message);

#endif
