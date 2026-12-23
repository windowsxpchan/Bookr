/* Bookr GUI - home screen: a greeting and four counters across the top, then
 * nine large coloured buttons for the everyday jobs, with the shop name
 * written large across the background, as the original program opened. The
 * latest tickets are in a small window of their own at the right, which can
 * be moved and resized. */
#include "gui.h"

#include "activity.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define REG_KEY L"Software\\Bookr"

typedef struct {
    int id;            /* command sent to the main window */
    const wchar_t *text;
    COLORREF colour;
} tile;

#define YELLOW RGB(232, 228, 112)
#define RED RGB(236, 116, 116)
#define BLUE RGB(120, 120, 228)

static const tile k_tiles[] = {
    {IDM_NEW_TICKET, TRW_NOOP(L"NEW\nTICKET"), YELLOW},
    {IDM_FIND, TRW_NOOP(L"EDIT\nTICKET"), YELLOW},
    {IDM_SELL, TRW_NOOP(L"SELL\nSTOCK"), RED},
    {IDM_ADD_CUSTOMER, TRW_NOOP(L"NEW\nCUSTOMER"), BLUE},
    {IDM_ADD_STOCK, TRW_NOOP(L"NEW\nSTOCK ITEM"), BLUE},
    {IDM_TICKET_LIST, TRW_NOOP(L"OPEN\nTICKETS"), BLUE},
    {IDM_CUSTOMER_LIST, TRW_NOOP(L"CUSTOMERS"), BLUE},
    {IDM_STOCK_LIST, TRW_NOOP(L"STOCK"), BLUE},
    {IDM_QUOTE_LIST, TRW_NOOP(L"QUOTATIONS"), BLUE},
};
#define NTILES ((int)(sizeof k_tiles / sizeof k_tiles[0]))

typedef struct {
    const wchar_t *label;
    COLORREF colour; /* the bar down its left side */
} counter;

static const counter k_counters[] = {
    {TRW_NOOP(L"In progress tickets"), BLUE},
    {TRW_NOOP(L"Booked in today"), YELLOW},
    {TRW_NOOP(L"Completed today"), RGB(112, 200, 128)},
    {TRW_NOOP(L"Last ticket booked at"), RED},
};
#define NCOUNTERS ((int)(sizeof k_counters / sizeof k_counters[0]))

#define MAXROWS 24

static struct {
    HWND wnd;
    HWND buttons[NTILES];
    HWND counters[NCOUNTERS];
    HFONT tile_font, f_hello, f_date, f_label, f_big, f_small;
    wchar_t values[NCOUNTERS][24];
    HWND pan; /* the latest tickets: a small window of its own inside this one */
    HWND rows[MAXROWS], ticks[MAXROWS], all, dock;
    HFONT f_row, f_head, f_tick;
    char row_no[MAXROWS][WT_TICKET_NO_LEN + 1]; /* the tickets in the panel, newest first */
    int nrows;
    RECT panel; /* its usual place, at the right; empty when there is no room */
    int right;  /* where the counters end: the date lines up with it */
    wchar_t last_sub[48];                  /* under the time: "Today  ·  #00000012" */
    char last_number[WT_TICKET_NO_LEN + 1]; /* "" when there are no tickets */
} H;

/* 96-DPI sizes */
enum {
    TILE_W = 190, TILE_H = 104, GAP = 14, MARGIN = 14, ROWS = (NTILES + 2) / 3,
    HELLO_H = 58,                    /* the greeting line */
    COUNTER_H = 84, COUNTERS_MAX = 900,
    TILES_TOP = MARGIN + HELLO_H + COUNTER_H + GAP,
    PANEL_W = 360 /* narrowest at the right */, PANEL_MIN_W = 280, GRIP = 7, PANEL_HEAD = 38, ROW_H = 58, TICK_W = 40, ALL_H = 40,
};
enum { ID_COUNTER = 0x7F20, ID_ROW = 0x7E00, ID_TICK = 0x7E40, ID_ALL = 0x7F50, ID_DOCK = 0x7F51 };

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

