/* Bookr GUI - the toolbar under the menu: a row of icon buttons for the
 * everyday jobs, like the original's. The icons are our own, drawn at run
 * time from the Windows icon font (Segoe Fluent Icons on Windows 11, Segoe
MDL2 Assets on Windows 10), coloured to match the home screen buttons.
 * Without either font (Windows 7 and 8) the icons are drawn by hand. */
#include "gui.h"

#include "strutil.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <uxtheme.h>
#include <wchar.h>

#define C_TICKET RGB(168, 128, 0)
#define C_SELL RGB(196, 48, 48)
#define C_BLUE RGB(48, 72, 188)
#define C_MONEY RGB(24, 128, 72)
#define C_GREY RGB(84, 84, 84)

typedef struct {
    int id;           /* command; 0 = a separator */
    wchar_t glyph;    /* code point in the icon font */
    COLORREF colour;
    const wchar_t *label;
    const wchar_t *tip;
} tool;

static const tool k_tools[] = {
    {IDM_NEW_TICKET, 0xE710, C_TICKET, L"New ticket", L"New work ticket (F2)"},
    {IDM_FIND, 0xE70F, C_TICKET, L"Edit ticket", L"Find and edit a ticket (F3)"},
    {IDM_TICKET_LIST, 0xE8FD, C_TICKET, L"Tickets", L"All, completed and pending tickets (Ctrl+T)"},
    {0, 0, 0, NULL, NULL},
    {IDM_SELL, 0xE7BF, C_SELL, L"Sell", L"Sell stock over the counter (F6)"},
    {0, 0, 0, NULL, NULL},
    {IDM_ADD_CUSTOMER, 0xE8FA, C_BLUE, L"New customer", L"Add a customer"},
    {IDM_CUSTOMER_LIST, 0xE716, C_BLUE, L"Customers", L"Find, edit or remove customers (Ctrl+K)"},
    {IDM_STOCK_LIST, 0xE7B8, C_BLUE, L"Stock", L"Stock items: add, modify, receive (F5)"},
    {IDM_ORDER_LIST, 0xE719, C_BLUE, L"Orders", L"Stock orders to suppliers (Ctrl+O)"},
    {IDM_SCHEDULER, 0xE787, C_BLUE, L"Scheduler", L"Book work for your employees (F11)"},
    {IDM_TIMECLOCK, 0xE121, C_BLUE, L"Time clock", L"Clock employees on and off tickets (Ctrl+L)"},
    {0, 0, 0, NULL, NULL},
    {IDM_NEW_QUOTE, 0xE8EF, C_BLUE, L"New quote", L"New quotation (F9)"},
    {IDM_QUOTE_LIST, 0xE8A5, C_BLUE, L"Quotations", L"Retrieve a quotation (Ctrl+Q)"},
    {0, 0, 0, NULL, NULL},
    {IDM_ACCEPT_PAYMENT, 0xE8C7, C_MONEY, L"Payment", L"Accept an account payment (F7)"},
    {IDM_INVOICE, 0xE749, C_MONEY, L"Invoice", L"Print an invoice (F8)"},
    {IDM_CONTRACT_LIST, 0xEB95, C_MONEY, L"Contracts", L"Service contracts (Ctrl+J)"},
    {IDM_REPORTS, 0xE9D2, C_GREY, L"Reports", L"Reports to view, print or open as a spreadsheet (F12)"},
    {0, 0, 0, NULL, NULL},
    {IDM_SETTINGS, 0xE713, C_GREY, L"Settings", L"Shop details, tax, printer..."},
    {IDM_LOGON, 0xE8D7, C_GREY, L"Log on", L"Log on to the setup commands, or log off"},
};
#define NTOOLS ((int)(sizeof k_tools / sizeof k_tools[0]))

