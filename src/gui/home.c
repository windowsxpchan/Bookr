/* Bookr GUI - home screen: a greeting and four counters across the top, then
 * large buttons for the everyday jobs, with the shop name written large
 * across the background, as the original program opened. Which buttons and
 * counters are shown, their order and their colours are the user's choice,
 * made by right-clicking one or in Setup > Customise home screen. The latest
 * tickets are in a small window of their own at the right, which can be
 * moved and resized. */
#include "gui.h"

#include "activity.h"
#include "strutil.h"
#include "tiles.h"

#include <commdlg.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define REG_KEY L"Software\\Bookr"

#define YELLOW RGB(242, 184, 48)
#define ORANGE RGB(238, 124, 50)
#define RED RGB(226, 82, 82)
#define PINK RGB(214, 84, 148)
#define PURPLE RGB(142, 98, 216)
#define BLUE RGB(76, 122, 232)
#define TEAL RGB(24, 158, 168)
#define GREEN RGB(54, 166, 102)
#define GREY RGB(118, 128, 142)

/* the colours offered; any other can be mixed */
static const struct {
    const wchar_t *name;
    COLORREF colour;
} k_palette[] = {
    {TRW_NOOP(L"Yellow"), YELLOW}, {TRW_NOOP(L"Orange"), ORANGE}, {TRW_NOOP(L"Red"), RED},
    {TRW_NOOP(L"Pink"), PINK},     {TRW_NOOP(L"Purple"), PURPLE}, {TRW_NOOP(L"Blue"), BLUE},
    {TRW_NOOP(L"Teal"), TEAL},     {TRW_NOOP(L"Green"), GREEN},   {TRW_NOOP(L"Grey"), GREY},
};
#define NPALETTE ((int)WT_ARRAY_LEN(k_palette))

typedef struct {
    const char *name; /* in the saved layout: never change one */
    int id;           /* command sent to the main window */
    const wchar_t *text;
    COLORREF colour;
} item;

/* Every button there can be. The first NUSUAL are shown until the user
 * chooses others. */
static const item k_tiles[] = {
    {"new_ticket", IDM_NEW_TICKET, TRW_NOOP(L"New ticket"), YELLOW},
    {"edit_ticket", IDM_FIND, TRW_NOOP(L"Edit ticket"), YELLOW},
    {"sell", IDM_SELL, TRW_NOOP(L"Sell stock"), RED},
    {"new_customer", IDM_ADD_CUSTOMER, TRW_NOOP(L"New customer"), BLUE},
    {"new_stock", IDM_ADD_STOCK, TRW_NOOP(L"New stock item"), BLUE},
    {"tickets", IDM_TICKET_LIST, TRW_NOOP(L"Open tickets"), BLUE},
    {"customers", IDM_CUSTOMER_LIST, TRW_NOOP(L"Customers"), BLUE},
    {"stock", IDM_STOCK_LIST, TRW_NOOP(L"Stock"), BLUE},
    {"quotes", IDM_QUOTE_LIST, TRW_NOOP(L"Quotations"), BLUE},
    {"new_quote", IDM_NEW_QUOTE, TRW_NOOP(L"New quote"), BLUE},
    {"notify", IDM_NOTIFY, TRW_NOOP(L"Notify customer"), YELLOW},
    {"time_clock", IDM_TIMECLOCK, TRW_NOOP(L"Time clock"), TEAL},
    {"scheduler", IDM_SCHEDULER, TRW_NOOP(L"Scheduler"), TEAL},
    {"worksheet", IDM_WORKSHEET, TRW_NOOP(L"Print worksheet"), TEAL},
    {"employees", IDM_EMPLOYEES, TRW_NOOP(L"Employees"), TEAL},
    {"low_stock", IDM_LOW_STOCK, TRW_NOOP(L"Low stock"), ORANGE},
    {"orders", IDM_ORDER_LIST, TRW_NOOP(L"Stock orders"), ORANGE},
    {"new_order", IDM_NEW_ORDER, TRW_NOOP(L"New stock order"), ORANGE},
    {"suppliers", IDM_SUPPLIERS, TRW_NOOP(L"Suppliers"), ORANGE},
    {"laybys", IDM_LAYBY_LIST, TRW_NOOP(L"Lay-bys"), PURPLE},
    {"new_layby", IDM_NEW_LAYBY, TRW_NOOP(L"New lay-by"), PURPLE},
    {"payment", IDM_ACCEPT_PAYMENT, TRW_NOOP(L"Accept payment"), GREEN},
    {"invoice", IDM_INVOICE, TRW_NOOP(L"Print invoice"), GREEN},
    {"statement", IDM_STATEMENT, TRW_NOOP(L"Account statement"), GREEN},
    {"holders", IDM_HOLDERS, TRW_NOOP(L"Account holders"), GREEN},
    {"contracts", IDM_CONTRACT_LIST, TRW_NOOP(L"Service contracts"), GREEN},
    {"reports", IDM_REPORTS, TRW_NOOP(L"Reports"), GREY},
    {"backup", IDM_BACKUP, TRW_NOOP(L"Back up"), GREY},
    {"settings", IDM_SETTINGS, TRW_NOOP(L"Settings"), GREY},
    {"manual", IDM_MANUAL, TRW_NOOP(L"Manual"), GREY},
};
enum { NTILES = WT_ARRAY_LEN(k_tiles), NUSUAL = 9 };

static const item k_counters[] = {
    {"in_progress", 0, TRW_NOOP(L"In progress tickets"), BLUE},
    {"booked_today", 0, TRW_NOOP(L"Booked in today"), YELLOW},
    {"completed_today", 0, TRW_NOOP(L"Completed today"), GREEN},
    {"last_ticket", 0, TRW_NOOP(L"Last ticket booked at"), RED},
};
enum { NCOUNTERS = WT_ARRAY_LEN(k_counters) };

#define MAXROWS 24

static struct {
    HWND wnd;
    HWND buttons[NTILES], counters[NCOUNTERS]; /* by their place in the tables above */
    HWND add, done, reset;                     /* shown while customising */
    HWND hot;                                  /* the button the mouse is over */
    bool editing;
    HFONT tile_font, f_hello, f_date, f_label, f_big, f_small;
    wchar_t values[NCOUNTERS][24];
    HWND pan; /* the latest tickets: a small window of its own inside this one */
    HWND rows[MAXROWS], ticks[MAXROWS], all, dock;
    HFONT f_row, f_head, f_tick;
    char row_no[MAXROWS][WT_TICKET_NO_LEN + 1]; /* the tickets in the panel, newest first */
    int nrows;
    RECT panel; /* its usual place, at the right; empty when there is no room */
    int right;  /* where the counters end: the date lines up with it */
    int bottom; /* where the buttons end */
    wchar_t last_sub[48];                  /* under the time: "Today  ·  #00000012" */
    char last_number[WT_TICKET_NO_LEN + 1]; /* "" when there are no tickets */
} H;

/* What is shown, in order: the buttons, and the counters. */
typedef struct {
    const item *items; /* every one there can be */
    int nitems, nusual;
    HWND *wnds;
    const wchar_t *reg; /* where it is saved */
    wt_tile t[NTILES];
    size_t n;
    RECT slot[NTILES]; /* the place of each one shown */
} group;
static group g_groups[2] = {
    {.items = k_tiles, .nitems = NTILES, .nusual = NUSUAL, .wnds = H.buttons, .reg = L"HomeButtons"},
    {.items = k_counters, .nitems = NCOUNTERS, .nusual = NCOUNTERS, .wnds = H.counters, .reg = L"HomeCounters"},
};
#define TILES (&g_groups[0])
#define COUNTERS (&g_groups[1])

/* 96-DPI sizes */
enum {
    TILE_W = 190, TILE_H = 104, TILE_MIN_W = 124, TILE_MIN_H = 44, COLS = 3, GAP = 14, MARGIN = 14,
    HELLO_H = 58,                    /* the greeting line */
    COUNTER_H = 84, COUNTERS_MAX = 900, COUNTER_MAX_W = 320,
    SPARE = 110,                     /* under the buttons, for the shop name */
    CORNER = 10, CROSS = 30,         /* the remove cross, while customising */
    PANEL_W = 360 /* narrowest at the right */, PANEL_MIN_W = 280, GRIP = 7, PANEL_HEAD = 38, ROW_H = 58, TICK_W = 40, ALL_H = 40,
};
enum { ID_COUNTER = 0x7F20, ID_ROW = 0x7E00, ID_TICK = 0x7E40, ID_ALL = 0x7F50, ID_DOCK = 0x7F51,
       ID_ADD = 0x7F52, ID_DONE = 0x7F53, ID_RESET = 0x7F54 };

/* ---------------------------------------------------- what is shown */

static void item_names(const group *g, const char *names[NTILES])
{
    for (int i = 0; i < g->nitems; i++)
        names[i] = g->items[i].name;
}

static void group_usual(group *g)
{
    g->n = (size_t)g->nusual;
    for (int i = 0; i < g->nusual; i++)
        g->t[i] = (wt_tile){i, WT_TILE_USUAL};
}

static void group_load(group *g)
{
    const char *names[NTILES];
    wchar_t buf[1024];
    DWORD size = sizeof buf;
    group_usual(g);
    if (RegGetValueW(HKEY_CURRENT_USER, REG_KEY, g->reg, RRF_RT_REG_SZ, NULL, buf, &size) != ERROR_SUCCESS)
        return;
    item_names(g, names);
    char *s = ui_utf8(buf);
    wt_tile t[NTILES];
    size_t n = wt_tiles_parse(s, names, (size_t)g->nitems, t);
    if (n || !s[0]) { /* "" is none at all, by choice */
        memcpy(g->t, t, sizeof t);
        g->n = n;
    }
    free(s);
}

static void group_save(const group *g)
{
    const char *names[NTILES];
    char text[1024];
    HKEY k;
    item_names(g, names);
    bool usual = g->n == (size_t)g->nusual;
    for (size_t i = 0; i < g->n && usual; i++)
        usual = g->t[i].kind == (int)i && g->t[i].colour == WT_TILE_USUAL;
    if (!wt_tiles_format(g->t, g->n, names, text, sizeof text) ||
        RegCreateKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) != ERROR_SUCCESS)
        return;
    if (usual) {
        RegDeleteValueW(k, g->reg);
    } else {
        wchar_t *w = ui_wide(text);
        RegSetValueExW(k, g->reg, 0, REG_SZ, (const BYTE *)w, (DWORD)((wcslen(w) + 1) * sizeof *w));
        free(w);
    }
    RegCloseKey(k);
}

