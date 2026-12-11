/* Bookr - password hashing and protected areas. */
#include "security.h"

#include "sha256.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct {
    const char *key, *label;
} k_areas[WT_AREA_COUNT] = {
    {"setup", "Setup menu"},
    {"reports", "Reports"},
    {"accounts", "Accounts: payments, invoices, statements, account holders"},
    {"stock", "Stock: adding, changing and receiving stock"},
    {"orders", "Stock orders and suppliers"},
    {"contracts", "Service contracts"},
    {"staff", "Employees, holidays and breaks"},
    {"timeclock", "Changing or removing time clock entries"},
    {"remove", "Removing customers and deleting tickets"},
};

const char *wt_area_key(wt_area a)
{
    return a < WT_AREA_COUNT ? k_areas[a].key : "";
}

const char *wt_area_label(wt_area a)
{
    return a < WT_AREA_COUNT ? k_areas[a].label : "";
}

wt_status wt_areas_parse(const char *s, unsigned *out)
{
    unsigned bits = 0;
    char word[32];
    while (*s) {
        size_t n = 0;
        while (*s == ',' || *s == ' ')
            s++;
        while (*s && *s != ',' && *s != ' ' && n < sizeof word - 1)
            word[n++] = *s++;
        word[n] = '\0';
        if (!n)
            continue;
        int found = -1;
        for (int a = 1; a < WT_AREA_COUNT; a++)
            if (wt_strcasecmp(word, k_areas[a].key) == 0)
                found = a;
        if (found < 0)
            return WT_ERR_INVALID;
        bits |= 1u << found;
    }
    *out = bits;
    return WT_OK;
}

void wt_areas_format(unsigned bits, char *out, size_t size)
{
    out[0] = '\0';
    size_t len = 0;
    for (int a = 1; a < WT_AREA_COUNT; a++)
        if (bits & (1u << a))
            len += (size_t)snprintf(out + len, len < size ? size - len : 0, "%s%s",
                                    len ? "," : "", k_areas[a].key);
}

wt_status wt_password_validate(const char *pw)
{
    size_t n = strlen(pw);
    if (n < WT_PASSWORD_MIN || n > WT_PASSWORD_MAX)
        return WT_ERR_INVALID;
    for (const unsigned char *p = (const unsigned char *)pw; *p; p++)
        if (*p < 0x20 || *p == 0x7f)
            return WT_ERR_INVALID;
    return WT_OK;
}

static void hex(const uint8_t *b, size_t n, char *out)
{
    static const char d[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[2 * i] = d[b[i] >> 4];
        out[2 * i + 1] = d[b[i] & 15];
    }
    out[2 * n] = '\0';
}

static bool unhex(const char *s, size_t len, uint8_t *out, size_t cap, size_t *n)
{
    if (len % 2 || len / 2 > cap)
        return false;
    for (size_t i = 0; i < len / 2; i++) {
        int v = 0;
        for (int k = 0; k < 2; k++) {
            char c = s[2 * i + k];
            int x = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (x < 0)
                return false;
            v = v * 16 + x;
        }
        out[i] = (uint8_t)v;
    }
    *n = len / 2;
    return true;
}

wt_status wt_password_hash_with(const char *pw, const uint8_t *salt, size_t saltlen,
                                uint32_t iterations, char out[WT_HASH_TEXT_MAX])
{
    if (saltlen == 0 || saltlen > 32 || iterations == 0)
        return WT_ERR_INVALID;
    uint8_t dk[WT_SHA256_LEN];
    wt_pbkdf2_sha256(pw, strlen(pw), salt, saltlen, iterations, dk, sizeof dk);
    char sh[65], dh[65];
    hex(salt, saltlen, sh);
    hex(dk, sizeof dk, dh);
    snprintf(out, WT_HASH_TEXT_MAX, "pbkdf2-sha256$%lu$%s$%s", (unsigned long)iterations, sh, dh);
    return WT_OK;
}

wt_status wt_password_hash(const char *pw, char out[WT_HASH_TEXT_MAX])
{
    uint8_t salt[16];
    wt_status st = wt_random_bytes(salt, sizeof salt);
    if (st != WT_OK)
        return st;
    return wt_password_hash_with(pw, salt, sizeof salt, WT_PBKDF2_ITERATIONS, out);
}

/* Split "pbkdf2-sha256$N$SALT$HASH". */
static bool parse_hash(const char *s, unsigned long *iter, uint8_t salt[32], size_t *saltlen,
                       uint8_t dk[WT_SHA256_LEN])
{
    static const char tag[] = "pbkdf2-sha256$";
    if (strncmp(s, tag, sizeof tag - 1) != 0)
        return false;
    s += sizeof tag - 1;
    char *end;
    *iter = strtoul(s, &end, 10);
    if (end == s || *end != '$' || *iter == 0 || *iter > 10000000UL)
        return false;
    const char *salt_s = end + 1, *d = strchr(salt_s, '$');
    size_t n;
    if (!d || !unhex(salt_s, (size_t)(d - salt_s), salt, 32, saltlen) || *saltlen == 0)
        return false;
    return strlen(d + 1) == 2 * WT_SHA256_LEN &&
           unhex(d + 1, 2 * WT_SHA256_LEN, dk, WT_SHA256_LEN, &n);
}

bool wt_hash_text_valid(const char *stored)
{
    unsigned long it;
    uint8_t salt[32], dk[WT_SHA256_LEN];
    size_t sl;
    return parse_hash(stored, &it, salt, &sl, dk);
}

bool wt_password_check(const char *pw, const char *stored)
{
    unsigned long it;
    uint8_t salt[32], want[WT_SHA256_LEN], got[WT_SHA256_LEN];
    size_t sl;
    if (!parse_hash(stored, &it, salt, &sl, want))
        return false;
    wt_pbkdf2_sha256(pw, strlen(pw), salt, sl, (uint32_t)it, got, sizeof got);
    unsigned diff = 0; /* the same time whatever matches */
    for (int i = 0; i < WT_SHA256_LEN; i++)
        diff |= (unsigned)(got[i] ^ want[i]);
    return diff == 0;
}