/* Icons of the home screen's other buttons, which aren't on the toolbar */
static const struct {
    int id;
    wchar_t glyph;
} k_more[] = {
    {IDM_ADD_STOCK, 0xECC8},  {IDM_LOW_STOCK, 0xE7BA},  {IDM_NEW_ORDER, 0xE7BF}, {IDM_SUPPLIERS, 0xE779},
    {IDM_STATEMENT, 0xE9F9},  {IDM_HOLDERS, 0xE77B},    {IDM_LAYBY_LIST, 0xE8EC}, {IDM_NEW_LAYBY, 0xE718},
    {IDM_NOTIFY, 0xE715},     {IDM_WORKSHEET, 0xE9D5},  {IDM_EMPLOYEES, 0xE902}, {IDM_BACKUP, 0xE74E},
    {IDM_MANUAL, 0xE897},
};

enum { ICON = 24 }; /* 96-DPI icon size */

static struct {
    HWND wnd;
    HIMAGELIST images;
    HFONT font;
    wchar_t face[LF_FACESIZE];
} T;

static int CALLBACK font_found(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type,
                               LPARAM found)
{
    (void)lf;
    (void)tm;
    (void)type;
    *(bool *)found = true;
    return 0;
}

static bool have_font(const wchar_t *face)
{
    LOGFONTW lf = {0};
    lf.lfCharSet = DEFAULT_CHARSET;
    wcsncpy(lf.lfFaceName, face, LF_FACESIZE - 1);
    bool found = false;
    HDC dc = GetDC(NULL);
    EnumFontFamiliesExW(dc, &lf, font_found, (LPARAM)&found, 0);
    ReleaseDC(NULL, dc);
    return found;
}

static HFONT icon_font(int size)
{
    LOGFONTW lf = {0};
    lf.lfHeight = -size * 5 / 6; /* the icons fill about the em square */
    lf.lfQuality = ANTIALIASED_QUALITY;
    lf.lfCharSet = DEFAULT_CHARSET;
    wcscpy(lf.lfFaceName, T.face);
    return CreateFontIndirectW(&lf);
}

/* One icon: the glyph drawn white on black, whose brightness becomes the
 * alpha of a solid colour (premultiplied, as the image list blends it). */
static HBITMAP render_icon(HFONT font, int size, wchar_t glyph, COLORREF colour)
{
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size; /* top-down */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bmp) {
        DeleteDC(dc);
        return NULL;
    }
    HBITMAP oldb = SelectObject(dc, bmp);
    memset(bits, 0, (size_t)size * (size_t)size * 4);
    HFONT oldf = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    RECT r = {0, 0, size, size};
    DrawTextW(dc, &glyph, 1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();
    unsigned char *p = bits;
    for (int i = 0; i < size * size; i++, p += 4) {
        unsigned a = p[0] > p[1] ? p[0] : p[1];
        a = a > p[2] ? a : p[2];
        p[0] = (unsigned char)(GetBValue(colour) * a / 255);
        p[1] = (unsigned char)(GetGValue(colour) * a / 255);
        p[2] = (unsigned char)(GetRValue(colour) * a / 255);
        p[3] = (unsigned char)a;
    }
    SelectObject(dc, oldf);
    SelectObject(dc, oldb);
    DeleteDC(dc);
    return bmp;
}

/* ---- Icons drawn from shapes, for Windows 7 and 8, which have no icon
 * font. Each is drawn white on a 24-unit grid at 4x the size and shrunk,
 * which smooths the edges. */

enum { SS = 4 }; /* supersampling */

typedef struct {
    HDC dc;
    double k; /* pixels per grid unit */
} pen;

static int P(const pen *p, double v) { return (int)(v * p->k + 0.5); }

static void outline(const pen *p, double w)
{
    HPEN pn = CreatePen(PS_SOLID, P(p, w) > 0 ? P(p, w) : 1, RGB(255, 255, 255));
    DeleteObject(SelectObject(p->dc, pn));
    SelectObject(p->dc, GetStockObject(NULL_BRUSH));
}

static void solid(const pen *p)
{
    SelectObject(p->dc, GetStockObject(WHITE_BRUSH));
    DeleteObject(SelectObject(p->dc, CreatePen(PS_NULL, 0, 0)));
}

static void line(const pen *p, double x1, double y1, double x2, double y2)
{
    MoveToEx(p->dc, P(p, x1), P(p, y1), NULL);
    LineTo(p->dc, P(p, x2), P(p, y2));
}