/* The group a button belongs to and its place there; NULL when it's neither
 * one of the large buttons nor a counter, or isn't shown. */
static group *find_shown(HWND w, size_t *at)
{
    for (size_t j = 0; w && j < WT_ARRAY_LEN(g_groups); j++)
        for (size_t i = 0; i < g_groups[j].n; i++)
            if (g_groups[j].wnds[g_groups[j].t[i].kind] == w) {
                *at = i;
                return &g_groups[j];
            }
    return NULL;
}

static COLORREF shown_colour(const group *g, size_t at)
{
    uint32_t c = g->t[at].colour;
    return c == WT_TILE_USUAL ? g->items[g->t[at].kind].colour
                              : RGB((c >> 16) & 255, (c >> 8) & 255, c & 255);
}

/* --------------------------------------------------------------- counters */

static HFONT make_font(int pt, int weight)
{
    LOGFONTW lf = {0};
    lf.lfHeight = -ui_scale(H.wnd, pt);
    lf.lfWeight = weight;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcscpy(lf.lfFaceName, trw(L"Segoe UI"));
    return CreateFontIndirectW(&lf);
}

static void free_fonts(void)
{
    HFONT *all[] = {&H.f_hello, &H.f_date, &H.f_label, &H.f_big, &H.f_small, &H.f_row, &H.f_head, &H.f_tick};
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) {
        if (*all[i])
            DeleteObject(*all[i]);
        *all[i] = NULL;
    }
}

static void make_fonts(void)
{
    free_fonts();
    H.f_hello = make_font(28, FW_SEMIBOLD);
    H.f_date = make_font(16, FW_NORMAL);
    H.f_label = make_font(14, FW_NORMAL);
    H.f_big = make_font(34, FW_SEMIBOLD);
    H.f_small = make_font(13, FW_NORMAL);
    H.f_row = make_font(15, FW_SEMIBOLD);
    H.f_head = make_font(17, FW_SEMIBOLD);
    LOGFONTW lf = {0};
    lf.lfHeight = -ui_scale(H.wnd, 20);
    lf.lfWeight = FW_BOLD;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcscpy(lf.lfFaceName, L"Segoe UI Symbol");
    H.f_tick = CreateFontIndirectW(&lf);
}

/* The counters' values (worked out in core, shared with the network view) */
static void gather(void)
{
    const wt_db *db = &g_app.snap;
    wt_date today = wt_date_today();
    wt_ticket_counts tc;
    wt_ticket_counts_get(db, g_app.dir, today, &tc);
    const wt_ticket *last = tc.last;
    swprintf(H.values[0], 24, L"%d", tc.in_progress);
    swprintf(H.values[1], 24, L"%d", tc.booked_today);
    swprintf(H.values[2], 24, L"%d", tc.completed_today);

    H.last_sub[0] = 0;
    H.last_number[0] = 0;
    if (!last) {
        wcscpy(H.values[3], L"\x2014");
        return;
    }
    WT_SET(H.last_number, last->number);
    char day[24], tm[6] = "";
    if (wt_date_compare(last->received, today) == 0)
        snprintf(day, sizeof day, "%s", TR("Today"));
    else if (wt_date_compare(last->received, wt_date_add_days(today, -1)) == 0)
        snprintf(day, sizeof day, "%s", TR("Yesterday"));
    else
        wt_date_format_short(last->received, db->settings.date_order, day);
    if (last->received_time >= 0)
        wt_time_format(last->received_time, tm);
    wchar_t *wday = ui_wide(day), *wtm = ui_wide(tm);
    if (tm[0]) {
        swprintf(H.values[3], 24, L"%ls", wtm);
        swprintf(H.last_sub, 48, L"%ls  \x00B7  #%hs", wday, last->number);
    } else { /* booked with no time: the day in its place */
        swprintf(H.values[3], 24, L"%ls", wday);
        swprintf(H.last_sub, 48, L"#%hs", last->number);
    }
    free(wday);
    free(wtm);
}

static COLORREF blend(COLORREF a, COLORREF b, int pct_b)
{
    return RGB((GetRValue(a) * (100 - pct_b) + GetRValue(b) * pct_b) / 100,
               (GetGValue(a) * (100 - pct_b) + GetGValue(b) * pct_b) / 100,
               (GetBValue(a) * (100 - pct_b) + GetBValue(b) * pct_b) / 100);
}

static void put_text(HDC dc, HFONT f, COLORREF c, const wchar_t *s, RECT r, UINT how)
{
    SelectObject(dc, f);
    SetTextColor(dc, c);
    DrawTextW(dc, s, -1, &r, how | DT_NOPREFIX | DT_SINGLELINE);
}

/* Wake again just after the clock turns to the next minute. */
static void next_minute(void)
{
    SYSTEMTIME now;
    GetLocalTime(&now);
    UINT ms = (UINT)((60 - now.wSecond) * 1000 - now.wMilliseconds + 100);
    SetTimer(H.wnd, 1, ms, NULL);
}

