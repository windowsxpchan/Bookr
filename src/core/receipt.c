#include "receipt.h"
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

typedef struct {
    wt_buf *b;
    bool pos;  /* ESC/POS, else plain text */
    int width; /* characters per line at normal size */
    wt_status st;
} slip;

static void raw(slip *r, const void *p, size_t n)
{
    if (r->st == WT_OK)
        r->st = wt_buf_append(r->b, p, n);
}

/* Code page 437 bytes: as they are for the printer, as UTF-8 in text. */
static void put437(slip *r, const char *s, size_t n)
{
    if (r->pos) {
        raw(r, s, n);
        return;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        uint32_t cp = c < 0x80 ? c : k_cp437[c - 0x80];
        char u[4];
        size_t k;
        if (cp < 0x80) {
            u[0] = (char)cp;
            k = 1;
        } else if (cp < 0x800) {
            u[0] = (char)(0xC0 | (cp >> 6));
            u[1] = (char)(0x80 | (cp & 0x3F));
            k = 2;
        } else {
            u[0] = (char)(0xE0 | (cp >> 12));
            u[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
            u[2] = (char)(0x80 | (cp & 0x3F));
            k = 3;
        }
        raw(r, u, k);
    }
}

static void spaces(slip *r, int n)
{
    for (int i = 0; i < n; i++)
        raw(r, " ", 1);
}

static void style(slip *r, int align, bool big, bool bold)
{
    if (!r->pos)
        return;
    const char cmd[] = {0x1B, 'a', (char)align, 0x1D, '!', (char)(big ? 0x11 : 0x00),
                        0x1B, 'E', (char)(bold ? 1 : 0)};
    raw(r, cmd, sizeof cmd);
}

/* One output line of len bytes, aligned within the line width. */
static void emit(slip *r, const char *s, size_t len, int align, bool big)
{
    if (!r->pos) {
        int w = r->width, used = (int)len * (big ? 2 : 1);
        int pad = align == CENTRE ? (w - used) / 2 : align == RIGHT ? w - used : 0;
        spaces(r, pad > 0 ? pad : 0);
        if (big) { /* spread out so the preview shows the double width */
            for (size_t i = 0; i < len; i++) {
                put437(r, s + i, 1);
                if (i + 1 < len)
                    raw(r, " ", 1);
            }
        } else {
            put437(r, s, len);
        }
    } else {
        put437(r, s, len);
    }
    raw(r, "\n", 1);
}

/* Word-wrapped text; newlines in it start new lines. */
static void text(slip *r, const char *utf8, int align, bool big, bool bold)
{
    size_t n = strlen(utf8);
    char *s = malloc(n + 1);
    if (!s) {
        r->st = WT_ERR_NOMEM;
        return;
    }
    size_t len = wt_to_cp437(utf8, s, n + 1);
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
        emit(r, s + i, end - i, align, big);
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
    char l[512], v[128];
    size_t ln = wt_to_cp437(label, l, sizeof l), vn = wt_to_cp437(value, v, sizeof v);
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
        put437(r, l + i, end - i);
        if (first) {
            spaces(r, w - (int)(end - i) - (int)vn);
            put437(r, v, vn);
        }
        raw(r, "\n", 1);
        first = false;
        i = end;
        while (i < ln && l[i] == ' ')
            i++;
    }
    style(r, LEFT, false, false);
}

static void rule(slip *r)
{
    for (int i = 0; i < r->width; i++)
        raw(r, "-", 1);
    raw(r, "\n", 1);
}