static void rect(const pen *p, double x1, double y1, double x2, double y2)
{
    Rectangle(p->dc, P(p, x1), P(p, y1), P(p, x2), P(p, y2));
}

static void rrect(const pen *p, double x1, double y1, double x2, double y2, double rad)
{
    RoundRect(p->dc, P(p, x1), P(p, y1), P(p, x2), P(p, y2), P(p, rad), P(p, rad));
}

static void circle(const pen *p, double cx, double cy, double rad)
{
    Ellipse(p->dc, P(p, cx - rad), P(p, cy - rad), P(p, cx + rad), P(p, cy + rad));
}

static void poly(const pen *p, const double *xy, int n)
{
    POINT pt[16];
    for (int i = 0; i < n && i < 16; i++) {
        pt[i].x = P(p, xy[2 * i]);
        pt[i].y = P(p, xy[2 * i + 1]);
    }
    Polygon(p->dc, pt, n);
}

static void person(const pen *p, double cx, double top, double s)
{
    outline(p, 1.8);
    circle(p, cx, top + 3.5 * s, 3.2 * s);
    Arc(p->dc, P(p, cx - 6.5 * s), P(p, top + 8.5 * s), P(p, cx + 6.5 * s), P(p, top + 21 * s),
        P(p, cx + 6.5 * s), P(p, top + 14.5 * s), P(p, cx - 6.5 * s), P(p, top + 14.5 * s));
}

static void plus(const pen *p, double cx, double cy, double r)
{
    outline(p, 2.2);
    line(p, cx - r, cy, cx + r, cy);
    line(p, cx, cy - r, cx, cy + r);
}

static void document(const pen *p)
{
    outline(p, 1.8);
    double d[] = {5, 2, 15, 2, 20, 7, 20, 22, 5, 22};
    poly(p, d, 5);
    line(p, 15, 2, 15, 7);
    line(p, 15, 7, 20, 7);
}

