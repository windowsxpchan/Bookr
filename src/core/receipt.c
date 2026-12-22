#include "receipt.h"
#include "booking.h"
#include "i18n.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#  include <winspool.h>
#endif

/* ----------------------------------------------------------- code page 437 */

/* Unicode code points of bytes 0x80-0xFF in code page 437. */
static const uint16_t k_cp437[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, /* 80 */
    0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9, /* 90 */
    0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA, /* A0 */
    0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, /* B0 */
    0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, /* C0 */
    0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, /* D0 */
    0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, /* E0 */
    0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248, /* F0 */
    0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,
};

/* Plain letters for U+00C0-U+00FF that code page 437 lacks. */
static const char k_latin1_base[] =
    "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPs"
    "aaaaaaaceeeeiiiidnooooo/ouuuuypy";

/* Decode one UTF-8 character; returns its length (an invalid byte counts as
 * one, with *cp = '?'). */
static size_t utf8_next(const unsigned char *s, uint32_t *cp)
{
    if (s[0] < 0x80) {
        *cp = s[0];
        return 1;
    }
    size_t n = (s[0] & 0xE0) == 0xC0 ? 2 : (s[0] & 0xF0) == 0xE0 ? 3 : (s[0] & 0xF8) == 0xF0 ? 4 : 0;
    if (n == 0) {
        *cp = '?';
        return 1;
    }
    uint32_t v = s[0] & (0x7F >> n);
    for (size_t i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) {
            *cp = '?';
            return 1;
        }
        v = (v << 6) | (s[i] & 0x3F);
    }
    *cp = v;
    return n;
}

size_t wt_to_cp437(const char *utf8, char *out, size_t outsz)
{
    const unsigned char *s = (const unsigned char *)utf8;
    size_t o = 0;
    while (*s && o + 1 < outsz) {
        uint32_t cp;
        s += utf8_next(s, &cp);
        const char *rep = NULL;
        char one = '?';
        if (cp == '\t' || cp == '\r') {
            one = ' ';
        } else if (cp >= 0x20 && cp < 0x7F) {
            one = (char)cp;
        } else if (cp == '\n') {
            one = '\n';
        } else {
            bool found = false;
            for (int i = 0; i < 128 && !found; i++) {
                if (k_cp437[i] == cp) {
                    one = (char)(0x80 + i);
                    found = true;
                }
            }
            if (!found) {
                if (cp >= 0xC0 && cp <= 0xFF)
                    one = k_latin1_base[cp - 0xC0];
                else if (cp == 0x20AC)
                    rep = "EUR";
                else if (cp == 0x2018 || cp == 0x2019)
                    one = '\'';
                else if (cp == 0x201C || cp == 0x201D)
                    one = '"';
                else if (cp == 0x2013 || cp == 0x2014)
                    one = '-';
                else if (cp == 0x2026)
                    rep = "...";
            }
        }
        if (rep) {
            for (; *rep && o + 1 < outsz; rep++)
                out[o++] = *rep;
        } else {
            out[o++] = one;
        }
    }
    out[o] = 0;
    return o;
}
/* ----------------------------------------------------------------- output */

enum { LEFT = 0, CENTRE = 1, RIGHT = 2 };
enum { LINE_MAX_CELLS = 160 };

/* A slip is built line by line. Each character is one cell of the line, so
 * wrapping and lining up columns work the same in every output: code page
 * 437 bytes for the printer, UTF-8 for previews, or pictures of the text
 * (settings receipt_image), which the printer prints as dots. */
typedef struct {
    wt_buf *b;
    bool pos;   /* ESC/POS, else plain text */
    bool image; /* ESC/POS with the text drawn as pictures */
    bool unicode; /* cells keep every character (pictures, or their preview) */
    int width;  /* characters per line at normal size */
    int align;  /* the current style, from style() */
    bool big, bold;
    uint32_t line[LINE_MAX_CELLS];
    int ln;
    wt_buf band; /* picture rows not yet sent: dots/8 bytes a row */
    int band_rows;
    wt_status st;
} slip;

static void raw(slip *r, const void *p, size_t n)
{
    if (r->st == WT_OK)
        r->st = wt_buf_append(r->b, p, n);
}

/* UTF-8 to cells: the characters as they will print. Without pictures,
 * that is what code page 437 can show (EUR for the euro sign and so on). */
