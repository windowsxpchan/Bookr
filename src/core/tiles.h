/* Bookr - the home screen's buttons: which are shown, in what order and in
 * what colours. Saved as one line of text, such as
 *     new_ticket,sell:E55353,stock
 * where a button with no colour after it has its usual one. The names and the
 * usual colours are the caller's (src/gui/home.c). */
#ifndef WT_TILES_H
#define WT_TILES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WT_TILE_USUAL 0xFFFFFFFFu /* its usual colour */

typedef struct {
    int kind;        /* index into the caller's names */
    uint32_t colour; /* 0xRRGGBB or WT_TILE_USUAL */
} wt_tile;

/* Read saved text into out, which has room for nnames. Names not known (from
 * a newer version) and repeats are left out; a colour that can't be read is
 * the usual one. Returns how many there are. */
size_t wt_tiles_parse(const char *text, const char *const *names, size_t nnames, wt_tile *out);
/* The text to save; false when it doesn't fit. */
bool wt_tiles_format(const wt_tile *t, size_t n, const char *const *names, char *out, size_t size);

int wt_tiles_find(const wt_tile *t, size_t n, int kind); /* place, or -1 */
/* Take the button at from out and put it back at to; the rest close up. */
void wt_tiles_move(wt_tile *t, size_t n, size_t from, size_t to);
void wt_tiles_remove(wt_tile *t, size_t *n, size_t at);

/* How n buttons are laid out in a space. All in pixels. */
typedef struct {
    int width, height; /* the space */
    int w, h;          /* a button's usual size */
    int min_w, min_h;  /* as small as it may get */
    int gap, min_cols, spare; /* spare: height to leave free below if possible */
} wt_tile_space;
typedef struct {
    int cols, rows, w, h;
} wt_tile_grid;
wt_tile_grid wt_tiles_grid(size_t n, const wt_tile_space *s);

#endif
