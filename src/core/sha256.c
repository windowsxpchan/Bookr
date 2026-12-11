/* Bookr - SHA-256, HMAC and PBKDF2; random bytes. */
#include "sha256.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#  include <bcrypt.h>
#endif

typedef struct {
    uint32_t h[8];
    uint64_t bits;
    uint8_t buf[64];
    size_t n;
} sha_ctx;

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void block(sha_ctx *c, const uint8_t *p)
{
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 |
               (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = c->h[0], b = c->h[1], cc = c->h[2], d = c->h[3], e = c->h[4], f = c->h[5],
             g = c->h[6], h = c->h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & cc) ^ (b & cc));
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = cc;
        cc = b;
        b = a;
        a = t1 + t2;
    }
    c->h[0] += a;
    c->h[1] += b;
    c->h[2] += cc;
    c->h[3] += d;
    c->h[4] += e;
    c->h[5] += f;
    c->h[6] += g;
    c->h[7] += h;
}

static void sha_init(sha_ctx *c)
{
    static const uint32_t iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                   0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(c->h, iv, sizeof iv);
    c->bits = 0;
    c->n = 0;
}

static void sha_update(sha_ctx *c, const void *data, size_t len)
{
    const uint8_t *p = data;
    c->bits += (uint64_t)len * 8;
    while (len) {
        size_t take = 64 - c->n < len ? 64 - c->n : len;
        memcpy(c->buf + c->n, p, take);
        c->n += take;
        p += take;
        len -= take;
        if (c->n == 64) {
            block(c, c->buf);
            c->n = 0;
        }
    }
}

static void sha_final(sha_ctx *c, uint8_t out[WT_SHA256_LEN])
{
    uint64_t bits = c->bits;
    uint8_t pad = 0x80;
    sha_update(c, &pad, 1);
    pad = 0;
    while (c->n != 56)
        sha_update(c, &pad, 1);
    uint8_t len[8];
    for (int i = 0; i < 8; i++)
        len[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha_update(c, len, 8);
    for (int i = 0; i < 8; i++) {
        out[4 * i] = (uint8_t)(c->h[i] >> 24);
        out[4 * i + 1] = (uint8_t)(c->h[i] >> 16);
        out[4 * i + 2] = (uint8_t)(c->h[i] >> 8);
        out[4 * i + 3] = (uint8_t)c->h[i];
    }
}

void wt_sha256(const void *data, size_t len, uint8_t out[WT_SHA256_LEN])
{
    sha_ctx c;
    sha_init(&c);
    sha_update(&c, data, len);
    sha_final(&c, out);
}

/* HMAC with the key already reduced to padded inner/outer states. */
typedef struct {
    sha_ctx inner, outer;
} hmac_key;

static void hmac_setup(hmac_key *k, const void *key, size_t keylen)
{
    uint8_t kb[64] = {0}, ipad[64], opad[64];
    if (keylen > 64)
        wt_sha256(key, keylen, kb);
    else if (keylen)
        memcpy(kb, key, keylen);
    for (int i = 0; i < 64; i++) {
        ipad[i] = kb[i] ^ 0x36;
        opad[i] = kb[i] ^ 0x5c;
    }
    sha_init(&k->inner);
    sha_update(&k->inner, ipad, 64);
    sha_init(&k->outer);
    sha_update(&k->outer, opad, 64);
}

static void hmac_run(const hmac_key *k, const void *a, size_t alen, const void *b, size_t blen,
                     uint8_t out[WT_SHA256_LEN])
{
    sha_ctx c = k->inner;
    uint8_t mid[WT_SHA256_LEN];
    sha_update(&c, a, alen);
    if (blen)
        sha_update(&c, b, blen);
    sha_final(&c, mid);
    c = k->outer;
    sha_update(&c, mid, sizeof mid);
    sha_final(&c, out);
}

void wt_hmac_sha256(const void *key, size_t keylen, const void *msg, size_t msglen,
                    uint8_t out[WT_SHA256_LEN])
{
    hmac_key k;
    hmac_setup(&k, key, keylen);
    hmac_run(&k, msg, msglen, NULL, 0, out);
}

void wt_pbkdf2_sha256(const void *pw, size_t pwlen, const void *salt, size_t saltlen,
                      uint32_t iterations, uint8_t *out, size_t outlen)
{
    hmac_key k;
    hmac_setup(&k, pw, pwlen);
    for (uint32_t blk = 1; outlen; blk++) {
        uint8_t ctr[4] = {(uint8_t)(blk >> 24), (uint8_t)(blk >> 16), (uint8_t)(blk >> 8),
                          (uint8_t)blk};
        uint8_t u[WT_SHA256_LEN], t[WT_SHA256_LEN];
        hmac_run(&k, salt, saltlen, ctr, 4, u);
        memcpy(t, u, sizeof t);
        for (uint32_t i = 1; i < iterations; i++) {
            hmac_run(&k, u, sizeof u, NULL, 0, u);
            for (int j = 0; j < WT_SHA256_LEN; j++)
                t[j] ^= u[j];
        }
        size_t take = outlen < sizeof t ? outlen : sizeof t;
        memcpy(out, t, take);
        out += take;
        outlen -= take;
    }
}

wt_status wt_random_bytes(void *out, size_t len)
{
#ifdef _WIN32
    return BCryptGenRandom(NULL, out, (ULONG)len, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0
               ? WT_OK
               : WT_ERR_IO;
#else
    FILE *fp = fopen("/dev/urandom", "rb");
    if (!fp)
        return WT_ERR_IO;
    size_t got = fread(out, 1, len, fp);
    fclose(fp);
    return got == len ? WT_OK : WT_ERR_IO;
#endif
}
