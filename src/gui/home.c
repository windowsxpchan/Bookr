/* Bookr GUI - home screen: nine large coloured buttons for the everyday
 * jobs, with the shop name written large across the background, as the
 * original program opened. */
#include "gui.h"

#include <stdlib.h>
#include <wchar.h>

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

static struct {
    HWND wnd;
    HWND buttons[NTILES];
    HFONT tile_font;
} H;

/* 96-DPI sizes */
enum { TILE_W = 190, TILE_H = 104, GAP = 14, MARGIN = 14, ROWS = (NTILES + 2) / 3 };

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
    int gap = ui_scale(H.wnd, GAP), m = ui_scale(H.wnd, MARGIN);
    for (int i = 0; i < NTILES; i++)
        MoveWindow(H.buttons[i], m + (i % 3) * (w + gap), m + (i / 3) * (h + gap), w, h, TRUE);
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
    int grid_bottom = ui_scale(H.wnd, MARGIN + ROWS * (TILE_H + GAP));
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
    draw_watermark(mem, &rc);
    BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK home_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_SIZE:
        layout();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_ERASEBKGND:
        return 1; /* paint() covers everything */
    case WM_PAINT:
        paint(hwnd);
        return 0;
    case WM_DRAWITEM:
        draw_tile((const DRAWITEMSTRUCT *)lp);
        return TRUE;
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id == IDOK) { /* Enter (via IsDialogMessage): press the focused tile */
            HWND f = GetFocus();
            for (int i = 0; i < NTILES; i++)
                if (f == H.buttons[i])
                    id = k_tiles[i].id;
            if (id == IDOK)
                return 0;
        }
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
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW |
                                           (i == 0 ? WS_GROUP : 0),
                                       0, 0, 0, 0, H.wnd, (HMENU)(INT_PTR)k_tiles[i].id,
                                       g_app.inst, NULL);
        SetWindowLongPtrW(H.buttons[i], GWLP_USERDATA, i);
    }
    return H.wnd;
}

void home_refresh(void)
{
    if (H.wnd)
        InvalidateRect(H.wnd, NULL, FALSE);
}

void home_dpi_changed(void)
{
    if (!H.wnd)
        return;
    make_tile_font();
    layout();
    home_refresh();
}

void home_destroy(void)
{
    if (H.tile_font)
        DeleteObject(H.tile_font);
    H.tile_font = NULL;
}