static void draw_shape(HDC dc, int size, int id)
{
    pen p = {dc, size / 24.0};
    pen *q = &p;
    switch (id) {
    case IDM_NEW_TICKET: /* ticket with a plus */
        outline(q, 1.8);
        rrect(q, 2, 6, 22, 18, 2);
        plus(q, 12, 12, 3.5);
        break;
    case IDM_FIND: { /* pencil */
        solid(q);
        double b[] = {15.5, 3.5, 20.5, 8.5, 9, 20, 4, 20, 4, 15};
        poly(q, b, 5);
        break;
    }
    case IDM_WORKSHEET:
    case IDM_TICKET_LIST: /* list */
        outline(q, 2);
        for (int i = 0; i < 3; i++) {
            line(q, 8, 6 + 6 * i, 21, 6 + 6 * i);
            circle(q, 4, 6 + 6 * i, 0.6);
        }
        break;
    case IDM_SELL: { /* basket */
        outline(q, 1.8);
        double b[] = {3, 10, 21, 10, 18.5, 21, 5.5, 21};
        poly(q, b, 4);
        line(q, 8, 10, 11, 3);
        line(q, 16, 10, 13, 3);
        line(q, 9, 13, 9.5, 18);
        line(q, 15, 13, 14.5, 18);
        break;
    }
    case IDM_ADD_CUSTOMER:
        person(q, 10, 2, 1);
        plus(q, 19, 8, 3);
        break;
    case IDM_HOLDERS:
    case IDM_EMPLOYEES:
    case IDM_CUSTOMER_LIST:
        person(q, 8, 4, 0.85);
        person(q, 16, 2, 0.85);
        break;
    case IDM_STOCK_LIST: { /* box */
        outline(q, 1.8);
        rect(q, 3, 8, 21, 21);
        double lid[] = {2, 4, 22, 4, 22, 8, 2, 8};
        poly(q, lid, 4);
        line(q, 9, 12, 15, 12);
        break;
    }
    case IDM_ADD_STOCK: { /* box with a plus */
        outline(q, 1.8);
        rect(q, 3, 8, 21, 21);
        double top[] = {2, 4, 22, 4, 22, 8, 2, 8};
        poly(q, top, 4);
        plus(q, 12, 14.5, 3.5);
        break;
    }
    case IDM_LOW_STOCK: { /* warning triangle */
        outline(q, 1.8);
        double t[] = {12, 3, 22, 21, 2, 21};
        poly(q, t, 3);
        outline(q, 2.2);
        line(q, 12, 9.5, 12, 14.5);
        line(q, 12, 17.8, 12, 18);
        break;
    }
    case IDM_LAYBY_LIST:
    case IDM_NEW_LAYBY: { /* price tag */
        outline(q, 1.8);
        double t[] = {3, 3, 12, 3, 21.5, 12.5, 12.5, 21.5, 3, 12};
        poly(q, t, 5);
        if (id == IDM_NEW_LAYBY)
            plus(q, 11.5, 11.5, 3);
        else
            circle(q, 7.5, 7.5, 1.3);
        break;
    }
    case IDM_NOTIFY: /* envelope */
        outline(q, 1.8);
        rect(q, 2, 5, 22, 19);
        line(q, 2, 5.5, 12, 13);
        line(q, 12, 13, 22, 5.5);
        break;
    case IDM_BACKUP: /* disk */
        outline(q, 1.8);
        rect(q, 3, 3, 21, 21);
        rect(q, 7.5, 3, 16.5, 9);
        rect(q, 6.5, 13, 17.5, 21);
        break;
    case IDM_MANUAL: /* open book */
        outline(q, 1.8);
        rect(q, 2, 4.5, 12, 19.5);
        rect(q, 12, 4.5, 22, 19.5);
        line(q, 5, 9, 9, 9);
        line(q, 5, 12.5, 9, 12.5);
        line(q, 15, 9, 19, 9);
        line(q, 15, 12.5, 19, 12.5);
        break;
    case IDM_NEW_ORDER:
    case IDM_SUPPLIERS:
    case IDM_ORDER_LIST: /* lorry */
        outline(q, 1.8);
        rect(q, 1.5, 6, 14, 16);
        line(q, 14, 9, 18.5, 9);
        line(q, 18.5, 9, 22, 13);
        line(q, 22, 13, 22, 16);
        line(q, 14, 16, 22, 16);
        solid(q);
        circle(q, 6, 18.5, 2.3);
        circle(q, 18, 18.5, 2.3);
        break;
    case IDM_SCHEDULER: /* calendar */
        outline(q, 1.8);
        rect(q, 3, 5, 21, 21);
        line(q, 8, 2.5, 8, 7);
        line(q, 16, 2.5, 16, 7);
        solid(q);
        rect(q, 3, 5, 21, 9.5);
        for (int y = 0; y < 2; y++)
            for (int x = 0; x < 3; x++)
                rect(q, 6.5 + 4.5 * x, 12 + 4.5 * y, 8.5 + 4.5 * x, 14 + 4.5 * y);
        break;
    case IDM_TIMECLOCK: /* clock */
        outline(q, 1.8);
        circle(q, 12, 12, 9.5);
        outline(q, 2);
        line(q, 12, 12, 12, 6);
        line(q, 12, 12, 16, 14.5);
        break;
    case IDM_NEW_QUOTE:
        document(q);
        plus(q, 12.5, 14.5, 3.5);
        break;
    case IDM_QUOTE_LIST:
        document(q);
        outline(q, 1.6);
        line(q, 8.5, 12, 16.5, 12);
        line(q, 8.5, 15.5, 16.5, 15.5);
        line(q, 8.5, 19, 13.5, 19);
        break;
    case IDM_ACCEPT_PAYMENT: /* banknote */
        outline(q, 1.8);
        rect(q, 1.5, 6, 22.5, 18);
        circle(q, 12, 12, 3.2);
        line(q, 4.5, 9, 4.5, 9.5);
        line(q, 19.5, 14.5, 19.5, 15);
        break;
    case IDM_STATEMENT:
    case IDM_INVOICE:
        document(q);
        outline(q, 1.6);
        line(q, 8.5, 11, 13, 11);
        line(q, 8.5, 14.5, 16.5, 14.5);
        line(q, 12.5, 18.5, 16.5, 18.5);
        break;
    case IDM_CONTRACT_LIST: /* document with a tick */
        document(q);
        outline(q, 2);
        line(q, 8.5, 15, 11.5, 18);
        line(q, 11.5, 18, 17, 11.5);
        break;
    case IDM_REPORTS: /* bar chart */
        solid(q);
        rect(q, 4, 13, 8, 20);
        rect(q, 10, 6, 14, 20);
        rect(q, 16, 10, 20, 20);
        outline(q, 1.6);
        line(q, 2.5, 21.5, 21.5, 21.5);
        break;
    case IDM_SETTINGS: { /* gear */
        solid(q);
        for (int i = 0; i < 8; i++) {
            double a = i * 3.14159265 / 4, c = cos(a), s = sin(a);
            double w = 1.8, r1 = 6.5, r2 = 10.5;
            double t[] = {12 + c * r1 - s * w, 12 + s * r1 + c * w, 12 + c * r2 - s * w,
                          12 + s * r2 + c * w, 12 + c * r2 + s * w, 12 + s * r2 - c * w,
                          12 + c * r1 + s * w, 12 + s * r1 - c * w};
            poly(q, t, 4);
        }
        circle(q, 12, 12, 7.5);
        SelectObject(dc, GetStockObject(BLACK_BRUSH));
        circle(q, 12, 12, 3);
        break;
    }
    case IDM_LOGON: /* key */
        outline(q, 2);
        circle(q, 7, 12, 4.5);
        line(q, 11.5, 12, 22, 12);
        line(q, 18, 12, 18, 16);
        line(q, 21, 12, 21, 15);
        break;
    default:
        outline(q, 1.8);
        rect(q, 4, 4, 20, 20);
        break;
    }
    DeleteObject(SelectObject(dc, GetStockObject(BLACK_PEN)));
}

