/* Bookr - SHA-256, HMAC-SHA-256 and PBKDF2-HMAC-SHA-256 (RFC 6234,
 * RFC 2104, RFC 8018), for storing passwords; and random bytes from the
 * operating system. */
#ifndef WT_SHA256_H
#define WT_SHA256_H

#include "wt_common.h"

#include <stddef.h>
#include <stdint.h>

#define WT_SHA256_LEN 32

void wt_sha256(const void *data, size_t len, uint8_t out[WT_SHA256_LEN]);
void wt_hmac_sha256(const void *key, size_t keylen, const void *msg, size_t msglen,
                    uint8_t out[WT_SHA256_LEN]);
void wt_pbkdf2_sha256(const void *pw, size_t pwlen, const void *salt, size_t saltlen,
                      uint32_t iterations, uint8_t *out, size_t outlen);

/* Cryptographically random bytes from the operating system. */
wt_status wt_random_bytes(void *out, size_t len);

#endif
