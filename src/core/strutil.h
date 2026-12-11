/* Bookr - bounded string helpers and a growable buffer. */
#ifndef WT_STRUTIL_H
#define WT_STRUTIL_H

#include "wt_common.h"

/* Copy src into dst (size dstsz, always NUL-terminated). Truncation never
 * splits a UTF-8 sequence. Returns false if src had to be truncated. */
bool wt_strcpy(char *dst, size_t dstsz, const char *src);

/* Fixed-size char array convenience wrapper. */
#define WT_SET(field, src) wt_strcpy((field), sizeof(field), (src))

/* Strip leading and trailing ASCII whitespace in place; returns s. */
char *wt_trim(char *s);

/* ASCII case-insensitive comparisons. */
bool wt_icontains(const char *haystack, const char *needle);
bool wt_istarts_with(const char *s, const char *prefix);
/* <0, 0 or >0, like strcmp. */
int wt_strcasecmp(const char *a, const char *b);

bool wt_is_blank(const char *s);
bool wt_all_digits(const char *s);

/* Writes the last n digits found in s (ignoring non-digits) to out (n+1
 * bytes). Returns false when s has fewer than n digits. */
bool wt_last_digits(const char *s, size_t n, char *out);

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} wt_buf;

void wt_buf_free(wt_buf *b);
wt_status wt_buf_append(wt_buf *b, const char *s, size_t n);
wt_status wt_buf_puts(wt_buf *b, const char *s);
wt_status wt_buf_putc(wt_buf *b, char c);

#endif
