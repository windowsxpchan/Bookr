#include "tsv.h"

#include "strutil.h"

#include <stdlib.h>
#include <string.h>

/* Read one line (without the trailing CR/LF) into b. Returns false at EOF. */
static bool read_line(FILE *fp, wt_buf *b, wt_status *err)
{
    b->len = 0;
    if (b->data)
        b->data[0] = '\0';
    int c;
    bool any = false;
    while ((c = fgetc(fp)) != EOF) {
        any = true;
        if (c == '\n')
            break;
        if ((*err = wt_buf_putc(b, (char)c)) != WT_OK)
            return false;
    }
    if (b->len > 0 && b->data[b->len - 1] == '\r')
        b->data[--b->len] = '\0';
    return any;
}

/* True when s[0..n) is well-formed UTF-8 (no overlongs or surrogates). */
static bool utf8_valid(const unsigned char *s, size_t n)
{
    for (size_t i = 0; i < n;) {
        unsigned char c = s[i];
        size_t len;
        unsigned min;
        if (c < 0x80) {
            i++;
            continue;
        } else if ((c & 0xE0) == 0xC0) {
            len = 2, min = 0x80;
        } else if ((c & 0xF0) == 0xE0) {
            len = 3, min = 0x800;
        } else if ((c & 0xF8) == 0xF0) {
            len = 4, min = 0x10000;
        } else {
            return false;
        }
        if (n - i < len)
            return false;
        unsigned cp = c & (0x7F >> len);
        for (size_t k = 1; k < len; k++) {
            if ((s[i + k] & 0xC0) != 0x80)
                return false;
            cp = (cp << 6) | (s[i + k] & 0x3F);
        }
        if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        i += len;
    }
    return true;
}

/* Early builds on Windows saved non-ASCII text from the command line in the
 * ANSI code page. A line that is not UTF-8 is taken to be Latin-1 (which
 * covers the pound sign and Western European letters) and converted. */
static wt_status repair_encoding(wt_buf *line)
{
    if (utf8_valid((const unsigned char *)line->data, line->len))
        return WT_OK;
    wt_buf out = {0};
    wt_status st = WT_OK;
    for (size_t i = 0; i < line->len && st == WT_OK; i++) {
        unsigned char c = (unsigned char)line->data[i];
        if (c < 0x80) {
            st = wt_buf_putc(&out, (char)c);
        } else {
            char two[2] = {(char)(0xC0 | (c >> 6)), (char)(0x80 | (c & 0x3F))};
            st = wt_buf_append(&out, two, 2);
        }
    }
    if (st != WT_OK) {
        wt_buf_free(&out);
        return st;
    }
    wt_buf_free(line);
    *line = out;
    return WT_OK;
}

/* Split the line in place on tabs and unescape each field in place. */
static wt_status split_fields(char *line, char **fields, size_t *nfields)
{
    size_t n = 0;
    char *field = line;
    for (char *src = line, *dst = line;; src++) {
        char c = *src;
        if (c == '\t' || c == '\0') {
            *dst = '\0';
            if (n == WT_TSV_MAX_FIELDS)
                return WT_ERR_PARSE;
            fields[n++] = field;
            if (c == '\0')
                break;
            field = dst = src + 1;
            continue;
        }
        if (c == '\\') {
            switch (*++src) {
            case '\\': c = '\\'; break;
            case 't': c = '\t'; break;
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            default: return WT_ERR_PARSE;
            }
        }
        *dst++ = c;
    }
    *nfields = n;
    return WT_OK;
}

wt_status wt_tsv_read(const char *path, wt_tsv_row_fn fn, void *ctx)
{
    FILE *fp = wt_fopen(path, "rb");
    if (!fp)
        return wt_file_exists(path) ? WT_ERR_IO : WT_OK;

    wt_buf line = {0};
    wt_status st = WT_OK;
    size_t line_no = 0;
    char *fields[WT_TSV_MAX_FIELDS];

    while (read_line(fp, &line, &st)) {
        line_no++;
        if (line.len == 0 || line.data[0] == '#')
            continue;
        if ((st = repair_encoding(&line)) != WT_OK)
            break;
        size_t n;
        if ((st = split_fields(line.data, fields, &n)) != WT_OK)
            break;
        if ((st = fn((const char *const *)fields, n, line_no, ctx)) != WT_OK)
            break;
    }
    if (st == WT_OK && ferror(fp))
        st = WT_ERR_IO;
    wt_buf_free(&line);
    fclose(fp);
    return st;
}

wt_status wt_tsv_write_header(FILE *fp, const char *name, int version)
{
    return fprintf(fp, "# %s v%d\n", name, version) < 0 ? WT_ERR_IO : WT_OK;
}

static int write_escaped(FILE *fp, const char *s)
{
    for (; *s; s++) {
        const char *esc = NULL;
        switch (*s) {
        case '\\': esc = "\\\\"; break;
        case '\t': esc = "\\t"; break;
        case '\n': esc = "\\n"; break;
        case '\r': esc = "\\r"; break;
        default: break;
        }
        if (esc ? fputs(esc, fp) < 0 : fputc(*s, fp) == EOF)
            return -1;
    }
    return 0;
}

wt_status wt_tsv_write_row(FILE *fp, const char *const *fields, size_t nfields)
{
    for (size_t i = 0; i < nfields; i++) {
        if (i > 0 && fputc('\t', fp) == EOF)
            return WT_ERR_IO;
        if (write_escaped(fp, fields[i] ? fields[i] : "") < 0)
            return WT_ERR_IO;
    }
    return fputc('\n', fp) == EOF ? WT_ERR_IO : WT_OK;
}