/* The same white-on-black then coloured image as render_icon, drawn from
 * shapes. */
static HBITMAP draw_icon(int size, int id, COLORREF colour)
{
    int big = size * SS;
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = big;
    bi.bmiHeader.biHeight = -big;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bmp) {
        DeleteDC(dc);
        return NULL;
    }
    HBITMAP oldb = SelectObject(dc, bmp);
    memset(bits, 0, (size_t)big * (size_t)big * 4);
    HPEN oldp = SelectObject(dc, GetStockObject(BLACK_PEN));
    HBRUSH oldbr = SelectObject(dc, GetStockObject(NULL_BRUSH));
    draw_shape(dc, big, id);
    SelectObject(dc, oldp);
    SelectObject(dc, oldbr);
    GdiFlush();

    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;
    void *sbits = NULL;
    HBITMAP small = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &sbits, NULL, 0);
    if (small) {
        const unsigned char *src = bits;
        unsigned char *dst = sbits;
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++) {
                unsigned sum = 0;
                for (int j = 0; j < SS; j++)
                    for (int i = 0; i < SS; i++)
                        sum += src[(((size_t)(y * SS + j) * (size_t)big) + (size_t)(x * SS + i)) * 4 + 1];
                unsigned a = sum / (SS * SS);
                unsigned char *o = dst + ((size_t)y * (size_t)size + (size_t)x) * 4;
                o[0] = (unsigned char)(GetBValue(colour) * a / 255);
                o[1] = (unsigned char)(GetGValue(colour) * a / 255);
                o[2] = (unsigned char)(GetRValue(colour) * a / 255);
                o[3] = (unsigned char)a;
            }
    }
    SelectObject(dc, oldb);
    DeleteObject(bmp);
    DeleteDC(dc);
    return small;
}

/* A command's icon in one colour, for the home screen's buttons: a bitmap to
 * be drawn with GdiAlphaBlend and deleted by the caller, or NULL. */
HBITMAP toolbar_icon(int id, int size, COLORREF colour)
{
    wchar_t glyph = 0;
    for (int i = 0; i < NTOOLS; i++)
        if (k_tools[i].id == id)
            glyph = k_tools[i].glyph;
    for (size_t i = 0; i < WT_ARRAY_LEN(k_more); i++)
        if (k_more[i].id == id)
            glyph = k_more[i].glyph;
    if (!T.face[0] || !glyph)
        return draw_icon(size, id, colour);
    HFONT font = icon_font(size);
    HBITMAP b = render_icon(font, size, glyph, colour);
    DeleteObject(font);
    return b;
}

