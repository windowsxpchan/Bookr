#include "money.h"

#include <ctype.h>
#include <stdio.h>

#define WT_FIXED2_MAX (INT64_MAX / 100 - 1)

wt_status wt_parse_fixed2(const char *s, int64_t *out)
{
    while (isspace((unsigned char)*s))
        s++;
    bool neg = false;
    if (*s == '-' || *s == '+')
        neg = (*s++ == '-');

    int64_t whole = 0;
    int digits = 0;
    while (isdigit((unsigned char)*s)) {
        if (whole > WT_FIXED2_MAX / 10)
            return WT_ERR_INVALID;
        whole = whole * 10 + (*s++ - '0');
        digits++;
    }
    int64_t frac = 0;
    if (*s == '.') {
        s++;
        int fd = 0;
        while (isdigit((unsigned char)*s)) {
            if (fd == 2)
                return WT_ERR_INVALID; /* more precision than a cent */
            frac = frac * 10 + (*s++ - '0');
            fd++;
            digits++;
        }
        if (fd == 1)
            frac *= 10;
    }
    while (isspace((unsigned char)*s))
        s++;
    if (*s || digits == 0)
        return WT_ERR_INVALID;

    int64_t v = whole * 100 + frac;
    *out = neg ? -v : v;
    return WT_OK;
}

void wt_format_fixed2(int64_t v, char out[24])
{
    /* avoid negating INT64_MIN: work with the unsigned magnitude */
    uint64_t mag = v < 0 ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
    snprintf(out, 24, "%s%llu.%02llu", v < 0 ? "-" : "",
             (unsigned long long)(mag / 100), (unsigned long long)(mag % 100));
}

int64_t wt_mul_div_round(int64_t a, int64_t b, int64_t c)
{
    int64_t p = a * b;
    int64_t half = c / 2;
    return p >= 0 ? (p + half) / c : (p - half) / c;
}

wt_cents wt_apply_bp(wt_cents amount, int64_t bp)
{
    return wt_mul_div_round(amount, bp, 10000);
}