static void draw_counter(const DRAWITEMSTRUCT *di)
{
    int i = (int)(di->CtlID - ID_COUNTER);
    RECT r = di->rcItem;
    int w = r.right - r.left, h = r.bottom - r.top;
    HDC dc = CreateCompatibleDC(di->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(di->hDC, w, h);
    HBITMAP old_bmp = SelectObject(dc, bmp);
    HFONT old_font = SelectObject(dc, H.f_label);
    bool pressed = di->itemState & ODS_SELECTED;

    RECT box = {0, 0, w, h};
    COLORREF panel = theme_colour(TC_PANEL), ink = theme_colour(TC_TEXT);
    HBRUSH fill = CreateSolidBrush(blend(panel, ink, pressed ? 12 : 7));
    FillRect(dc, &box, fill);
    DeleteObject(fill);
    HBRUSH edge = CreateSolidBrush(blend(panel, ink, 16));
    FrameRect(dc, &box, edge);
    DeleteObject(edge);
    RECT bar = {0, 0, ui_scale(H.wnd, 5), h};
    HBRUSH accent = CreateSolidBrush(k_counters[i].colour);
    FillRect(dc, &bar, accent);
    DeleteObject(accent);

    SetBkMode(dc, TRANSPARENT);
    int pad = ui_scale(H.wnd, 16);
    RECT lab = {pad, ui_scale(H.wnd, 8), w - ui_scale(H.wnd, 8), ui_scale(H.wnd, 30)};
    put_text(dc, H.f_label, theme_colour(TC_DIM), trw(k_counters[i].label), lab,
             DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    bool sub = i == 3 && H.last_sub[0];
    RECT big = {pad, ui_scale(H.wnd, 28), w - ui_scale(H.wnd, 8),
                sub ? ui_scale(H.wnd, 64) : h - ui_scale(H.wnd, 6)};
    put_text(dc, H.f_big, ink, H.values[i], big, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    if (sub) {
        RECT s = {pad, ui_scale(H.wnd, 60), w - ui_scale(H.wnd, 8), h - ui_scale(H.wnd, 4)};
        put_text(dc, H.f_small, theme_colour(TC_DIM), H.last_sub, s,
                 DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    }
    if (di->itemState & ODS_FOCUS) {
        RECT f = box;
        InflateRect(&f, -ui_scale(H.wnd, 3), -ui_scale(H.wnd, 3));
        DrawFocusRect(dc, &f);
    }
    BitBlt(di->hDC, r.left, r.top, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old_font);
    SelectObject(dc, old_bmp);
    DeleteObject(bmp);
    DeleteDC(dc);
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

static void make_tile_font(void)
{
    if (H.tile_font)
        DeleteObject(H.tile_font);
    LOGFONTW lf = {0};
    lf.lfHeight = -ui_scale(H.wnd, 24);
    lf.lfWeight = FW_NORMAL;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcscpy(lf.lfFaceName, L"Arial");
    H.tile_font = CreateFontIndirectW(&lf);
}

static void layout(void)
{
    int w = ui_scale(H.wnd, TILE_W), h = ui_scale(H.wnd, TILE_H);
    int gap = ui_scale(H.wnd, GAP), m = ui_scale(H.wnd, MARGIN), top = ui_scale(H.wnd, TILES_TOP);
    for (int i = 0; i < NTILES; i++)
        MoveWindow(H.buttons[i], m + (i % 3) * (w + gap), top + (i / 3) * (h + gap), w, h, TRUE);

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
    int cw = (row - (NCOUNTERS - 1) * gap) / NCOUNTERS;
    for (int i = 0; i < NCOUNTERS; i++)
        MoveWindow(H.counters[i], m + i * (cw + gap), ui_scale(H.wnd, MARGIN + HELLO_H), cw,
                   ui_scale(H.wnd, COUNTER_H), TRUE);
}

static COLORREF darker(COLORREF c, int pct)
{
    return RGB(GetRValue(c) * (100 - pct) / 100, GetGValue(c) * (100 - pct) / 100,
               GetBValue(c) * (100 - pct) / 100);
}

static void draw_tile(const DRAWITEMSTRUCT *di)
{
    int i = (int)GetWindowLongPtrW(di->hwndItem, GWLP_USERDATA);
    const tile *t = &k_tiles[i];
    bool pressed = di->itemState & ODS_SELECTED;
    RECT r = di->rcItem;

    HBRUSH fill = CreateSolidBrush(pressed ? darker(t->colour, 15) : t->colour);
    FillRect(di->hDC, &r, fill);
    DeleteObject(fill);
    HBRUSH edge = CreateSolidBrush(darker(t->colour, 30));
    FrameRect(di->hDC, &r, edge);
    DeleteObject(edge);

    /* two centred lines of text, smaller where a language's words would not fit */
    HFONT old = SelectObject(di->hDC, H.tile_font), small = NULL;
    SetBkMode(di->hDC, TRANSPARENT);
    SetTextColor(di->hDC, RGB(20, 20, 20));
    RECT calc = r;
    DrawTextW(di->hDC, trw(t->text), -1, &calc, DT_CENTER | DT_CALCRECT | DT_NOPREFIX);
    int room = (r.right - r.left) - ui_scale(H.wnd, 12);
    if (calc.right - calc.left > room && room > 0) {
        LOGFONTW lf;
        GetObjectW(H.tile_font, sizeof lf, &lf);
        lf.lfHeight = MulDiv(lf.lfHeight, room, calc.right - calc.left);
        small = CreateFontIndirectW(&lf);
        SelectObject(di->hDC, small);
        calc = r;
        DrawTextW(di->hDC, trw(t->text), -1, &calc, DT_CENTER | DT_CALCRECT | DT_NOPREFIX);
    }
    RECT text = r;
    int th = calc.bottom - calc.top;
    text.top = r.top + (r.bottom - r.top - th) / 2 + (pressed ? 1 : 0);
    text.bottom = text.top + th;
    DrawTextW(di->hDC, trw(t->text), -1, &text, DT_CENTER | DT_NOPREFIX);
    SelectObject(di->hDC, old);
    if (small)
        DeleteObject(small);

    if (di->itemState & ODS_FOCUS) {
        RECT f = r;
        int inset = ui_scale(H.wnd, 5);
        InflateRect(&f, -inset, -inset);
        DrawFocusRect(di->hDC, &f);
    }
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
    int grid_bottom = ui_scale(H.wnd, TILES_TOP + ROWS * (TILE_H + GAP));
    int band = height - grid_bottom - ui_scale(H.wnd, 8);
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
        else
            draw_tile(di);
        return TRUE;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id == IDOK) { /* Enter (via IsDialogMessage): press the focused tile */
            HWND f = GetFocus();
            for (int i = 0; i < NTILES; i++)
                if (f == H.buttons[i])
                    id = k_tiles[i].id;
            if (f && (GetParent(f) == hwnd || GetParent(f) == H.pan) && id == IDOK)
                id = GetDlgCtrlID(f);
            if (id == IDOK)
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
    case WM_SETFOCUS:
        SetFocus(H.buttons[0]);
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
    for (int i = 0; i < NTILES; i++) {
        /* the accessible name is the label on one line, e.g. "NEW TICKET" */
        wchar_t name[32];
        wcsncpy(name, trw(k_tiles[i].text), 31);
        name[31] = 0;
        for (wchar_t *p = name; *p; p++)
            if (*p == L'\n')
                *p = L' ';
        H.buttons[i] = CreateWindowExW(0, L"BUTTON", name,
                                       WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP | BS_OWNERDRAW |
                                           (i == 0 ? WS_GROUP : 0),
                                       0, 0, 0, 0, H.wnd, (HMENU)(INT_PTR)k_tiles[i].id,
                                       g_app.inst, NULL);
        SetWindowLongPtrW(H.buttons[i], GWLP_USERDATA, i);
    }
    for (int i = 0; i < NCOUNTERS; i++)
        H.counters[i] = CreateWindowExW(0, L"BUTTON", trw(k_counters[i].label),
                                        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP | BS_OWNERDRAW |
                                            (i == 0 ? WS_GROUP : 0),
                                        0, 0, 0, 0, H.wnd, (HMENU)(INT_PTR)(ID_COUNTER + i),
                                        g_app.inst, NULL);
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