/* In dark mode the icon colours are lightened so they read on dark grey. */
static COLORREF icon_colour(COLORREF c)
{
    if (!theme_dark())
        return c;
    return RGB(GetRValue(c) + (255 - GetRValue(c)) * 9 / 20,
               GetGValue(c) + (255 - GetGValue(c)) * 9 / 20,
               GetBValue(c) + (255 - GetBValue(c)) * 9 / 20);
}

static void make_images(void)
{
    if (T.images)
        ImageList_Destroy(T.images);
    T.images = NULL;
    int size = ui_scale(T.wnd, ICON);
    if (!T.face[0]) { /* no icon font: Windows 7 and 8 */
        T.images = ImageList_Create(size, size, ILC_COLOR32, NTOOLS, 0);
        for (int i = 0; i < NTOOLS; i++) {
            if (!k_tools[i].id)
                continue;
            HBITMAP b = draw_icon(size, k_tools[i].id, icon_colour(k_tools[i].colour));
            ImageList_Add(T.images, b, NULL);
            DeleteObject(b);
        }
        return;
    }
    HFONT font = icon_font(size);
    T.images = ImageList_Create(size, size, ILC_COLOR32, NTOOLS, 0);
    for (int i = 0; i < NTOOLS; i++) {
        if (!k_tools[i].id)
            continue;
        HBITMAP b = render_icon(font, size, k_tools[i].glyph, icon_colour(k_tools[i].colour));
        ImageList_Add(T.images, b, NULL);
        DeleteObject(b);
    }
    DeleteObject(font);
}

static void make_font(void)
{
    if (T.font)
        DeleteObject(T.font);
    T.font = ui_message_font(T.wnd);
    SendMessageW(T.wnd, WM_SETFONT, (WPARAM)T.font, TRUE);
}

static void apply_sizes(void)
{
    make_images();
    SendMessageW(T.wnd, TB_SETIMAGELIST, 0, (LPARAM)T.images);
    int w = ui_scale(T.wnd, 62);
    SendMessageW(T.wnd, TB_SETBUTTONWIDTH, 0, MAKELPARAM(w, ui_scale(T.wnd, 100)));
    SendMessageW(T.wnd, TB_SETPADDING, 0, MAKELPARAM(ui_scale(T.wnd, 8), ui_scale(T.wnd, 6)));
    if (!T.images)
        SendMessageW(T.wnd, TB_SETBITMAPSIZE, 0, MAKELPARAM(0, 0));
    SendMessageW(T.wnd, TB_AUTOSIZE, 0, 0);
}