static void feed(slip *r, int lines)
{
    for (int i = 0; i < lines; i++)
        raw(r, "\n", 1);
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
        raw(r, c, sizeof c);
    } else {
        feed(r, 5); /* enough to tear off */
    }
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
        snprintf(line, sizeof line, "Tel. %s", s->shop_phone);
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
        snprintf(line, sizeof line, "Track your repair: %s", url);
        text(r, line, LEFT, false, false);
        return;
    }
    text(r, "Scan to track your repair", CENTRE, false, true);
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
    text(r, t->sale ? "SALE" : "WORK TICKET", CENTRE, false, true);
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
        pair(r, "Booked in", buf, false);
    } else {
        pair(r, "Booked in", d, false);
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
        snprintf(buf, sizeof buf, "Customer: %s (%u)", c->name, (unsigned)c->number);
        text(r, buf, LEFT, false, true);
        const char *phone = c->phone[0] ? c->phone : c->mobile;
        if (phone[0]) {
            snprintf(buf, sizeof buf, "Phone: %s", phone);
            text(r, buf, LEFT, false, false);
        }
    } else {
        text(r, "Customer: walk-in", LEFT, false, true);
    }
    if (t->manufacturer[0] || t->model[0]) {
        snprintf(buf, sizeof buf, "Equipment: %s%s%s", t->manufacturer,
                 t->manufacturer[0] && t->model[0] ? " " : "", t->model);
        text(r, buf, LEFT, false, false);
    }
    if (t->serial[0]) {
        snprintf(buf, sizeof buf, "%s: %s", s->serial_label, t->serial);
        text(r, buf, LEFT, false, false);
    }
    if (t->device_password[0]) {
        snprintf(buf, sizeof buf, "Password: %s", t->device_password);
        text(r, buf, LEFT, false, false);
    }
    snprintf(buf, sizeof buf, "Fault: %s", t->description);
    text(r, buf, LEFT, false, false);
    if (t->work_required[0]) {
        snprintf(buf, sizeof buf, "Work required: %s", t->work_required);
        text(r, buf, LEFT, false, false);
    }

    wt_totals tot = wt_ticket_totals(t, s->tax_rate_bp);
    if (t->estimate) {
        rule(r);
        money(s, t->estimate, m);
        pair(r, "Estimated cost", m, true);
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
                pair(r, "Tax", m, false);
            }
            if (tot.discount) {
                money(s, -tot.discount, m);
                pair(r, "Discount", m, false);
            }
            money(s, tot.total, m);
            pair(r, "Total", m, true);
        }
        if (t->deposit) {
            money(s, -t->deposit, m);
            snprintf(buf, sizeof buf, "Deposit paid%s%s%s", t->deposit_method[0] ? " (" : "",
                     t->deposit_method, t->deposit_method[0] ? ")" : "");
            pair(r, buf, m, false);
            if (t->ncharges) {
                money(s, tot.balance, m);
                pair(r, "Balance", m, true);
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
    slip r = {out, fmt == WT_RECEIPT_ESCPOS, s->receipt_width, WT_OK};
    if (r.width < 24 || r.width > 64)
        r.width = 48;
    int copies = r.pos ? s->receipt_copies : 1;
    if (copies < 1 || copies > 5)
        copies = 1;
    for (int k = 0; k < copies; k++) {
        const char *label = copies < 2 ? NULL : k == 0 ? "CUSTOMER COPY" : k == 1 ? "SHOP COPY" : NULL;
        begin(&r);
        one_slip(&r, db, t, label);
        finish(&r, s->receipt_cut);
    }
    return r.st;
}

wt_status wt_receipt_test(const wt_settings *s, wt_receipt_format fmt, wt_buf *out)
{
    slip r = {out, fmt == WT_RECEIPT_ESCPOS, s->receipt_width, WT_OK};
    if (r.width < 24 || r.width > 64)
        r.width = 48;
    begin(&r);
    shop_header(&r, s);
    rule(&r);
    text(&r, "PRINTER TEST", CENTRE, false, true);
    char ruler[72];
    for (int i = 0; i < r.width; i++)
        ruler[i] = (char)('0' + (i + 1) % 10);
    ruler[r.width] = 0;
    text(&r, "The next line should just fit:", LEFT, false, false);
    text(&r, ruler, LEFT, false, false);
    char money_line[80];
    snprintf(money_line, sizeof money_line, "Currency: %s12.34  Accents: \xC3\xA9 \xC3\xBC \xC3\xB1",
             s->currency);
    text(&r, money_line, LEFT, false, false);
    text(&r, "00000001", CENTRE, true, true);
    barcode(&r, "00000001");
    rule(&r);
    finish(&r, s->receipt_cut);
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
