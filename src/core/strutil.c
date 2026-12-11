#include "strutil.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

const char *wt_status_str(wt_status s)
{
    switch (s) {
    case WT_OK: return "ok";
    case WT_ERR_IO: return "file input/output error";
    case WT_ERR_NOMEM: return "out of memory";
    case WT_ERR_PARSE: return "malformed data";
    case WT_ERR_NOT_FOUND: return "not found";
    case WT_ERR_DUPLICATE: return "already exists";
    case WT_ERR_INVALID: return "invalid value";
    case WT_ERR_CONFLICT: return "not allowed in the current state";
    case WT_ERR_BUSY: return "locked by another user";
    }
    return "unknown error";
}

bool wt_strcpy(char *dst, size_t dstsz, const char *src)
{
    if (dstsz == 0)
        return false;
    if (!src)
        src = "";
    size_t n = strlen(src);
    bool fits = n < dstsz;
    if (!fits) {
        n = dstsz - 1;
        /* back off over UTF-8 continuation bytes so we never cut a character */
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80)
            n--;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
    return fits;
}

char *wt_trim(char *s)
{
    char *start = s;
    while (*start && isspace((unsigned char)*start))
        start++;
    size_t n = strlen(start);
    while (n > 0 && isspace((unsigned char)start[n - 1]))
        n--;
    memmove(s, start, n);
    s[n] = '\0';
    return s;
}

bool wt_istarts_with(const char *s, const char *prefix)
{
    for (; *prefix; s++, prefix++) {
        if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix))
            return false;
    }
    return true;
}

int wt_strcasecmp(const char *a, const char *b)
{
    for (;; a++, b++) {
        int x = tolower((unsigned char)*a), y = tolower((unsigned char)*b);
        if (x != y || !x)
            return x - y;
    }
}

bool wt_icontains(const char *haystack, const char *needle)
{
    if (!*needle)
        return true;
    for (; *haystack; haystack++) {
        if (wt_istarts_with(haystack, needle))
            return true;
    }
    return false;
}

bool wt_is_blank(const char *s)
{
    for (; *s; s++) {
        if (!isspace((unsigned char)*s))
            return false;
    }
    return true;
}

bool wt_all_digits(const char *s)
{
    if (!*s)
        return false;
    for (; *s; s++) {
        if (!isdigit((unsigned char)*s))
            return false;
    }
    return true;
}

bool wt_last_digits(const char *s, size_t n, char *out)
{
    size_t found = 0;
    for (size_t i = strlen(s); i > 0 && found < n; i--) {
        if (isdigit((unsigned char)s[i - 1]))
            out[n - 1 - found++] = s[i - 1];
    }
    out[n] = '\0';
    return found == n;
}

void wt_buf_free(wt_buf *b)
{
    free(b->data);
    b->data = NULL;
    b->len = b->cap = 0;
}

wt_status wt_buf_append(wt_buf *b, const char *s, size_t n)
{
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 64;
        while (cap < b->len + n + 1)
            cap *= 2;
        char *p = realloc(b->data, cap);
        if (!p)
            return WT_ERR_NOMEM;
        b->data = p;
        b->cap = cap;
    }
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
    return WT_OK;
}

wt_status wt_buf_puts(wt_buf *b, const char *s)
{
    return wt_buf_append(b, s, strlen(s));
}

wt_status wt_buf_putc(wt_buf *b, char c)
{
    return wt_buf_append(b, &c, 1);
}