static uint32_t *to_cells(const slip *r, const char *utf8, size_t *count)
{
    size_t n = strlen(utf8);
    uint32_t *c = malloc((n + 1) * sizeof *c);
    if (!c)
        return NULL;
    size_t k = 0;
    if (r->unicode) {
        const unsigned char *s = (const unsigned char *)utf8;
        while (*s) {
            uint32_t cp;
            s += utf8_next(s, &cp);
            if (cp == '\t' || cp == '\r')
                cp = ' ';
            else if (cp != '\n' && (cp < 0x20 || (cp >= 0x7F && cp < 0xA0)))
                continue;
            c[k++] = cp;
        }
    } else {
        char *b = malloc(n + 1);
        if (!b) {
            free(c);
            return NULL;
        }
        size_t bn = wt_to_cp437(utf8, b, n + 1);
        for (size_t i = 0; i < bn; i++) {
            unsigned char ch = (unsigned char)b[i];
            c[k++] = ch < 0x80 ? ch : k_cp437[ch - 0x80];
        }
        free(b);
    }
    *count = k;
    return c;
}

static unsigned char cp437_byte(uint32_t cp)
{
    if (cp < 0x80)
        return (unsigned char)cp;
    for (int i = 0; i < 128; i++)
        if (k_cp437[i] == cp)
            return (unsigned char)(0x80 + i);
    return '?';
}