HWND toolbar_create(HWND parent)
{
    wchar_t compat[4]; /* tests: BOOKR_THEME_COMPAT=1 draws as on Windows 7 */
    bool forced_old = GetEnvironmentVariableW(L"BOOKR_THEME_COMPAT", compat, 4) > 0;
    if (!forced_old && have_font(trw(L"Segoe Fluent Icons")))
        wcscpy(T.face, trw(L"Segoe Fluent Icons"));
    else if (!forced_old && have_font(trw(L"Segoe MDL2 Assets")))
        wcscpy(T.face, trw(L"Segoe MDL2 Assets"));

    T.wnd = CreateWindowExW(0, TOOLBARCLASSNAMEW, L"",
                            WS_CHILD | WS_VISIBLE | TBSTYLE_FLAT | TBSTYLE_TOOLTIPS |
                                CCS_TOP | CCS_NODIVIDER,
                            0, 0, 0, 0, parent, (HMENU)IDC_TOOLBAR, g_app.inst, NULL);
    SendMessageW(T.wnd, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    if (theme_dark())
        SetWindowTheme(T.wnd, L"", L"");
    make_font();

    TBBUTTON b[NTOOLS];
    memset(b, 0, sizeof b);
    int image = 0;
    for (int i = 0; i < NTOOLS; i++) {
        if (!k_tools[i].id) {
            b[i].fsStyle = BTNS_SEP;
            continue;
        }
        b[i].iBitmap = image++;
        b[i].idCommand = k_tools[i].id;
        b[i].fsState = TBSTATE_ENABLED;
        b[i].fsStyle = BTNS_BUTTON | BTNS_AUTOSIZE;
        b[i].iString = (INT_PTR)trw(k_tools[i].label);
    }
    apply_sizes();
    SendMessageW(T.wnd, TB_ADDBUTTONSW, NTOOLS, (LPARAM)b);
    SendMessageW(T.wnd, TB_AUTOSIZE, 0, 0);
    return T.wnd;
}

/* Tooltip text, answered from the main window's WM_NOTIFY. */
bool toolbar_tooltip(NMHDR *nm)
{
    if (nm->code != TTN_GETDISPINFOW)
        return false;
    NMTTDISPINFOW *di = (NMTTDISPINFOW *)nm;
    for (int i = 0; i < NTOOLS; i++) {
        if (k_tools[i].id && (UINT_PTR)k_tools[i].id == nm->idFrom) {
            di->lpszText = (wchar_t *)trw(k_tools[i].tip);
            di->hinst = NULL;
            return true;
        }
    }
    return false;
}

int toolbar_height(void)
{
    RECT r;
    GetWindowRect(T.wnd, &r);
    return r.bottom - r.top;
}

void toolbar_dpi_changed(void)
{
    make_font();
    apply_sizes();
}

void toolbar_destroy(void)
{
    if (T.images)
        ImageList_Destroy(T.images);
    if (T.font)
        DeleteObject(T.font);
    T.images = NULL;
    T.font = NULL;
}

/* Background and text in the theme's colours (main window's WM_NOTIFY). */
bool toolbar_customdraw(NMHDR *nm, LRESULT *result)
{
    if (nm->hwndFrom != T.wnd || nm->code != NM_CUSTOMDRAW || !theme_dark())
        return false;
    NMTBCUSTOMDRAW *cd = (NMTBCUSTOMDRAW *)nm;
    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        FillRect(cd->nmcd.hdc, &cd->nmcd.rc, theme_brush(TC_BG));
        *result = CDRF_NOTIFYITEMDRAW;
        return true;
    case CDDS_ITEMPREPAINT:
        SelectObject(cd->nmcd.hdc, T.font);
        SetTextColor(cd->nmcd.hdc, theme_colour(TC_TEXT));
        cd->clrText = theme_colour(TC_TEXT);
        cd->clrHighlightHotTrack = theme_colour(TC_MENU_HOT);
        cd->clrBtnFace = theme_colour(TC_BG);
        cd->clrBtnHighlight = theme_colour(TC_MENU_HOT);
        if (cd->nmcd.uItemState & (CDIS_HOT | CDIS_SELECTED)) {
            FillRect(cd->nmcd.hdc, &cd->nmcd.rc, theme_brush(TC_MENU_HOT));
            *result = TBCDRF_NOEDGES | TBCDRF_NOBACKGROUND | TBCDRF_NOOFFSET;
        } else {
            *result = TBCDRF_NOEDGES | TBCDRF_NOBACKGROUND;
        }
        *result |= CDRF_NEWFONT;
        return true;
    default:
        *result = CDRF_DODEFAULT;
        return true;
    }
}

void toolbar_theme_changed(void)
{
    /* the visual style draws its own text colour; unstyled, it takes ours */
    if (theme_dark())
        SetWindowTheme(T.wnd, L"", L"");
    else
        SetWindowTheme(T.wnd, NULL, NULL);
    apply_sizes(); /* the icons, in the new colours */
    InvalidateRect(T.wnd, NULL, TRUE);
}

/* The Log on button reads Log off while the setup password has been given. */
void toolbar_logged_on(bool on)
{
    if (!T.wnd)
        return;
    TBBUTTONINFOW bi = {0};
    bi.cbSize = sizeof bi;
    bi.dwMask = TBIF_TEXT;
    bi.pszText = (LPWSTR)(on ? trw(L"Log off") : trw(L"Log on"));
    SendMessageW(T.wnd, TB_SETBUTTONINFOW, IDM_LOGON, (LPARAM)&bi);
}