/* "Good evening" and today's date, above the counters */
static void draw_hello(HDC dc, const RECT *rc)
{
    SYSTEMTIME now;
    GetLocalTime(&now);
    const char *name = g_app.snap.settings.shop_name;
    char line[200];
    snprintf(line, sizeof line,
             now.wHour < 12 ? TR("Good morning, %s") : now.wHour < 18 ? TR("Good afternoon, %s") : TR("Good evening, %s"),
             name[0] ? name : "Bookr");
    wchar_t *hello = ui_wide(line);
    int m = ui_scale(H.wnd, MARGIN);
    RECT r = {m, m, H.right > m ? H.right : rc->right - m, ui_scale(H.wnd, MARGIN + HELLO_H) - ui_scale(H.wnd, 8)};
    SetBkMode(dc, TRANSPARENT);
    HFONT old = SelectObject(dc, H.f_hello);
    if (H.editing) { /* what to do, beside Reset and Done */
        const wchar_t *how = trw(L"Drag a button or counter to move it. Click it to change its colour or remove it.");
        r.right -= ui_scale(H.wnd, 2 * 104 + 24);
        RECT calc = r;
        SelectObject(dc, H.f_date);
        SetTextColor(dc, theme_colour(TC_TEXT));
        DrawTextW(dc, how, -1, &calc, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
        if (calc.bottom < r.bottom)
            r.top += (r.bottom - calc.bottom) / 2;
        DrawTextW(dc, how, -1, &r, DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, old);
        free(hello);
        return;
    }
    put_text(dc, H.f_hello, theme_colour(TC_TEXT), hello, r, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    free(hello);
    wchar_t date[120] = L"", clock[40];
    GetDateFormatW(LOCALE_USER_DEFAULT, DATE_LONGDATE, NULL, NULL, date, 80);
    if (GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, NULL, NULL, clock, 40)) {
        size_t n = wcslen(date);
        swprintf(date + n, 120 - n, L"%ls%ls", n ? L"  \x00B7  " : L"", clock);
    }
    if (date[0])
        put_text(dc, H.f_date, theme_colour(TC_DIM), date, r, DT_RIGHT | DT_VCENTER);
    SelectObject(dc, old);
}

/* ---- drawing off screen, with smooth rounded corners ---- */

typedef struct {
    HDC dc, to;
    HBITMAP bmp, old_bmp;
    HFONT old_font;
    uint32_t *px; /* 0xRRGGBB, top row first */
    RECT at, box; /* its place in to; 0, 0, w, h */
} canvas;

static bool canvas_open(canvas *c, const DRAWITEMSTRUCT *di)
{
    memset(c, 0, sizeof *c);
    c->to = di->hDC;
    c->at = di->rcItem;
    c->box = (RECT){0, 0, c->at.right - c->at.left, c->at.bottom - c->at.top};
    if (c->box.right <= 0 || c->box.bottom <= 0)
        return false;
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = c->box.right;
    bi.bmiHeader.biHeight = -c->box.bottom;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    c->dc = CreateCompatibleDC(c->to);
    c->bmp = CreateDIBSection(c->to, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!c->dc || !c->bmp) {
        if (c->bmp)
            DeleteObject(c->bmp);
        if (c->dc)
            DeleteDC(c->dc);
        return false;
    }
    c->px = bits;
    c->old_bmp = SelectObject(c->dc, c->bmp);
    c->old_font = SelectObject(c->dc, H.f_label);
    SetBkMode(c->dc, TRANSPARENT);
    FillRect(c->dc, &c->box, theme_brush(TC_PANEL));
    return true;
}

static void canvas_close(canvas *c)
{
    BitBlt(c->to, c->at.left, c->at.top, c->box.right, c->box.bottom, c->dc, 0, 0, SRCCOPY);
    SelectObject(c->dc, c->old_font);
    SelectObject(c->dc, c->old_bmp);
    DeleteObject(c->bmp);
    DeleteDC(c->dc);
}

static uint32_t mix(uint32_t under, COLORREF over, double cover)
{
    double r = (under >> 16) & 255, g = (under >> 8) & 255, b = under & 255;
    r += (GetRValue(over) - r) * cover;
    g += (GetGValue(over) - g) * cover;
    b += (GetBValue(over) - b) * cover;
    return (uint32_t)(r + 0.5) << 16 | (uint32_t)(g + 0.5) << 8 | (uint32_t)(b + 0.5);
}

static double unit(double v)
{
    return v < 0 ? 0 : v > 1 ? 1 : v;
}

/* A filled box with round corners and an edge line of the given thickness
 * inside it. Each pixel is covered by how far it is inside the shape. */
static void round_box(canvas *c, RECT r, int radius, COLORREF fill, COLORREF edge, int line)
{
    double hw = (r.right - r.left) / 2.0, hh = (r.bottom - r.top) / 2.0, rad = radius;
    double cx = r.left + hw, cy = r.top + hh;
    rad = rad > hw ? hw : rad;
    rad = rad > hh ? hh : rad;
    GdiFlush();
    for (int y = r.top < 0 ? 0 : r.top; y < r.bottom && y < c->box.bottom; y++) {
        uint32_t *p = c->px + (size_t)y * (size_t)c->box.right;
        double dy = fabs(y + 0.5 - cy) - (hh - rad);
        for (int x = r.left < 0 ? 0 : r.left; x < r.right && x < c->box.right; x++) {
            double dx = fabs(x + 0.5 - cx) - (hw - rad);
            double in = dx > 0 && dy > 0 ? rad - sqrt(dx * dx + dy * dy) : rad - (dx > dy ? dx : dy);
            double outer = unit(in + 0.5), inner = unit(in - line + 0.5);
            if (outer > 0 && line)
                p[x] = mix(p[x], edge, outer);
            if (line ? inner > 0 : outer > 0)
                p[x] = mix(p[x], fill, line ? inner : outer);
        }
    }
}

/* What a button or counter of this colour is painted in: a tint of it that
 * suits the theme, so the theme's own text colour reads on any choice. */
static COLORREF card_fill(COLORREF colour, bool hot, bool pressed)
{
    COLORREF base = theme_dark() ? blend(theme_colour(TC_PANEL), theme_colour(TC_TEXT), 5) : theme_colour(TC_FIELD);
    return blend(base, colour, (theme_dark() ? 17 : 13) + (pressed ? 16 : hot ? 9 : 0));
}

static void draw_card(canvas *c, const DRAWITEMSTRUCT *di, COLORREF colour)
{
    bool pressed = di->itemState & ODS_SELECTED, hot = H.hot == di->hwndItem;
    bool focus = (di->itemState & ODS_FOCUS) && !(di->itemState & ODS_NOFOCUSRECT);
    COLORREF fill = card_fill(colour, hot, pressed);
    round_box(c, c->box, ui_scale(H.wnd, CORNER), fill, focus ? theme_colour(TC_TEXT) : blend(fill, colour, hot ? 70 : 32),
              focus ? ui_scale(H.wnd, 2) : ui_scale(H.wnd, 1));
}

/* While customising, a cross in the corner that removes it. */
static void draw_cross(canvas *c)
{
    if (!H.editing)
        return;
    int d = ui_scale(H.wnd, 20), in = ui_scale(H.wnd, 5);
    RECT r = {c->box.right - in - d, in, c->box.right - in, in + d};
    round_box(c, r, d / 2, theme_colour(TC_TEXT), 0, 0);
    HPEN pen = CreatePen(PS_SOLID, ui_scale(H.wnd, 2), theme_colour(TC_PANEL)), old = SelectObject(c->dc, pen);
    int a = ui_scale(H.wnd, 6);
    MoveToEx(c->dc, r.left + a, r.top + a, NULL);
    LineTo(c->dc, r.right - a, r.bottom - a);
    MoveToEx(c->dc, r.right - a - 1, r.top + a, NULL);
    LineTo(c->dc, r.left + a - 1, r.bottom - a);
    SelectObject(c->dc, old);
    DeleteObject(pen);
}

static void draw_counter(const DRAWITEMSTRUCT *di)
{
    int i = (int)(di->CtlID - ID_COUNTER);
    size_t at;
    canvas c;
    if (!find_shown(di->hwndItem, &at) || !canvas_open(&c, di))
        return;
    COLORREF colour = shown_colour(COUNTERS, at);
    int w = c.box.right, h = c.box.bottom;
    draw_card(&c, di, colour);
    RECT bar = {ui_scale(H.wnd, 9), ui_scale(H.wnd, 13), ui_scale(H.wnd, 13), h - ui_scale(H.wnd, 13)};
    round_box(&c, bar, ui_scale(H.wnd, 2), colour, 0, 0);

    COLORREF ink = theme_colour(TC_TEXT), dim = blend(theme_colour(TC_TEXT), theme_colour(TC_PANEL), 28);
    int pad = ui_scale(H.wnd, 22), end = w - ui_scale(H.wnd, 8);
    RECT lab = {pad, ui_scale(H.wnd, 8), H.editing ? w - ui_scale(H.wnd, CROSS) : end, ui_scale(H.wnd, 30)};
    put_text(c.dc, H.f_label, dim, trw(k_counters[i].text), lab, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    bool sub = i == 3 && H.last_sub[0];
    RECT big = {pad, ui_scale(H.wnd, 28), end, sub ? ui_scale(H.wnd, 64) : h - ui_scale(H.wnd, 6)};
    put_text(c.dc, H.f_big, ink, H.values[i], big, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    if (sub) {
        RECT s = {pad, ui_scale(H.wnd, 60), end, h - ui_scale(H.wnd, 4)};
        put_text(c.dc, H.f_small, dim, H.last_sub, s, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    }
    draw_cross(&c);
    canvas_close(&c);
}

/* "Last ticket booked at": open that ticket */
static void open_last(void)
{
    if (!H.last_number[0] || !wt_db_ticket(&g_app.snap, H.last_number))
        return;
    char number[WT_TICKET_NO_LEN + 1];
    WT_SET(number, H.last_number);
    if (dlg_ticket(g_app.main, number))
        PostMessageW(g_app.main, WM_COMMAND, IDM_REFRESH_STATUS, 0);
}


/* ------------------------------------------------------- latest tickets */

/* The newest tickets still in the shop, beside the buttons: click one to
 * open it, or its tick to mark the work complete. */

static void fill_rect(HDC dc, const RECT *r, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, r, b);
    DeleteObject(b);
}

static void frame_rect(HDC dc, const RECT *r, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c);
    FrameRect(dc, r, b);
    DeleteObject(b);
}

static COLORREF card_colour(int pct)
{
    return blend(theme_colour(TC_PANEL), theme_colour(TC_TEXT), pct);
}

static void gather_rows(void)
{
    const wt_db *db = &g_app.snap;
    const wt_ticket *pick[MAXROWS];
    int n = 0;
    /* keep the newest MAXROWS open tickets, newest first */
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (t->sale || t->closed)
            continue;
        int at = n;
        while (at > 0 && wt_ticket_booked_later(t, pick[at - 1]))
            at--;
        if (at >= MAXROWS)
            continue;
        if (n < MAXROWS)
            n++;
        for (int j = n - 1; j > at; j--)
            pick[j] = pick[j - 1];
        pick[at] = t;
    }
    H.nrows = n;
    for (int i = 0; i < n; i++)
        WT_SET(H.row_no[i], pick[i]->number);
}

static const wt_ticket *row_ticket(int i)
{
    return i < H.nrows ? wt_db_ticket(&g_app.snap, H.row_no[i]) : NULL;
}

static void draw_row(const DRAWITEMSTRUCT *di, int i)
{
    RECT r = di->rcItem;
    int w = r.right - r.left, h = r.bottom - r.top;
    HDC dc = CreateCompatibleDC(di->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(di->hDC, w, h);
    HBITMAP old_bmp = SelectObject(dc, bmp);
    HFONT old_font = SelectObject(dc, H.f_row);
    RECT box = {0, 0, w, h};
    bool pressed = di->itemState & ODS_SELECTED;
    fill_rect(dc, &box, card_colour(pressed ? 13 : 7));
    SetBkMode(dc, TRANSPARENT);

    const wt_ticket *t = row_ticket(i);
    if (t) {
        int pad = ui_scale(H.wnd, 14);
        /* the status, in a box at the right */
        const char *status = t->status[0] ? t->status : t->completed ? "Work complete" : "In progress";
        wchar_t *ws = ui_wide(TR(status));
        COLORREF pc = wt_ticket_stopped(t) ? theme_colour(TC_STOPPED)
                      : t->completed       ? theme_colour(TC_COMPLETED)
                                           : theme_colour(TC_PENDING);
        SelectObject(dc, H.f_small);
        RECT calc = {0, 0, 0, 0};
        DrawTextW(dc, ws, -1, &calc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        int pw = calc.right + ui_scale(H.wnd, 14), ph = ui_scale(H.wnd, 22);
        if (pw > w / 2)
            pw = w / 2;
        RECT pill = {w - pad - pw + ui_scale(H.wnd, 6), (h - ph) / 2, w - ui_scale(H.wnd, 8),
                     (h + ph) / 2};
        fill_rect(dc, &pill, blend(card_colour(7), pc, 35));
        put_text(dc, H.f_small, theme_colour(TC_TEXT), ws, pill,
                 DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
        free(ws);

        const wt_customer *c = wt_db_customer(&g_app.snap, t->customer_no);
        char line1[160], line2[120];
        snprintf(line1, sizeof line1, "#%s  %s", t->number, c ? c->name : TR("Walk-in"));
        if (t->manufacturer[0] || t->model[0])
            snprintf(line2, sizeof line2, "%s %s", t->manufacturer, t->model);
        else
            snprintf(line2, sizeof line2, "%s", t->description);
        wchar_t *w1 = ui_wide(line1), *w2 = ui_wide(line2);
        RECT l1 = {pad, h / 2 - ui_scale(H.wnd, 21), pill.left - ui_scale(H.wnd, 8), h / 2};
        put_text(dc, H.f_row, theme_colour(TC_TEXT), w1, l1, DT_LEFT | DT_BOTTOM | DT_END_ELLIPSIS);
        RECT l2 = {pad, h / 2 + ui_scale(H.wnd, 1), pill.left - ui_scale(H.wnd, 8),
                   h / 2 + ui_scale(H.wnd, 20)};
        put_text(dc, H.f_small, theme_colour(TC_DIM), w2, l2, DT_LEFT | DT_TOP | DT_END_ELLIPSIS);
        free(w1);
        free(w2);
        if (t->priority) { /* a red mark down the left edge */
            RECT p = {0, ui_scale(H.wnd, 8), ui_scale(H.wnd, 4), h - ui_scale(H.wnd, 8)};
            fill_rect(dc, &p, RED);
        }
    }
    if (di->itemState & ODS_FOCUS) {
        RECT f = box;
        InflateRect(&f, -ui_scale(H.wnd, 2), -ui_scale(H.wnd, 2));
        DrawFocusRect(dc, &f);
    }
    BitBlt(di->hDC, r.left, r.top, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old_font);
    SelectObject(dc, old_bmp);
    DeleteObject(bmp);
    DeleteDC(dc);
}

/* the tick beside a row: hollow until the work is complete, then green */
static void draw_tick(const DRAWITEMSTRUCT *di, int i)
{
    RECT r = di->rcItem;
    HDC dc = di->hDC;
    const wt_ticket *t = row_ticket(i);
    bool done = t && t->completed;
    bool pressed = di->itemState & ODS_SELECTED;
    COLORREF green = theme_colour(TC_COMPLETED);
    fill_rect(dc, &r, done ? green : card_colour(pressed ? 20 : 7));
    frame_rect(dc, &r, done ? green : card_colour(30));
    SetBkMode(dc, TRANSPARENT);
    HFONT old = SelectObject(dc, H.f_tick);
    put_text(dc, H.f_tick, done || pressed ? theme_colour(TC_TEXT) : theme_colour(TC_DIM),
             L"\x2713", r, DT_CENTER | DT_VCENTER);
    SelectObject(dc, old);
    if (di->itemState & ODS_FOCUS) {
        RECT f = r;
        InflateRect(&f, -ui_scale(H.wnd, 3), -ui_scale(H.wnd, 3));
        DrawFocusRect(dc, &f);
    }
}

static void draw_all(const DRAWITEMSTRUCT *di)
{
    RECT r = di->rcItem;
    fill_rect(di->hDC, &r, card_colour(di->itemState & ODS_SELECTED ? 13 : 4));
    SetBkMode(di->hDC, TRANSPARENT);
    wchar_t label[80];
    swprintf(label, 80, L"%ls  \x2192", trw(L"View all tickets"));
    HFONT old = SelectObject(di->hDC, H.f_row);
    put_text(di->hDC, H.f_row, theme_colour(TC_ACCENT), label, r, DT_CENTER | DT_VCENTER);
    SelectObject(di->hDC, old);
    if (di->itemState & ODS_FOCUS) {
        RECT f = r;
        InflateRect(&f, -ui_scale(H.wnd, 3), -ui_scale(H.wnd, 3));
        DrawFocusRect(di->hDC, &f);
    }
}

/* ---- the panel's window: moved by its title bar, sized by its edges ---- */

/* Where the user put it, in 96-DPI units: x from the home screen's left edge,
 * or from its right edge when it sits in the right half, so it keeps its
 * place when the window is resized. Until moved it stays at the right. */
static struct {
    bool on;
    int from_right, x, y, w, h;
} g_float;

static struct {
    int hit; /* HTCAPTION, HTLEFT ... while the mouse button is down, else 0 */
    POINT at;
    RECT start;
} g_drag;

static int unscale(int px)
{
    return MulDiv(px, 960, ui_scale(H.wnd, 960));
}

static void float_load(void)
{
    int v[6];
    DWORD size = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, REG_KEY, L"LatestPanel", RRF_RT_REG_BINARY, NULL, v, &size) !=
            ERROR_SUCCESS ||
        size != sizeof v)
        return;
    for (int i = 1; i < 6; i++)
        if (v[i] < 0 || v[i] > 20000)
            return;
    g_float.on = v[0] == 1;
    g_float.from_right = v[1] != 0;
    g_float.x = v[2];
    g_float.y = v[3];
    g_float.w = v[4];
    g_float.h = v[5];
}

static void float_save(void)
{
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) !=
        ERROR_SUCCESS)
        return;
    if (g_float.on) {
        int v[6] = {1, g_float.from_right, g_float.x, g_float.y, g_float.w, g_float.h};
        RegSetValueExW(k, L"LatestPanel", 0, REG_BINARY, (const BYTE *)v, sizeof v);
    } else {
        RegDeleteValueW(k, L"LatestPanel");
    }
    RegCloseKey(k);
}

