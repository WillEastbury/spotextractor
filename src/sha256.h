#ifndef SPOTEXTRACTOR_SHA256_H
#define SPOTEXTRACTOR_SHA256_H

#include <stddef.h>
#include <stdint.h>

#define SHA256_DIGEST_LEN 32

/* One-shot SHA-256. Writes 32 bytes to `out`. */
void sha256(const void *data, size_t len, uint8_t out[SHA256_DIGEST_LEN]);

#endif
