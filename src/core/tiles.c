/* Bookr - the home screen's buttons (see tiles.h). */
#include "tiles.h"

#include <stdio.h>
#include <string.h>

static int hex(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10
           : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static uint32_t read_colour(const char *s, size_t len)
{
    uint32_t v = 0;
    if (len != 6)
        return WT_TILE_USUAL;
    for (size_t i = 0; i < 6; i++) {
        int d = hex(s[i]);
        if (d < 0)
            return WT_TILE_USUAL;
        v = v * 16 + (uint32_t)d;
    }
    return v;
}

size_t wt_tiles_parse(const char *text, const char *const *names, size_t nnames, wt_tile *out)
{
    size_t n = 0;
    while (*text) {
        size_t len = strcspn(text, ","), name = strcspn(text, ",:");
        for (size_t k = 0; k < nnames; k++) {
            if (strlen(names[k]) != name || memcmp(names[k], text, name) != 0)
                continue;
            if (wt_tiles_find(out, n, (int)k) < 0) {
                out[n].kind = (int)k;
                out[n].colour = name < len ? read_colour(text + name + 1, len - name - 1) : WT_TILE_USUAL;
                n++;
            }
            break;
        }
        text += len;
        if (*text)
            text++;
    }
    return n;
}

bool wt_tiles_format(const wt_tile *t, size_t n, const char *const *names, char *out, size_t size)
{
    size_t at = 0;
    if (size == 0)
        return false;
    out[0] = 0;
    for (size_t i = 0; i < n; i++) {
        char colour[16] = "";
        if (t[i].colour != WT_TILE_USUAL)
            snprintf(colour, sizeof colour, ":%06X", (unsigned)(t[i].colour & 0xFFFFFFu));
        int len = snprintf(out + at, size - at, "%s%s%s", i ? "," : "", names[t[i].kind], colour);
        if (len < 0 || (size_t)len >= size - at)
            return false;
        at += (size_t)len;
    }
    return true;
}

int wt_tiles_find(const wt_tile *t, size_t n, int kind)
{
    for (size_t i = 0; i < n; i++)
        if (t[i].kind == kind)
            return (int)i;
    return -1;
}

void wt_tiles_move(wt_tile *t, size_t n, size_t from, size_t to)
{
    if (from >= n || to >= n)
        return;
    wt_tile held = t[from];
    for (; from < to; from++)
        t[from] = t[from + 1];
    for (; from > to; from--)
        t[from] = t[from - 1];
    t[to] = held;
}

void wt_tiles_remove(wt_tile *t, size_t *n, size_t at)
{
    if (at >= *n)
        return;
    for (size_t i = at; i + 1 < *n; i++)
        t[i] = t[i + 1];
    --*n;
}

static int rows_for(int n, int cols)
{
    return (n + cols - 1) / cols;
}

/* the height each of some rows gets */
static int row_height(const wt_tile_space *s, int height, int rows)
{
    return rows ? (height - (rows - 1) * s->gap) / rows : s->h;
}

wt_tile_grid wt_tiles_grid(size_t count, const wt_tile_space *s)
{
    int n = (int)count;
    int most = (s->width + s->gap) / (s->w + s->gap);
    most = most < s->min_cols ? s->min_cols : most;
    /* at the usual size, leaving the spare height; then using it; then a
     * little lower: always with as few columns as will do */
    for (int pass = 0; pass < 3; pass++) {
        int need = pass < 2 ? s->h : s->h - (s->h - s->min_h) / 2;
        int room = pass == 0 ? s->height - s->spare : s->height;
        for (int c = s->min_cols; c <= most; c++) {
            int rows = rows_for(n, c), h = row_height(s, room, rows);
            if (h >= need)
                return (wt_tile_grid){c, rows, s->w, h < s->h ? h : s->h};
        }
    }
    /* narrower buttons, in more columns */
    int narrow = (s->width + s->gap) / (s->min_w + s->gap);
    narrow = narrow < most ? most : narrow;
    for (int c = most;; c++) {
        int rows = rows_for(n, c), h = row_height(s, s->height, rows);
        if (h < s->min_h && c < narrow)
            continue;
        int w = (s->width - (c - 1) * s->gap) / c;
        w = w > s->w ? s->w : w < s->min_w ? s->min_w : w;
        return (wt_tile_grid){c, rows, w, h > s->h ? s->h : h < s->min_h ? s->min_h : h};
    }
}