static int pan_min_h(void)
{
    return ui_scale(H.wnd, PANEL_HEAD + 8 + ROW_H + 8 + ALL_H + 8);
}

static RECT pan_rect(void) /* in the home screen's coordinates */
{
    RECT r;
    GetWindowRect(H.pan, &r);
    MapWindowPoints(NULL, H.wnd, (POINT *)&r, 2);
    return r;
}

static int clamp(int v, int lo, int hi)
{
    return v > hi ? (hi < lo ? lo : hi) : v < lo ? lo : v;
}

/* the panel's own controls */
static void pan_layout(void)
{
    RECT rc;
    GetClientRect(H.pan, &rc);
    int in = ui_scale(H.wnd, 8), y = ui_scale(H.wnd, PANEL_HEAD) + in, ah = ui_scale(H.wnd, ALL_H);
    int rh = ui_scale(H.wnd, ROW_H), tw = ui_scale(H.wnd, TICK_W);
    int room = (rc.bottom - in - ah - in - y + in / 2) / (rh + in / 2);
    int shown = H.nrows < room ? H.nrows : room;
    for (int i = 0; i < MAXROWS; i++) {
        if (i < shown) {
            int ry = y + i * (rh + in / 2);
            MoveWindow(H.rows[i], in, ry, rc.right - 3 * in - tw, rh, TRUE);
            MoveWindow(H.ticks[i], rc.right - in - tw, ry + (rh - tw) / 2, tw, tw, TRUE);
        }
        ShowWindow(H.rows[i], i < shown ? SW_SHOWNA : SW_HIDE);
        ShowWindow(H.ticks[i], i < shown ? SW_SHOWNA : SW_HIDE);
    }
    MoveWindow(H.all, in, rc.bottom - in - ah, rc.right - 2 * in, ah, TRUE);
    ShowWindow(H.all, SW_SHOWNA);
    int d = ui_scale(H.wnd, 26), top = (ui_scale(H.wnd, PANEL_HEAD) - d) / 2;
    MoveWindow(H.dock, rc.right - in - d, top, d, d, TRUE);
    ShowWindow(H.dock, g_float.on ? SW_SHOWNA : SW_HIDE);
}

/* Put the panel where it belongs: where the user left it, kept inside the
 * window, or its usual place. */