static void put_utf8(slip *r, uint32_t cp)
{
    char u[4];
    size_t k;
    if (cp < 0x80) {
        u[0] = (char)cp;
        k = 1;
    } else if (cp < 0x800) {
        u[0] = (char)(0xC0 | (cp >> 6));
        u[1] = (char)(0x80 | (cp & 0x3F));
        k = 2;
    } else if (cp < 0x10000) {
        u[0] = (char)(0xE0 | (cp >> 12));
        u[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        u[2] = (char)(0x80 | (cp & 0x3F));
        k = 3;
    } else {
        u[0] = (char)(0xF0 | (cp >> 18));
        u[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        u[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        u[3] = (char)(0x80 | (cp & 0x3F));
        k = 4;
    }
    raw(r, u, k);
}

static void put(slip *r, const uint32_t *c, size_t n)
{
    for (size_t i = 0; i < n && r->ln < LINE_MAX_CELLS; i++)
        r->line[r->ln++] = c[i];
}

static void spaces(slip *r, int n)
{
    for (int i = 0; i < n && r->ln < LINE_MAX_CELLS; i++)
        r->line[r->ln++] = ' ';
}

static void style(slip *r, int align, bool big, bool bold)
{
    r->align = align;
    r->big = big;
    r->bold = bold;
    if (!r->pos)
        return;
    const char cmd[] = {0x1B, 'a', (char)(r->image ? LEFT : align), 0x1D, '!',
                        (char)(big && !r->image ? 0x11 : 0x00), 0x1B, 'E', (char)(bold ? 1 : 0)};
    raw(r, cmd, sizeof cmd);
}

/* ---- text as pictures (Windows only: drawn with GDI) */

/* Printable width in dots: 576 on 80 mm paper, 384 on 58 mm. */
static int dots_wide(const slip *r)
{
    return r->width <= 32 ? 384 : 576;
}

/* Send the picture rows gathered so far, as GS v 0 raster images. */
static void flush_band(slip *r)
{
    if (!r->image || r->band_rows == 0)
        return;
    int wb = dots_wide(r) / 8;
    const unsigned char *p = (const unsigned char *)r->band.data;
    for (int row = 0; row < r->band_rows;) {
        int h = r->band_rows - row > 960 ? 960 : r->band_rows - row;
        const char cmd[] = {0x1D, 'v', '0', 0, (char)(wb & 0xFF), (char)(wb >> 8),
                            (char)(h & 0xFF), (char)(h >> 8)};
        raw(r, cmd, sizeof cmd);
        raw(r, p + (size_t)row * (size_t)wb, (size_t)h * (size_t)wb);
        row += h;
    }
    r->band.len = 0;
    r->band_rows = 0;
}

#ifdef _WIN32
static void blank_rows(slip *r, int rows)
{
    int wb = dots_wide(r) / 8;
    for (int i = 0; i < rows * wb && r->st == WT_OK; i++)
        r->st = wt_buf_append(&r->band, "\0", 1);
    r->band_rows += rows;
}

/* Draw the current line into new rows of the band: each cell in its own
 * column, so lines up as on a text slip, with Windows' fonts for any letter. */
static void draw_line(slip *r)
{
    int dots = dots_wide(r), wb = dots / 8;
    int scale = r->big ? 2 : 1;
    int cw = dots / r->width * scale; /* a cell's width in dots */
    int fh = cw * 9 / 5, rows = fh + 6 * scale; /* Consolas is about 0.55 em wide */
    if (r->ln == 0) {
        blank_rows(r, rows);
        return;
    }
    struct {
        BITMAPINFOHEADER h;
        RGBQUAD pal[2];
    } bi;
    memset(&bi, 0, sizeof bi);
    bi.h.biSize = sizeof bi.h;
    bi.h.biWidth = dots;
    bi.h.biHeight = -rows; /* top row first */
    bi.h.biPlanes = 1;
    bi.h.biBitCount = 1;
    bi.h.biCompression = BI_RGB;
    bi.pal[1].rgbRed = bi.pal[1].rgbGreen = bi.pal[1].rgbBlue = 255; /* 1: paper, 0: ink */
    void *bits = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = dc ? CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
    if (!bmp || !bits) {
        if (dc)
            DeleteDC(dc);
        r->st = WT_ERR_IO;
        return;
    }
    HGDIOBJ old = SelectObject(dc, bmp);
    PatBlt(dc, 0, 0, dots, rows, WHITENESS);
    HFONT f = CreateFontW(-fh, 0, 0, 0, r->bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                          OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY,
                          FIXED_PITCH | FF_MODERN, L"Consolas");
    HGDIOBJ oldf = f ? SelectObject(dc, f) : NULL;
    SetTextColor(dc, RGB(0, 0, 0));
    SetBkMode(dc, TRANSPARENT);
    wchar_t w[LINE_MAX_CELLS];
    INT dx[LINE_MAX_CELLS];
    int n = 0;
    for (int i = 0; i < r->ln; i++) {
        uint32_t cp = r->line[i];
        w[n] = cp > 0xFFFF ? L'?' : (wchar_t)cp;
        dx[n++] = cw;
    }
    int used = n * cw, x = r->align == CENTRE ? (dots - used) / 2 : r->align == RIGHT ? dots - used : 0;
    if (x < 0)
        x = 0;
    /* each glyph centred in its cell */
    SIZE one;
    int nudge = GetTextExtentPoint32W(dc, L"M", 1, &one) && one.cx < cw ? (cw - one.cx) / 2 : 0;
    ExtTextOutW(dc, x + nudge, (rows - fh) / 2, 0, NULL, w, (UINT)n, dx);
    GdiFlush();
    int stride = ((dots + 31) / 32) * 4;
    for (int y = 0; y < rows && r->st == WT_OK; y++) {
        char row[LINE_MAX_CELLS];
        const unsigned char *src = (const unsigned char *)bits + (size_t)y * (size_t)stride;
        for (int i = 0; i < wb; i++)
            row[i] = (char)~src[i]; /* the printer wants 1 for a black dot */
        r->st = wt_buf_append(&r->band, row, (size_t)wb);
    }
    r->band_rows += rows;
    if (oldf)
        SelectObject(dc, oldf);
    if (f)
        DeleteObject(f);
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
}
#endif

/* End the line being built, and send it. */
static void endline(slip *r)
{
    if (r->image) {
#ifdef _WIN32
        draw_line(r);
#endif
    } else if (r->pos) {
        for (int i = 0; i < r->ln; i++) {
            unsigned char b = cp437_byte(r->line[i]);
            raw(r, &b, 1);
        }
        raw(r, "\n", 1);
    } else {
        int used = r->ln * (r->big ? 2 : 1), w = r->width;
        int pad = r->align == CENTRE ? (w - used) / 2 : r->align == RIGHT ? w - used : 0;
        for (int i = 0; i < pad; i++)
            raw(r, " ", 1);
        for (int i = 0; i < r->ln; i++) {
            put_utf8(r, r->line[i]);
            if (r->big && i + 1 < r->ln)
                raw(r, " ", 1); /* spread out so the preview shows the double width */
        }
        raw(r, "\n", 1);
    }
    r->ln = 0;
}

/* Word-wrapped text; newlines in it start new lines. */
static void text(slip *r, const char *utf8, int align, bool big, bool bold)
{
    size_t len;
    uint32_t *s = to_cells(r, utf8, &len);
    if (!s) {
        r->st = WT_ERR_NOMEM;
        return;
    }
    int w = big ? r->width / 2 : r->width;
    style(r, align, big, bold);
    size_t i = 0;
    while (i < len) {
        size_t end = i, brk = 0;
        while (end < len && s[end] != '\n' && (int)(end - i) < w) {
            if (s[end] == ' ')
                brk = end;
            end++;
        }
        size_t next;
        if (end < len && s[end] == '\n') {
            next = end + 1;
        } else if (end < len && brk > i && s[end] != ' ') {
            end = brk; /* break at the last space */
            next = brk + 1;
        } else {
            next = end;
        }
        while (end > i && s[end - 1] == ' ')
            end--;
        put(r, s + i, end - i);
        endline(r);
        i = next;
        while (i < len && s[i] == ' ')
            i++;
    }
    style(r, LEFT, false, false);
    free(s);
}

/* "label .... value" on one line, the label wrapping if it must. */
static void pair(slip *r, const char *label, const char *value, bool bold)
{
    size_t ln, vn;
    uint32_t *l = to_cells(r, label, &ln), *v = to_cells(r, value, &vn);
    if (!l || !v) {
        free(l);
        free(v);
        r->st = WT_ERR_NOMEM;
        return;
    }
    if (vn > 64)
        vn = 64;
    int w = r->width;
    int room = w - (int)vn - 1;
    if (room < 8)
        room = 8;
    style(r, LEFT, false, bold);
    size_t i = 0;
    bool first = true;
    while (first || i < ln) {
        size_t end = i + (size_t)room < ln ? i + (size_t)room : ln;
        if (end < ln) { /* break at a space if there is one */
            size_t k = end;
            while (k > i && l[k] != ' ')
                k--;
            if (k > i)
                end = k;
        }
        put(r, l + i, end - i);
        if (first) {
            spaces(r, w - (int)(end - i) - (int)vn);
            put(r, v, vn);
        }
        endline(r);
        first = false;
        i = end;
        while (i < ln && l[i] == ' ')
            i++;
    }
    style(r, LEFT, false, false);
    free(l);
    free(v);
}

static void rule(slip *r)
{
    for (int i = 0; i < r->width && r->ln < LINE_MAX_CELLS; i++)
        r->line[r->ln++] = '-';
    endline(r);
}

static void feed(slip *r, int lines)
{
    for (int i = 0; i < lines; i++)
        endline(r);
}

/* CODE39 barcode of a ticket number, centred (printer only). */
static void barcode(slip *r, const char *number)
{
    if (!r->pos)
        return;
    char data[16];
    size_t n = 0;
    for (const char *p = number; *p && n < sizeof data - 1; p++) {
        char c = *p >= 'a' && *p <= 'z' ? (char)(*p - 32) : *p;
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || c == '-' || c == '.'))
            return; /* not encodable: skip the barcode */
        data[n++] = c;
    }
    flush_band(r);
    const char setup[] = {0x1B, 'a', 1,      /* centre */
                          0x1D, 'h', 64,     /* height in dots */
                          0x1D, 'w', 2,      /* module width */
                          0x1D, 'H', 0,      /* no text under it: printed above */
                          0x1D, 'k', 4};     /* CODE39, NUL-terminated */
    raw(r, setup, sizeof setup);
    raw(r, data, n);
    raw(r, "\0\n", 2);
    style(r, LEFT, false, false);
}

static void begin(slip *r)
{
    if (r->pos) {
        const char init[] = {0x1B, '@', 0x1B, 't', 0}; /* reset; code page 437 */
        raw(r, init, sizeof init);
    }
}

static void finish(slip *r, bool cut)
{
    if (!r->pos)
        return;
    if (cut) {
        const char c[] = {0x1D, 'V', 66, 0}; /* feed to the cutter, partial cut */
        feed(r, 1);
        flush_band(r);
        raw(r, c, sizeof c);
    } else {
        feed(r, 5); /* enough to tear off */
        flush_band(r);
    }
}

static void slip_init(slip *r, wt_buf *out, const wt_settings *s, wt_receipt_format fmt)
{
    memset(r, 0, sizeof *r);
    r->b = out;
    r->pos = fmt == WT_RECEIPT_ESCPOS;
#ifdef _WIN32
    r->image = r->pos && s->receipt_image;
#endif
    /* a preview of a picture slip shows every character, as the picture will */
    r->width = s->receipt_width;
    if (r->width < 24 || r->width > 64)
        r->width = 48;
    r->unicode = r->image || (!r->pos && s->receipt_image);
    r->st = WT_OK;
}


static void fmt_date(const wt_settings *s, wt_date d, char out[11])
{
    if (!wt_date_is_set(d)) {
        out[0] = 0;
        return;
    }
    if (s->date_order == WT_DATE_MDY)
        snprintf(out, 11, "%02d/%02d/%04d", d.month % 100, d.day % 100, d.year % 10000);
    else
        snprintf(out, 11, "%02d/%02d/%04d", d.day % 100, d.month % 100, d.year % 10000);
}

static void money(const wt_settings *s, wt_cents v, char out[40])
{
    char m[24];
    wt_format_fixed2(v < 0 ? -v : v, m);
    snprintf(out, 40, "%s%s%s", v < 0 ? "-" : "", s->currency, m);
}

static void shop_header(slip *r, const wt_settings *s)
{
    text(r, s->shop_name, CENTRE, true, true);
    if (s->shop_address[0])
        text(r, s->shop_address, CENTRE, false, false);
    if (s->shop_phone[0]) {
        char line[64];
        snprintf(line, sizeof line, TR("Tel. %s"), s->shop_phone);
        text(r, line, CENTRE, false, false);
    }
    if (s->shop_email[0])
        text(r, s->shop_email, CENTRE, false, false);
}

/* The address of the WebLink status page for this ticket, filled in so the
 * customer's phone opens their repair straight away; false if not set up. */
static bool track_url(const wt_settings *s, const wt_ticket *t, const wt_customer *c,
                      char *out, size_t size)
{
    if (!s->receipt_qr || !s->weblink_url[0] || t->sale)
        return false;
    /* the status page needs the last 4 digits of the phone number: without one
     * the customer couldn't see their repair, so leave the code off */
    char tel[5];
    if (!c || !(wt_last_digits(c->phone, 4, tel) || wt_last_digits(c->mobile, 4, tel)))
        return false;
    int n = snprintf(out, size, "%s%cticket=%s&tel=%s", s->weblink_url,
                     strchr(s->weblink_url, '?') ? '&' : '?', t->number, tel);
    return n > 0 && (size_t)n < size;
}

/* A QR code (model 2, error correction M), centred, with a line saying what
 * it is for. ESC/POS printers only; plain text gets the address instead. */
static void qr_code(slip *r, const char *url)
{
    if (!r->pos) {
        char line[300];
        snprintf(line, sizeof line, TR("Track your repair: %s"), url);
        text(r, line, LEFT, false, false);
        return;
    }
    text(r, TR("Scan to track your repair"), CENTRE, false, true);
    flush_band(r);
    size_t n = strlen(url) + 3;
    const char model[] = {0x1B, 'a', 1,                                  /* centre */
                          0x1D, '(', 'k', 4, 0, 49, 65, 50, 0,           /* model 2 */
                          0x1D, '(', 'k', 3, 0, 49, 67, 0,               /* module size */
                          0x1D, '(', 'k', 3, 0, 49, 69, 49};             /* correction M */
    char cmd[sizeof model];
    memcpy(cmd, model, sizeof model);
    cmd[19] = (char)(r->width >= 42 ? 6 : 4);
    raw(r, cmd, sizeof cmd);
    const char store[] = {0x1D, '(', 'k', (char)(n & 0xFF), (char)(n >> 8), 49, 80, 48};
    raw(r, store, sizeof store);
    raw(r, url, strlen(url));
    const char print[] = {0x1D, '(', 'k', 3, 0, 49, 81, 48, '\n'};
    raw(r, print, sizeof print);
    style(r, LEFT, false, false);
}

/* ------------------------------------------------------------ booking slip */

static void one_slip(slip *r, const wt_db *db, const wt_ticket *t, const char *copy_label)
{
    const wt_settings *s = &db->settings;
    const wt_customer *c = NULL;
    for (size_t i = 0; i < db->ncustomers; i++)
        if (db->customers[i].number == t->customer_no)
            c = &db->customers[i];
    char buf[600], d[11], m[40];

    shop_header(r, s);
    rule(r);
    if (copy_label)
        text(r, copy_label, CENTRE, false, true);
    text(r, t->sale ? TR("SALE") : TR("WORK TICKET"), CENTRE, false, true);
    text(r, t->number, CENTRE, true, true);
    barcode(r, t->number);
    if (t->priority)
        text(r, "*** PRIORITY ***", CENTRE, false, true);
    feed(r, 1);

    fmt_date(s, t->received, d);
    if (t->received_time >= 0) {
        char bt[6];
        wt_time_format(t->received_time, bt);
        snprintf(buf, sizeof buf, "%s %s", d, bt);
        pair(r, TR("Booked in"), buf, false);
    } else {
        pair(r, TR("Booked in"), d, false);
    }
    if (wt_date_is_set(t->collect_date)) {
        fmt_date(s, t->collect_date, d);
        char tm[6] = "";
        if (t->collect_time >= 0)
            wt_time_format(t->collect_time, tm);
        snprintf(buf, sizeof buf, "%s%s%s", d, tm[0] ? " " : "", tm);
        pair(r, t->collected ? s->collected_label : s->collect_label, buf, true);
    }
    rule(r);

    if (c) {
        snprintf(buf, sizeof buf, TR("Customer: %s (%u)"), c->name, (unsigned)c->number);
        text(r, buf, LEFT, false, true);
        const char *phone = c->phone[0] ? c->phone : c->mobile;
        if (phone[0]) {
            snprintf(buf, sizeof buf, TR("Phone: %s"), phone);
            text(r, buf, LEFT, false, false);
        }
    } else {
        text(r, TR("Customer: walk-in"), LEFT, false, true);
    }
    if (t->manufacturer[0] || t->model[0]) {
        snprintf(buf, sizeof buf, TR("Equipment: %s%s%s"), t->manufacturer,
                 t->manufacturer[0] && t->model[0] ? " " : "", t->model);
        text(r, buf, LEFT, false, false);
    }
    if (t->serial[0]) {
        snprintf(buf, sizeof buf, "%s: %s", s->serial_label, t->serial);
        text(r, buf, LEFT, false, false);
    }
    if (t->device_password[0]) {
        snprintf(buf, sizeof buf, TR("Password: %s"), t->device_password);
        text(r, buf, LEFT, false, false);
    }
    snprintf(buf, sizeof buf, TR("Fault: %s"), t->description);
    text(r, buf, LEFT, false, false);
    if (t->work_required[0]) {
        snprintf(buf, sizeof buf, TR("Work required: %s"), t->work_required);
        text(r, buf, LEFT, false, false);
    }

    if (!t->sale && wt_check_any(t)) {
        static const struct {
            wt_check_answer answer;
            const char *line;
        } lines[] = {{WT_CHECK_WORKS, TR_NOOP("Working: %s")},
                     {WT_CHECK_FAULT, TR_NOOP("Not working: %s")},
                     {WT_CHECK_UNTESTED, TR_NOOP("Not tested: %s")}};
        rule(r);
        text(r, TR("Checked when booked in"), LEFT, false, true);
        for (size_t i = 0; i < WT_ARRAY_LEN(lines); i++) {
            char items[500];
            wt_check_list(t->checklist, lines[i].answer, items, sizeof items);
            if (!items[0])
                continue;
            snprintf(buf, sizeof buf, TR(lines[i].line), items);
            text(r, buf, LEFT, false, false);
        }
        if (t->condition[0]) {
            snprintf(buf, sizeof buf, TR("Existing damage: %s"), t->condition);
            text(r, buf, LEFT, false, false);
        }
    }

    wt_totals tot = wt_ticket_totals(t, s->tax_rate_bp);
    if (t->estimate) {

        rule(r);
        money(s, t->estimate, m);
        pair(r, TR("Estimated cost"), m, true);
    }
    if (t->approval == WT_APPROVAL_APPROVED) {
        if (!t->estimate)
            rule(r);
        wt_approval_text(t, s, buf, sizeof buf);
        text(r, buf, LEFT, false, false);
    }
    if (t->ncharges || t->deposit) {
        rule(r);
        for (size_t i = 0; i < t->ncharges; i++) {
            money(s, wt_ticket_line_amount(t, i), m);
            pair(r, t->charges[i].description, m, false);
        }
        if (t->ncharges) {
            if (tot.tax) {
                money(s, tot.tax, m);
                pair(r, TR("Tax"), m, false);
            }
            if (tot.discount) {
                money(s, -tot.discount, m);
                pair(r, TR("Discount"), m, false);
            }
            money(s, tot.total, m);
            pair(r, TR("Total"), m, true);
        }
        if (t->deposit) {
            money(s, -t->deposit, m);
            snprintf(buf, sizeof buf, TR("Deposit paid%s%s%s"), t->deposit_method[0] ? " (" : "",
                     t->deposit_method, t->deposit_method[0] ? ")" : "");
            pair(r, buf, m, false);
            if (t->ncharges) {
                money(s, tot.balance, m);
                pair(r, TR("Balance"), m, true);
            }
        }
    }
    rule(r);
    if (s->receipt_footer[0]) {
        text(r, s->receipt_footer, CENTRE, false, false);
        feed(r, 1);
    }
    char url[300];
    if (track_url(s, t, c, url, sizeof url)) {
        qr_code(r, url);
        feed(r, 1);
    }
}

wt_status wt_receipt_ticket(const wt_db *db, const wt_ticket *t, wt_receipt_format fmt,
                            wt_buf *out)
{
    const wt_settings *s = &db->settings;
    slip r;
    slip_init(&r, out, s, fmt);
    int copies = r.pos ? s->receipt_copies : 1;
    if (copies < 1 || copies > 5)
        copies = 1;
    for (int k = 0; k < copies; k++) {
        const char *label = copies < 2 ? NULL : k == 0 ? TR("CUSTOMER COPY") : k == 1 ? TR("SHOP COPY") : NULL;
        begin(&r);
        one_slip(&r, db, t, label);
        finish(&r, s->receipt_cut);
    }
    wt_buf_free(&r.band);
    return r.st;
}

wt_status wt_receipt_test(const wt_settings *s, wt_receipt_format fmt, wt_buf *out)
{
    slip r;
    slip_init(&r, out, s, fmt);
    begin(&r);
    shop_header(&r, s);
    rule(&r);
    text(&r, TR("PRINTER TEST"), CENTRE, false, true);
    char ruler[72];
    for (int i = 0; i < r.width; i++)
        ruler[i] = (char)('0' + (i + 1) % 10);
    ruler[r.width] = 0;
    text(&r, TR("The next line should just fit:"), LEFT, false, false);
    text(&r, ruler, LEFT, false, false);
    char money_line[80];
    snprintf(money_line, sizeof money_line, "%s %s12.34  %s \xE2\x82\xAC" "5.00", TR("Currency:"), s->currency, TR("Euro:"));
    text(&r, money_line, LEFT, false, false);
    snprintf(money_line, sizeof money_line, "%s \xC3\xA9 \xC3\xBC \xC3\xB1 \xC3\xA7 \xC3\xB8 \xC5\x82 \xC5\x91 \xC5\x9F \xC4\x9F \xCE\xA9 \xD0\x96", TR("Accents:"));
    text(&r, money_line, LEFT, false, false);
    text(&r, "00000001", CENTRE, true, true);
    barcode(&r, "00000001");
    rule(&r);
    finish(&r, s->receipt_cut);
    wt_buf_free(&r.band);
    return r.st;
}

/* ---------------------------------------------------------------- printing */

wt_status wt_print_raw(const char *printer, const char *doc_name, const void *data,
                       size_t len)
{
    if (!printer || !printer[0] || len > 0x7FFFFFFF)
        return WT_ERR_INVALID;
#ifdef _WIN32
    wchar_t name[256], doc[128];
    if (!MultiByteToWideChar(CP_UTF8, 0, printer, -1, name, 256) ||
        !MultiByteToWideChar(CP_UTF8, 0, doc_name ? doc_name : "Bookr", -1, doc, 128))
        return WT_ERR_INVALID;
    HANDLE h;
    if (!OpenPrinterW(name, &h, NULL))
        return WT_ERR_NOT_FOUND;
    DOC_INFO_1W di = {doc, NULL, L"RAW"};
    wt_status st = WT_ERR_IO;
    if (StartDocPrinterW(h, 1, (LPBYTE)&di)) {
        if (StartPagePrinter(h)) {
            DWORD written = 0;
            if (WritePrinter(h, (LPVOID)data, (DWORD)len, &written) && written == len)
                st = WT_OK;
            EndPagePrinter(h);
        }
        EndDocPrinter(h);
    }
    ClosePrinter(h);
    return st;
#else
    (void)doc_name;
    FILE *fp = wt_fopen(printer, "wb");
    if (!fp)
        return WT_ERR_NOT_FOUND;
    bool ok = fwrite(data, 1, len, fp) == len;
    if (fclose(fp) != 0)
        ok = false;
    return ok ? WT_OK : WT_ERR_IO;
#endif
}