static void pan_place(void)
{
    if (g_drag.hit) { /* being dragged: leave it in the user's hand */
        pan_layout();
        return;
    }
    RECT rc, r = H.panel;
    GetClientRect(H.wnd, &rc);
    if (g_float.on) {
        int w = clamp(ui_scale(H.wnd, g_float.w), ui_scale(H.wnd, PANEL_MIN_W), rc.right);
        int h = clamp(ui_scale(H.wnd, g_float.h), pan_min_h(), rc.bottom);
        int x = ui_scale(H.wnd, g_float.x);
        x = clamp(g_float.from_right ? rc.right - x - w : x, 0, rc.right - w);
        int y = clamp(ui_scale(H.wnd, g_float.y), 0, rc.bottom - h);
        r = (RECT){x, y, x + w, y + h};
    }
    if (IsRectEmpty(&r)) {
        ShowWindow(H.pan, SW_HIDE);
        return;
    }
    SetWindowPos(H.pan, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    pan_layout();
}

static void pan_dock(void)
{
    g_float.on = false;
    float_save();
    pan_place();
    InvalidateRect(H.pan, NULL, FALSE);
}

static int pan_hit(int x, int y)
{
    RECT rc;
    GetClientRect(H.pan, &rc);
    int g = ui_scale(H.wnd, GRIP), corner = 2 * g;
    bool l = x < g, r = x >= rc.right - g, t = y < g, b = y >= rc.bottom - g;
    if (l || r || t || b) { /* near a corner counts as the corner */
        l = x < corner, r = x >= rc.right - corner, t = y < corner, b = y >= rc.bottom - corner;
        return t && l ? HTTOPLEFT : t && r ? HTTOPRIGHT : b && l ? HTBOTTOMLEFT : b && r ? HTBOTTOMRIGHT
               : l ? HTLEFT : r ? HTRIGHT : t ? HTTOP : HTBOTTOM;
    }
    return y < ui_scale(H.wnd, PANEL_HEAD) ? HTCAPTION : HTCLIENT;
}

static void pan_drag(POINT p) /* the mouse, on the screen */
{
    RECT rc, r = g_drag.start;
    GetClientRect(H.wnd, &rc);
    int dx = p.x - g_drag.at.x, dy = p.y - g_drag.at.y, hit = g_drag.hit;
    int mw = ui_scale(H.wnd, PANEL_MIN_W), mh = pan_min_h();
    if (hit == HTCAPTION) {
        int w = r.right - r.left, h = r.bottom - r.top;
        r.left = clamp(r.left + dx, 0, rc.right - w);
        r.top = clamp(r.top + dy, 0, rc.bottom - h);
        r.right = r.left + w;
        r.bottom = r.top + h;
    }
    if (hit == HTLEFT || hit == HTTOPLEFT || hit == HTBOTTOMLEFT)
        r.left = clamp(r.left + dx, 0, r.right - mw);
    if (hit == HTRIGHT || hit == HTTOPRIGHT || hit == HTBOTTOMRIGHT)
        r.right = clamp(r.right + dx, r.left + mw, rc.right);
    if (hit == HTTOP || hit == HTTOPLEFT || hit == HTTOPRIGHT)
        r.top = clamp(r.top + dy, 0, r.bottom - mh);
    if (hit == HTBOTTOM || hit == HTBOTTOMLEFT || hit == HTBOTTOMRIGHT)
        r.bottom = clamp(r.bottom + dy, r.top + mh, rc.bottom);
    RECT now = pan_rect();
    if (EqualRect(&now, &r))
        return;
    g_float.on = true;
    MoveWindow(H.pan, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    UpdateWindow(H.pan);
    UpdateWindow(H.wnd);
}

/* The mouse button is up: remember the place. */
static void pan_drop(void)
{
    int hit = g_drag.hit;
    g_drag.hit = 0;
    if (!hit || !g_float.on)
        return;
    RECT rc, r = pan_rect();
    GetClientRect(H.wnd, &rc);
    int near_by = ui_scale(H.wnd, 14);
    if (hit == HTCAPTION && !IsRectEmpty(&H.panel) && abs(r.left - H.panel.left) < near_by &&
        abs(r.top - H.panel.top) < near_by && r.right - r.left == H.panel.right - H.panel.left &&
        r.bottom - r.top == H.panel.bottom - H.panel.top) { /* back where it was */
        pan_dock();
        return;
    }
    g_float.from_right = r.left + r.right > rc.right;
    g_float.x = unscale(g_float.from_right ? rc.right - r.right : r.left);
    g_float.y = unscale(r.top);
    g_float.w = unscale(r.right - r.left);
    g_float.h = unscale(r.bottom - r.top);
    float_save();
    pan_layout();
    InvalidateRect(H.pan, NULL, FALSE);
}

static void pan_paint(void)
{
    PAINTSTRUCT ps;
    HDC wdc = BeginPaint(H.pan, &ps);
    RECT rc;
    GetClientRect(H.pan, &rc);
    HDC dc = CreateCompatibleDC(wdc);
    HBITMAP bmp = CreateCompatibleBitmap(wdc, rc.right, rc.bottom);
    HBITMAP old_bmp = SelectObject(dc, bmp);
    HFONT old = SelectObject(dc, H.f_head);
    fill_rect(dc, &rc, card_colour(4));

    /* the title bar */
    RECT bar = {0, 0, rc.right, ui_scale(H.wnd, PANEL_HEAD)};
    fill_rect(dc, &bar, card_colour(g_drag.hit == HTCAPTION ? 17 : 11));
    RECT line = {0, bar.bottom - ui_scale(H.wnd, 2), rc.right, bar.bottom};
    fill_rect(dc, &line, BLUE);
    int dot = ui_scale(H.wnd, 2), step = ui_scale(H.wnd, 5); /* six dots: it can be dragged */
    int gx = ui_scale(H.wnd, 14), gy = (line.top - 2 * step - dot) / 2;
    for (int i = 0; i < 6; i++) {
        RECT d = {gx + (i % 2) * step, gy + (i / 2) * step, 0, 0};
        d.right = d.left + dot;
        d.bottom = d.top + dot;
        fill_rect(dc, &d, theme_colour(TC_DIM));
    }
    SetBkMode(dc, TRANSPARENT);
    RECT head = {gx + 2 * step + ui_scale(H.wnd, 8), 0, rc.right - ui_scale(H.wnd, 40), line.top};
    put_text(dc, H.f_head, theme_colour(TC_TEXT), trw(L"Latest tickets"), head,
             DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    if (!H.nrows) {
        RECT none = {gx, bar.bottom, rc.right - gx, bar.bottom + ui_scale(H.wnd, 46)};
        put_text(dc, H.f_small, theme_colour(TC_DIM), trw(L"No open tickets."), none,
                 DT_LEFT | DT_VCENTER);
    }
    frame_rect(dc, &rc, card_colour(g_float.on ? 28 : 14));
    BitBlt(wdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    SelectObject(dc, old_bmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(H.pan, &ps);
}

/* the button that puts the panel back at the right */
static void draw_dock(const DRAWITEMSTRUCT *di)
{
    RECT r = di->rcItem;
    fill_rect(di->hDC, &r, card_colour(di->itemState & ODS_SELECTED ? 26 : 11));
    SetBkMode(di->hDC, TRANSPARENT);
    HFONT old = SelectObject(di->hDC, H.f_tick);
    put_text(di->hDC, H.f_tick, theme_colour(TC_DIM), L"\x21E5", r, DT_CENTER | DT_VCENTER);
    SelectObject(di->hDC, old);
    if (di->itemState & ODS_FOCUS)
        DrawFocusRect(di->hDC, &r);
}

static LRESULT CALLBACK pan_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_SIZE:
        if (H.pan) {
            pan_layout();
            RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        pan_paint();
        return 0;
    case WM_SETCURSOR:
        if ((HWND)wp == hwnd) {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(hwnd, &p);
            int hit = g_drag.hit ? g_drag.hit : pan_hit(p.x, p.y);
            LPCWSTR c = hit == HTCAPTION                               ? IDC_SIZEALL
                        : hit == HTLEFT || hit == HTRIGHT              ? IDC_SIZEWE
                        : hit == HTTOP || hit == HTBOTTOM              ? IDC_SIZENS
                        : hit == HTTOPLEFT || hit == HTBOTTOMRIGHT     ? IDC_SIZENWSE
                        : hit == HTTOPRIGHT || hit == HTBOTTOMLEFT     ? IDC_SIZENESW
                                                                       : IDC_ARROW;
            SetCursor(LoadCursorW(NULL, c));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN: {
        int hit = pan_hit((short)LOWORD(lp), (short)HIWORD(lp));
        if (hit == HTCLIENT)
            return 0;
        g_drag.hit = hit;
        g_drag.at = (POINT){(short)LOWORD(lp), (short)HIWORD(lp)};
        ClientToScreen(hwnd, &g_drag.at);
        g_drag.start = pan_rect();
        SetCapture(hwnd);
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (g_drag.hit) {
            POINT p = {(short)LOWORD(lp), (short)HIWORD(lp)};
            ClientToScreen(hwnd, &p);
            pan_drag(p);
        }
        return 0;
    case WM_LBUTTONUP:
        if (g_drag.hit)
            ReleaseCapture(); /* WM_CAPTURECHANGED does the rest */
        return 0;
    case WM_CAPTURECHANGED:
        pan_drop();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_LBUTTONDBLCLK:
        if (pan_hit((short)LOWORD(lp), (short)HIWORD(lp)) == HTCAPTION)
            pan_dock();
        return 0;
    case WM_DRAWITEM:
    case WM_COMMAND:
        return SendMessageW(H.wnd, msg, wp, lp);
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* The tick: mark the work complete, after asking. */
static void complete_row(int i)
{
    const wt_ticket *shown = row_ticket(i);
    if (!shown || shown->completed)
        return;
    char number[WT_TICKET_NO_LEN + 1];
    WT_SET(number, shown->number);
    if (ui_msg(g_app.main, MB_YESNO | MB_ICONQUESTION, TR("Mark ticket %s as work complete?"),
               number) != IDYES)
        return;
    wt_db db;
    if (!app_begin(&db))
        return;
    wt_ticket *t = wt_db_ticket(&db, number);
    if (!t) {
        app_abort(&db);
        ui_msg(g_app.main, MB_ICONWARNING, TR("Ticket %s is no longer there."), number);
        return;
    }
    t->completed = true;
    WT_SET(t->status, "Work complete");
    if (app_commit(&db))
        PostMessageW(g_app.main, WM_COMMAND, IDM_REFRESH_STATUS, 0);
}

static void open_row(int i)
{
    if (!row_ticket(i))
        return;
    char number[WT_TICKET_NO_LEN + 1];
    WT_SET(number, H.row_no[i]);
    if (dlg_ticket(g_app.main, number))
        PostMessageW(g_app.main, WM_COMMAND, IDM_REFRESH_STATUS, 0);
}

/* A label of up to two lines in r, in smaller letters where one of a
 * language's words would not fit. how: DT_BOTTOM or DT_VCENTER. */
static void draw_label(HDC dc, const wchar_t *text, RECT r, UINT how)
{
    HFONT old = SelectObject(dc, H.tile_font), small = NULL;
    SetTextColor(dc, theme_colour(TC_TEXT));
    int room = r.right - r.left, height = r.bottom - r.top;
    if (room <= 0 || height <= 0)
        return;
    RECT calc = {0, 0, room, 0};
    for (int pct = 100;; pct -= 8) {
        calc = (RECT){0, 0, room, 0};
        DrawTextW(dc, text, -1, &calc, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
        if ((calc.right <= room && calc.bottom <= height) || pct < 68)
            break;
        LOGFONTW lf;
        GetObjectW(H.tile_font, sizeof lf, &lf);
        lf.lfHeight = MulDiv(lf.lfHeight, pct - 8, 100);
        HFONT next = CreateFontIndirectW(&lf);
        SelectObject(dc, next);
        if (small)
            DeleteObject(small);
        small = next;
    }
    int th = calc.bottom < height ? calc.bottom : height;
    r.top = how == DT_BOTTOM ? r.bottom - th : r.top + (height - th) / 2;
    r.bottom = r.top + th;
    DrawTextW(dc, text, -1, &r, DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, old);
    if (small)
        DeleteObject(small);
}

/* One large button: its icon on a square of its colour, and its name under
 * it, or beside it when there isn't the height. */
static void draw_tile(const DRAWITEMSTRUCT *di)
{
    size_t at;
    canvas c;
    if (!find_shown(di->hwndItem, &at) || !canvas_open(&c, di))
        return;
    const item *t = &k_tiles[TILES->t[at].kind];
    COLORREF colour = shown_colour(TILES, at);
    int w = c.box.right, h = c.box.bottom, pad = ui_scale(H.wnd, 14);
    bool low = h < ui_scale(H.wnd, 92);
    draw_card(&c, di, colour);

    int d = ui_scale(H.wnd, 38);
    if (low) {
        pad = ui_scale(H.wnd, 10);
        if (d > h - pad)
            d = h - pad;
    }
    RECT badge = {pad, low ? (h - d) / 2 : pad, pad + d, (low ? (h - d) / 2 : pad) + d};
    round_box(&c, badge, ui_scale(H.wnd, 9), colour, 0, 0);
    int size = d * 58 / 100;
    HBITMAP icon = toolbar_icon(t->id, size, theme_text_on(colour));
    if (icon) {
        HDC src = CreateCompatibleDC(c.dc);
        HBITMAP old = SelectObject(src, icon);
        BLENDFUNCTION how = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        GdiAlphaBlend(c.dc, badge.left + (d - size) / 2, badge.top + (d - size) / 2, size, size, src, 0, 0, size,
                      size, how);
        SelectObject(src, old);
        DeleteDC(src);
        DeleteObject(icon);
    }
    RECT text = {pad, badge.bottom + ui_scale(H.wnd, 4), w - ui_scale(H.wnd, 8), h - ui_scale(H.wnd, 10)};
    if (low)
        text = (RECT){badge.right + ui_scale(H.wnd, 10), ui_scale(H.wnd, 2),
                      w - ui_scale(H.wnd, H.editing ? CROSS : 6), h - ui_scale(H.wnd, 2)};
    draw_label(c.dc, trw(t->text), text, low ? DT_VCENTER : DT_BOTTOM);
    draw_cross(&c);
    canvas_close(&c);
}

/* The buttons shown while customising: Add a button, Done and Reset. */
static void draw_edit_button(const DRAWITEMSTRUCT *di)
{
    canvas c;
    if (!canvas_open(&c, di))
        return;
    bool strong = di->CtlID == ID_DONE, lit = H.hot == di->hwndItem || (di->itemState & ODS_SELECTED);
    bool focus = di->itemState & ODS_FOCUS;
    COLORREF panel = theme_colour(TC_PANEL), text = theme_colour(TC_TEXT);
    COLORREF fill = strong ? blend(BLUE, text, lit ? 15 : 0) : blend(panel, text, lit ? 12 : di->CtlID == ID_ADD ? 0 : 6);
    round_box(&c, c.box, ui_scale(H.wnd, di->CtlID == ID_ADD ? CORNER : 6), fill,
              focus ? text : strong ? fill : blend(panel, text, 45), ui_scale(H.wnd, focus ? 2 : 1));
    wchar_t label[64];
    GetWindowTextW(di->hwndItem, label, 64);
    RECT r = c.box;
    if (di->CtlID == ID_ADD && r.bottom >= ui_scale(H.wnd, 76)) {
        RECT plus = {0, 0, r.right, r.bottom * 62 / 100};
        put_text(c.dc, H.f_big, text, L"+", plus, DT_CENTER | DT_VCENTER);
        r.top = r.bottom * 52 / 100;
    }
    put_text(c.dc, H.f_row, strong ? theme_text_on(fill) : text, label, r, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
    canvas_close(&c);
}

/* ---- customising: dragged, recoloured, added and removed ---- */

static struct {
    HWND wnd;       /* the button held down, or NULL */
    POINT grab, at; /* where on it, and the mouse when it was pressed */
    bool moved;
    wt_tile before[NTILES]; /* the order then, for Esc */
} g_held;
static DWORD g_removed; /* when a cross was last pressed */

static void layout(void);

static void redraw(void)
{
    RedrawWindow(H.wnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

/* Show what is shown, and make Tab and the arrow keys follow its order. */
static void show_items(void)
{
    HWND after = HWND_TOP;
    for (size_t j = 0; j < WT_ARRAY_LEN(g_groups); j++) {
        group *g = &g_groups[j];
        for (int k = 0; k < g->nitems; k++) {
            int at = wt_tiles_find(g->t, g->n, k);
            LONG_PTR style = GetWindowLongPtrW(g->wnds[k], GWL_STYLE) & ~(LONG_PTR)WS_GROUP;
            SetWindowLongPtrW(g->wnds[k], GWL_STYLE, at == 0 ? style | WS_GROUP : style);
            if (at < 0)
                ShowWindow(g->wnds[k], SW_HIDE);
        }
        for (size_t i = 0; i < g->n; i++) {
            SetWindowPos(g->wnds[g->t[i].kind], after, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            after = g->wnds[g->t[i].kind];
        }
    }
    bool more = TILES->n < NTILES || COUNTERS->n < NCOUNTERS;
    HWND own[] = {H.add, H.done, H.reset};
    for (size_t i = 0; i < WT_ARRAY_LEN(own); i++) {
        SetWindowPos(own[i], after, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE |
                         (H.editing && (own[i] != H.add || more) ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
        after = own[i];
    }
}

static void focus_first(void)
{
    HWND w = TILES->n      ? H.buttons[TILES->t[0].kind]
             : COUNTERS->n ? H.counters[COUNTERS->t[0].kind]
             : H.editing   ? H.add
             : IsWindowVisible(H.all) ? H.all
                           : NULL;
    if (w)
        SetFocus(w);
}

static void changed(group *g)
{
    HWND f = GetFocus();
    bool inside = f && IsChild(H.wnd, f);
    group_save(g);
    show_items();
    layout();
    redraw();
    if (inside && !IsWindowVisible(f))
        focus_first();
}

/* Let go of a button being dragged, back where it came from. */
static bool drag_undo(void)
{
    size_t at;
    group *g = find_shown(g_held.wnd, &at);
    if (!g)
        return false;
    memcpy(g->t, g_held.before, g->n * sizeof g->t[0]);
    g_held.moved = false;
    g_held.wnd = NULL;
    ReleaseCapture();
    layout();
    redraw();
    return true;
}

static void set_editing(bool on)
{
    drag_undo();
    H.editing = on;
    CheckMenuItem(GetMenu(g_app.main), IDM_HOME_CUSTOMISE, MF_BYCOMMAND | (on ? MF_CHECKED : 0));
    HWND f = GetFocus();
    show_items();
    layout();
    redraw();
    if (!f || f == H.wnd || (IsChild(H.wnd, f) && !IsWindowVisible(f)))
        focus_first();
}

void home_customise(void)
{
    if (H.wnd)
        set_editing(!H.editing);
}

static void reset_all(void)
{
    if (ui_msg(g_app.main, MB_YESNO | MB_ICONQUESTION,
               TR("Put the home screen's buttons and counters back to how they were at first?")) != IDYES)
        return;
    group_usual(TILES);
    group_save(TILES);
    group_usual(COUNTERS);
    changed(COUNTERS);
}

static void remove_item(group *g, size_t at)
{
    wt_tiles_remove(g->t, &g->n, at);
    changed(g);
}

/* A small square of a colour, for a menu. */
static HBITMAP swatch(COLORREF colour)
{
    int size = ui_scale(H.wnd, 16);
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = size;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void *bits = NULL;
    HBITMAP b = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (b)
        for (int i = 0; i < size * size; i++)
            ((uint32_t *)bits)[i] = 0xFF000000u | mix(0, colour, 1);
    return b;
}

static void menu_swatch(HMENU m, UINT id, HBITMAP b)
{
    MENUITEMINFOW mi = {0};
    mi.cbSize = sizeof mi;
    mi.fMask = MIIM_BITMAP;
    mi.hbmpItem = b;
    SetMenuItemInfoW(m, id, FALSE, &mi);
}

static uint32_t to_saved(COLORREF c)
{
    return mix(0, c, 1);
}

static void other_colour(group *g, size_t at)
{
    static COLORREF mixed[16]; /* the window's own "custom colours", while Bookr is open */
    static bool ready;
    for (int i = 0; i < 16 && !ready; i++)
        mixed[i] = RGB(255, 255, 255);
    ready = true;
    int kind = g->t[at].kind;
    CHOOSECOLORW cc = {0};
    cc.lStructSize = sizeof cc;
    cc.hwndOwner = g_app.main;
    cc.rgbResult = shown_colour(g, at);
    cc.lpCustColors = mixed;
    cc.Flags = CC_RGBINIT | CC_FULLOPEN | CC_ANYCOLOR;
    theme_suspend(true); /* Windows' own colour window keeps its look */
    BOOL ok = ChooseColorW(&cc);
    theme_suspend(false);
    int now = wt_tiles_find(g->t, g->n, kind);
    if (ok && now >= 0) {
        g->t[now].colour = to_saved(cc.rgbResult);
        changed(g);
    }
}

enum { CMD_OTHER = 1, CMD_USUAL, CMD_EARLIER, CMD_LATER, CMD_REMOVE, CMD_CUSTOMISE, CMD_COLOUR = 100, CMD_ADD = 200,
       CMD_ADD_COUNTER = 300 };

static int pop_up(HMENU m, POINT p)
{
    int id = (int)TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y, H.wnd, NULL);
    DestroyMenu(m);
    return id;
}

/* The buttons and counters not shown, to add one. */
static HMENU add_menu(void)
{
    HMENU m = CreatePopupMenu();
    bool any = false;
    for (int k = 0; k < NTILES; k++)
        if (wt_tiles_find(TILES->t, TILES->n, k) < 0) {
            AppendMenuW(m, MF_STRING, (UINT_PTR)(CMD_ADD + k), trw(k_tiles[k].text));
            any = true;
        }
    for (int k = 0; k < NCOUNTERS; k++)
        if (wt_tiles_find(COUNTERS->t, COUNTERS->n, k) < 0) {
            if (any)
                AppendMenuW(m, MF_SEPARATOR, 0, NULL);
            any = false;
            AppendMenuW(m, MF_STRING, (UINT_PTR)(CMD_ADD_COUNTER + k), trw(k_counters[k].text));
        }
    return m;
}

static void add_item(int id)
{
    group *g = id >= CMD_ADD_COUNTER ? COUNTERS : TILES;
    int kind = id - (g == COUNTERS ? CMD_ADD_COUNTER : CMD_ADD);
    if (id < CMD_ADD || kind >= g->nitems || wt_tiles_find(g->t, g->n, kind) >= 0)
        return;
    g->t[g->n++] = (wt_tile){kind, WT_TILE_USUAL};
    changed(g);
}

/* The menu of a button or counter; of the background when g is NULL. */
static void item_menu(group *g, size_t at, POINT p)
{
    HMENU m = CreatePopupMenu();
    HBITMAP sw[NPALETTE] = {0};
    int kind = g ? g->t[at].kind : -1;
    if (g) {
        HMENU colours = CreatePopupMenu();
        COLORREF now = shown_colour(g, at);
        for (int i = 0; i < NPALETTE; i++) {
            AppendMenuW(colours, MF_STRING | (k_palette[i].colour == now ? MF_CHECKED : 0),
                        (UINT_PTR)(CMD_COLOUR + i), trw(k_palette[i].name));
            sw[i] = swatch(k_palette[i].colour);
            menu_swatch(colours, (UINT)(CMD_COLOUR + i), sw[i]);
        }
        AppendMenuW(colours, MF_SEPARATOR, 0, NULL);
        AppendMenuW(colours, MF_STRING, CMD_OTHER, trw(L"Other colour..."));
        AppendMenuW(colours, MF_STRING | (g->t[at].colour == WT_TILE_USUAL ? MF_GRAYED : 0), CMD_USUAL,
                    trw(L"Original colour"));
        AppendMenuW(m, MF_POPUP, (UINT_PTR)colours, trw(L"Colour"));
        AppendMenuW(m, MF_STRING | (at == 0 ? MF_GRAYED : 0), CMD_EARLIER, trw(L"Move earlier"));
        AppendMenuW(m, MF_STRING | (at + 1 == g->n ? MF_GRAYED : 0), CMD_LATER, trw(L"Move later"));
        AppendMenuW(m, MF_STRING, CMD_REMOVE, trw(L"Remove from home screen"));
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    }
    if (TILES->n < NTILES || COUNTERS->n < NCOUNTERS)
        AppendMenuW(m, MF_POPUP, (UINT_PTR)add_menu(), trw(L"Add a button"));
    AppendMenuW(m, MF_STRING | (H.editing ? MF_CHECKED : 0), CMD_CUSTOMISE, trw(L"Customise home screen"));
    int id = pop_up(m, p);
    for (int i = 0; i < NPALETTE; i++)
        if (sw[i])
            DeleteObject(sw[i]);
    if (id == CMD_CUSTOMISE) {
        home_customise();
        return;
    }
    if (id >= CMD_ADD) {
        add_item(id);
        return;
    }
    int now = g ? wt_tiles_find(g->t, g->n, kind) : -1;
    if (!id || now < 0)
        return;
    at = (size_t)now;
    if (id == CMD_OTHER) {
        other_colour(g, at);
        return;
    }
    if (id == CMD_REMOVE) {
        remove_item(g, at);
        return;
    }
    if (id == CMD_EARLIER && at > 0)
        wt_tiles_move(g->t, g->n, at, at - 1);
    else if (id == CMD_LATER)
        wt_tiles_move(g->t, g->n, at, at + 1);
    else if (id == CMD_USUAL)
        g->t[at].colour = WT_TILE_USUAL;
    else if (id >= CMD_COLOUR && id < CMD_COLOUR + NPALETTE)
        g->t[at].colour = to_saved(k_palette[id - CMD_COLOUR].colour);
    changed(g);
}

/* under a button, for menus opened from the keyboard */
static POINT under(HWND w)
{
    RECT r;
    GetWindowRect(w, &r);
    return (POINT){r.left + ui_scale(H.wnd, 12), r.bottom - ui_scale(H.wnd, 12)};
}

/* The held button follows the mouse; the others make room for it. */
static void drag_to(POINT p)
{
    size_t at, best = 0;
    group *g = find_shown(g_held.wnd, &at);
    int slack = ui_scale(H.wnd, 5);
    if (!g)
        return;
    if (!g_held.moved && abs(p.x - g_held.at.x) < slack && abs(p.y - g_held.at.y) < slack)
        return;
    g_held.moved = true;
    ScreenToClient(H.wnd, &p);
    RECT r;
    GetClientRect(g_held.wnd, &r);
    int x = p.x - g_held.grab.x, y = p.y - g_held.grab.y;
    double least = 1e18;
    for (size_t i = 0; i < g->n; i++) {
        double dx = g->slot[i].left - x, dy = g->slot[i].top - y, d = dx * dx + dy * dy;
        if (d < least) {
            least = d;
            best = i;
        }
    }
    SetWindowPos(g_held.wnd, HWND_TOP, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    if (best != at) {
        wt_tiles_move(g->t, g->n, at, best);
        layout();
        InvalidateRect(H.wnd, NULL, FALSE);
    }
    UpdateWindow(g_held.wnd);
}

static bool on_cross(HWND h, POINT p)
{
    RECT r;
    GetClientRect(h, &r);
    return p.x >= r.right - ui_scale(H.wnd, CROSS) && p.y < ui_scale(H.wnd, CROSS);
}

/* The large buttons, the counters and the customising buttons: light up
 * under the mouse, and while customising are moved by it. */
static LRESULT CALLBACK item_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref)
{
    (void)ref;
    size_t at;
    group *g = H.editing ? find_shown(h, &at) : NULL;
    switch (msg) {
    case WM_MOUSEMOVE:
        if (H.hot != h) {
            TRACKMOUSEEVENT te = {sizeof te, TME_LEAVE, h, 0};
            HWND was = H.hot;
            H.hot = h;
            if (was)
                InvalidateRect(was, NULL, FALSE);
            InvalidateRect(h, NULL, FALSE);
            TrackMouseEvent(&te);
        }
        if (g_held.wnd == h) {
            POINT p = {(short)LOWORD(lp), (short)HIWORD(lp)};
            ClientToScreen(h, &p);
            drag_to(p);
            return 0;
        }
        break;
    case WM_MOUSELEAVE:
        if (H.hot == h)
            H.hot = NULL;
        InvalidateRect(h, NULL, FALSE);
        break;
    case WM_SETCURSOR:
        if (g) {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(h, &p);
            bool cross = !g_held.moved && on_cross(h, p);
            SetCursor(LoadCursorW(NULL, cross ? IDC_HAND : IDC_SIZEALL));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        if (g) {
            if (on_cross(h, (POINT){(short)LOWORD(lp), (short)HIWORD(lp)}) &&
                GetTickCount() - g_removed < GetDoubleClickTime())
                return 0; /* the second press of a double-click, on the button that closed up */
            g_held.wnd = h;
            g_held.moved = false;
            memcpy(g_held.before, g->t, sizeof g->t);
            g_held.grab = (POINT){(short)LOWORD(lp), (short)HIWORD(lp)};
            g_held.at = g_held.grab;
            ClientToScreen(h, &g_held.at);
            SetFocus(h);
            SetCapture(h);
            return 0;
        }
        break;
    case WM_LBUTTONUP:
        if (g_held.wnd == h) {
            bool click = !g_held.moved;
            POINT p = g_held.grab, screen = g_held.at;
            bool cross = on_cross(h, p);
            ReleaseCapture(); /* WM_CAPTURECHANGED puts it in its place */
            g = H.editing && IsWindowEnabled(g_app.main) ? find_shown(h, &at) : NULL;
            if (click && g) {
                if (cross) {
                    g_removed = GetTickCount();
                    remove_item(g, at);
                } else {
                    item_menu(g, at, screen);
                }
            }
            return 0;
        }
        break;
    case WM_CAPTURECHANGED:
        if (g_held.wnd == h) {
            bool moved = g_held.moved;
            g_held.wnd = NULL;
            g_held.moved = false;
            g = find_shown(h, &at);
            if (moved && g)
                changed(g);
            return 0;
        }
        break;
    case WM_KEYDOWN:
        if (g && wp == VK_DELETE) {
            remove_item(g, at);
            return 0;
        }
        break;
    case WM_NCDESTROY:
        RemoveWindowSubclass(h, item_proc, id);
        break;
    default:
        break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

static void make_tile_font(void)
{
    if (H.tile_font)
        DeleteObject(H.tile_font);
    H.tile_font = make_font(17, FW_SEMIBOLD);
}

/* Put each of a group in its slot, but for the one being dragged. */
static void place(const group *g)
{
    for (size_t i = 0; i < g->n; i++) {
        HWND w = g->wnds[g->t[i].kind];
        const RECT *r = &g->slot[i];
        if (w != g_held.wnd || !g_held.moved)
            MoveWindow(w, r->left, r->top, r->right - r->left, r->bottom - r->top, TRUE);
    }
}

static void layout(void)
{
    int w = ui_scale(H.wnd, TILE_W), h = ui_scale(H.wnd, TILE_H);
    int gap = ui_scale(H.wnd, GAP), m = ui_scale(H.wnd, MARGIN), ch = ui_scale(H.wnd, COUNTER_H);
    int ctop = ui_scale(H.wnd, MARGIN + HELLO_H), top = ctop + (COUNTERS->n ? ch + gap : 0);

    /* The greeting, counters and buttons on the left; the latest tickets in
     * a column to their right, top to bottom, when there is room. */
    RECT rc;
    GetClientRect(H.wnd, &rc);
    int grid = 3 * w + 2 * gap, row = 5 * w + 5 * gap; /* the counters: buttons and a bit more */
    int pmin = ui_scale(H.wnd, PANEL_W), pmax = 3 * w + 2 * gap;
    int avail = rc.right - 2 * m - 2 * gap - pmin; /* left width that leaves room for the panel */
    bool panel = avail >= grid;
    if (panel && row > avail)
        row = avail;
    if (!panel) { /* no panel: the counters as wide as the window allows */
        row = rc.right - 2 * m;
        int most = ui_scale(H.wnd, COUNTERS_MAX);
        row = row > most ? most : row < grid ? grid : row;
    }
    SetRectEmpty(&H.panel);
    if (panel) {
        int pl = m + row + 2 * gap, pw = rc.right - m - pl;
        pw = pw > pmax ? pmax : pw;
        int bottom = rc.bottom - m, min_bottom = top + 2 * h + gap;
        H.panel = (RECT){pl, m, pl + pw, bottom > min_bottom ? bottom : min_bottom};
    }
    pan_place();
    H.right = m + row;
    if (COUNTERS->n) {
        int n = (int)COUNTERS->n, cw = (row - (n - 1) * gap) / n, most = ui_scale(H.wnd, COUNTER_MAX_W);
        cw = cw > most ? most : cw;
        for (int i = 0; i < n; i++)
            COUNTERS->slot[i] = (RECT){m + i * (cw + gap), ctop, m + i * (cw + gap) + cw, ctop + ch};
        place(COUNTERS);
    }

    /* the buttons, and Add a button after them */
    bool add = H.editing && (TILES->n < NTILES || COUNTERS->n < NCOUNTERS);
    wt_tile_space space = {row, rc.bottom - top - m, w, h, ui_scale(H.wnd, TILE_MIN_W), ui_scale(H.wnd, TILE_MIN_H),
                           gap, COLS, ui_scale(H.wnd, SPARE)};
    wt_tile_grid t = wt_tiles_grid(TILES->n + add, &space);
    if (t.rows * (t.h + gap) - gap > space.height) { /* too many for a small window: closer together */
        space.gap = gap = ui_scale(H.wnd, 6);
        space.min_w = ui_scale(H.wnd, 112);
        space.min_h = ui_scale(H.wnd, 34);
        t = wt_tiles_grid(TILES->n + add, &space);
    }
    if (add && TILES->n) { /* the columns stay as they will be after Done, if Add a button fits under them */
        wt_tile_grid u = wt_tiles_grid(TILES->n, &space);
        u.rows = ((int)TILES->n + u.cols) / u.cols;
        if (u.rows * (u.h + gap) - gap <= space.height)
            t = u;
    }
    for (int i = 0; i < (int)TILES->n + add; i++) {
        int x = m + (i % t.cols) * (t.w + gap), y = top + (i / t.cols) * (t.h + gap);
        if (i < (int)TILES->n)
            TILES->slot[i] = (RECT){x, y, x + t.w, y + t.h};
        else
            MoveWindow(H.add, x, y, t.w, t.h, TRUE);
    }
    place(TILES);
    H.bottom = top + t.rows * (t.h + gap);

    int bh = ui_scale(H.wnd, 34), by = m + (ui_scale(H.wnd, HELLO_H - 8) - bh) / 2, bw = ui_scale(H.wnd, 104);
    MoveWindow(H.done, H.right - bw, by, bw, bh, TRUE);
    MoveWindow(H.reset, H.right - 2 * bw - ui_scale(H.wnd, 7), by, bw, bh, TRUE);
    if (g_held.wnd && g_held.moved) /* stays over the rest */
        SetWindowPos(g_held.wnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

/* The shop name, large, bold and slanted across the lower right. */
static void draw_watermark(HDC dc, const RECT *rc)
{
    const char *name = g_app.snap.settings.shop_name;
    wchar_t *w = ui_wide(name[0] ? name : TR("Bookr"));
    int len = (int)wcslen(w);
    int width = rc->right - rc->left, height = rc->bottom - rc->top;
    if (len == 0 || width <= 0 || height <= 0) {
        free(w);
        return;
    }

    /* size the text to about 70% of the window width */
    LOGFONTW lf = {0};
    lf.lfHeight = -100;
    lf.lfWeight = FW_HEAVY;
    lf.lfItalic = TRUE;
    lf.lfQuality = ANTIALIASED_QUALITY;
    wcscpy(lf.lfFaceName, trw(L"Segoe UI"));
    HFONT probe = CreateFontIndirectW(&lf);
    HFONT old = SelectObject(dc, probe);
    SIZE sz;
    GetTextExtentPoint32W(dc, w, len, &sz);
    SelectObject(dc, old);
    DeleteObject(probe);
    /* It goes in the band below the buttons. Slanted 12 degrees, text px high
     * and k*px wide rises by about 0.21*k*px, so the band height limits px. */
    int grid_bottom = H.bottom;
    int band = height - grid_bottom - ui_scale(H.wnd, 8);
    if (band < ui_scale(H.wnd, 40)) { /* the buttons need it all */
        free(w);
        return;
    }
    double k = sz.cx / 100.0;
    int px = sz.cx > 0 ? MulDiv(100, width * 70 / 100, sz.cx) : 100;
    int px_band = (int)(band / (0.2126 * k + 1.1));
    if (px > px_band)
        px = px_band;
    int max_px = ui_scale(H.wnd, 130), min_px = ui_scale(H.wnd, 28);
    px = px > max_px ? max_px : px < min_px ? min_px : px;
    lf.lfHeight = -px;
    lf.lfEscapement = lf.lfOrientation = 120; /* 12 degrees, rising to the right */
    HFONT font = CreateFontIndirectW(&lf);

    old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, theme_colour(TC_WATERMARK));
    SetTextAlign(dc, TA_CENTER | TA_BASELINE);
    /* centre of the baseline: the middle of the band, a little lower as the
     * letters stand above the baseline */
    int cy = grid_bottom + band / 2 + px / 3;
    if (cy > height - px / 4) /* window too short: stay inside it */
        cy = height - px / 4;
    TextOutW(dc, rc->left + width / 2, rc->top + cy, w, len);
    SetTextAlign(dc, TA_LEFT | TA_TOP);
    SelectObject(dc, old);
    DeleteObject(font);
    free(w);
}

static void paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    /* draw off screen, then copy, so resizing does not flicker */
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
    HBITMAP old = SelectObject(mem, bmp);
    FillRect(mem, &rc, theme_brush(TC_PANEL));
    RECT wm = rc; /* the shop name stays left of the panel */
    if (!IsRectEmpty(&H.panel))
        wm.right = H.panel.left - ui_scale(H.wnd, GAP);
    draw_watermark(mem, &wm);
    draw_hello(mem, &rc);
    BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK home_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_TIMER: /* the clock, and the greeting: morning, afternoon, evening */
        InvalidateRect(hwnd, NULL, FALSE);
        next_minute();
        return 0;
    case WM_SIZE:
        layout();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_ERASEBKGND:
        return 1; /* paint() covers everything */
    case WM_PAINT:
        paint(hwnd);
        return 0;
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT *di = (const DRAWITEMSTRUCT *)lp;
        UINT c = di->CtlID;
        if (c >= ID_COUNTER && c < ID_COUNTER + NCOUNTERS)
            draw_counter(di);
        else if (c >= ID_ROW && c < ID_ROW + MAXROWS)
            draw_row(di, (int)(c - ID_ROW));
        else if (c >= ID_TICK && c < ID_TICK + MAXROWS)
            draw_tick(di, (int)(c - ID_TICK));
        else if (c == ID_ALL)
            draw_all(di);
        else if (c == ID_DOCK)
            draw_dock(di);
        else if (c == ID_ADD || c == ID_DONE || c == ID_RESET)
            draw_edit_button(di);
        else
            draw_tile(di);
        return TRUE;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        HWND from = (HWND)lp;
        if (id == IDCANCEL) { /* Esc */
            if (!drag_undo() && H.editing)
                set_editing(false);
            return 0;
        }
        if (id == IDOK) { /* Enter (via IsDialogMessage): press the focused button */
            from = GetFocus();
            if (!from || (GetParent(from) != hwnd && GetParent(from) != H.pan))
                return 0;
            id = GetDlgCtrlID(from);
        }
        size_t at;
        group *g = H.editing ? find_shown(from, &at) : NULL;
        if (g) { /* pressed with the keyboard: what the mouse does, in a menu */
            item_menu(g, at, under(from));
            return 0;
        }
        if (id == ID_ADD) {
            add_item(pop_up(add_menu(), under(H.add)));
            return 0;
        }
        if (id == ID_DONE) {
            set_editing(false);
            return 0;
        }
        if (id == ID_RESET) {
            reset_all();
            return 0;
        }
        if (id == ID_COUNTER + 3)
            open_last();
        else if (id >= ID_ROW && id < ID_ROW + MAXROWS)
            open_row(id - ID_ROW);
        else if (id >= ID_TICK && id < ID_TICK + MAXROWS)
            complete_row(id - ID_TICK);
        else if (id == ID_DOCK)
            pan_dock();
        else if (id == ID_ALL)
            PostMessageW(g_app.main, WM_COMMAND, IDM_TICKET_LIST, 0);
        else if (id >= ID_COUNTER && id < ID_COUNTER + NCOUNTERS)
            PostMessageW(g_app.main, WM_COMMAND, IDM_TICKET_LIST, 0);
        else
            PostMessageW(g_app.main, WM_COMMAND, (WPARAM)id, 0);
        return 0;
    }
    case WM_CONTEXTMENU: {
        HWND w = (HWND)wp;
        size_t at = 0;
        if (w == H.pan || IsChild(H.pan, w))
            return 0;
        POINT p = {(short)LOWORD(lp), (short)HIWORD(lp)};
        if (lp == -1) /* the menu key */
            p = under(w);
        group *g = find_shown(w, &at);
        item_menu(g, at, p);
        return 0;
    }
    case WM_SETFOCUS:
        focus_first();
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

HWND home_create(HWND parent)
{
    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = home_proc;
    wc.hInstance = g_app.inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = trw(L"BookrHome");
    RegisterClassExW(&wc);

    H.wnd = CreateWindowExW(WS_EX_CONTROLPARENT, wc.lpszClassName, L"",
                            WS_CHILD | WS_CLIPCHILDREN, 0, 0, 0, 0, parent, (HMENU)IDC_HOME,
                            g_app.inst, NULL);
    make_tile_font();
    for (size_t j = 0; j < WT_ARRAY_LEN(g_groups); j++) {
        group *g = &g_groups[j];
        group_load(g);
        for (int i = 0; i < g->nitems; i++) {
            int id = g == COUNTERS ? ID_COUNTER + i : g->items[i].id;
            g->wnds[i] = CreateWindowExW(0, L"BUTTON", trw(g->items[i].text),
                                         WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                                         H.wnd, (HMENU)(INT_PTR)id, g_app.inst, NULL);
            SetWindowSubclass(g->wnds[i], item_proc, 1, 0);
        }
    }
    const struct {
        HWND *w;
        int id;
        const wchar_t *text;
    } own[] = {{&H.add, ID_ADD, trw(L"Add a button")}, {&H.done, ID_DONE, trw(L"Done")}, {&H.reset, ID_RESET, trw(L"Reset")}};
    for (size_t i = 0; i < WT_ARRAY_LEN(own); i++) {
        *own[i].w = CreateWindowExW(0, L"BUTTON", own[i].text, WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | WS_GROUP | BS_OWNERDRAW,
                                    0, 0, 0, 0, H.wnd, (HMENU)(INT_PTR)own[i].id, g_app.inst, NULL);
        SetWindowSubclass(*own[i].w, item_proc, 1, 0);
    }
    show_items();
    wc.lpfnWndProc = pan_proc;
    wc.style = CS_DBLCLKS;
    wc.hCursor = NULL;
    wc.lpszClassName = L"BookrLatest";
    RegisterClassExW(&wc);
    H.pan = CreateWindowExW(WS_EX_CONTROLPARENT, wc.lpszClassName, trw(L"Latest tickets"),
                            WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 0, 0, H.wnd, NULL,
                            g_app.inst, NULL);
    float_load();
    for (int i = 0; i < MAXROWS; i++) {
        H.rows[i] = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                                    H.pan, (HMENU)(INT_PTR)(ID_ROW + i), g_app.inst, NULL);
        H.ticks[i] = CreateWindowExW(0, L"BUTTON", trw(L"Mark work complete"),
                                     WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, H.pan,
                                     (HMENU)(INT_PTR)(ID_TICK + i), g_app.inst, NULL);
    }
    H.all = CreateWindowExW(0, L"BUTTON", trw(L"View all tickets"), WS_CHILD | WS_TABSTOP | BS_OWNERDRAW,
                            0, 0, 0, 0, H.pan, (HMENU)ID_ALL, g_app.inst, NULL);
    H.dock = CreateWindowExW(0, L"BUTTON", trw(L"Put back at the right"), WS_CHILD | WS_TABSTOP | BS_OWNERDRAW,
                             0, 0, 0, 0, H.pan, (HMENU)ID_DOCK, g_app.inst, NULL);
    make_fonts();
    gather();
    gather_rows();
    next_minute();
    return H.wnd;
}

void home_refresh(void)
{
    if (!H.wnd)
        return;
    gather();
    gather_rows();
    layout();
    RedrawWindow(H.wnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void home_dpi_changed(void)
{
    if (!H.wnd)
        return;
    make_tile_font();
    make_fonts();
    layout();
    home_refresh();
}

void home_destroy(void)
{
    if (H.tile_font)
        DeleteObject(H.tile_font);
    H.tile_font = NULL;
    free_fonts();
}
