/* Bookr GUI - dark mode (and the same code drawing light mode).
 *
 * Every dialog, including message boxes, is themed as it opens by a hook on
 * WM_INITDIALOG, so no dialog has to ask for it. How each kind of control
 * is darkened:
 *
 *   - colours the program chooses (dialog background, text, edit fields,
 *     list views, the menus, the status bar): set directly, on every
 *     Windows version;
 *   - Windows 10 1809 and later: Windows' own dark styles for buttons, scroll
 *     bars, combo boxes, list headers and tooltips, and a dark title bar;
 *   - controls Windows draws itself with no colour choice (check boxes,
 *     radio buttons, group boxes, date pickers; and on Windows 7 and 8 also
 *     push buttons and drop-down lists): drawn off screen with a light
 *     background, then the lightness of every pixel is flipped, so white
 *     becomes dark grey and black text becomes white while colours keep their
 *     hue.
 *
 * The choice is per computer (HKCU\Software\Bookr\DarkMode), on by
 * default, and off in a Windows high-contrast theme. */
#include "gui.h"

#include <stdlib.h>
#include <string.h>
#include <uxtheme.h>
#include <wchar.h>

#define REG_KEY L"Software\\Bookr"

/* ----------------------------------------------------------- the palette */

static const COLORREF k_dark[TC_COUNT] = {
    [TC_BG] = RGB(32, 32, 32),          [TC_FIELD] = RGB(45, 45, 45),
    [TC_PANEL] = RGB(43, 43, 43),       [TC_TEXT] = RGB(240, 240, 240),
    [TC_DIM] = RGB(150, 150, 150),      [TC_BORDER] = RGB(80, 80, 80),
    [TC_MENU] = RGB(43, 43, 43),        [TC_MENU_HOT] = RGB(70, 70, 70),
    [TC_PENDING] = RGB(34, 56, 96),     [TC_COMPLETED] = RGB(30, 80, 44),
    [TC_STOPPED] = RGB(112, 32, 36),   [TC_ACCENT] = RGB(122, 172, 240),
    [TC_WATERMARK] = RGB(120, 132, 142),
};

static struct {
    bool dark;
    bool win10;        /* Windows 10 1809+: its dark styles are there */
    bool new_titlebar; /* attribute 20 (build 18985+), else 19 */
    HBRUSH brush[TC_COUNT];
    COLORREF light[TC_COUNT];
    HHOOK hook;
    int suspended;        /* SHBrowseForFolder and the like: left alone */
    bool next_is_msgbox;  /* set by ui_msg */
    HWND inverting;       /* the control being drawn for lightness flipping */
    HFONT menu_font, check_font;
    UINT menu_font_dpi;
    /* undocumented uxtheme functions (Windows 10 1809+) */
    BOOL(WINAPI *allow_dark_window)(HWND, BOOL);
    int(WINAPI *set_app_mode)(int);
    BOOL(WINAPI *allow_dark_app)(BOOL); /* 1809 only */
    void(WINAPI *refresh_policy)(void);
    void(WINAPI *flush_menus)(void);
    HRESULT(WINAPI *dwm_set)(HWND, DWORD, LPCVOID, DWORD);
} T;

static bool high_contrast(void);

static void light_palette(void)
{
    bool contrast = high_contrast(); /* then every colour behind text is Windows' */
    T.light[TC_BG] = GetSysColor(COLOR_BTNFACE);
    T.light[TC_FIELD] = GetSysColor(COLOR_WINDOW);
    T.light[TC_PANEL] = contrast ? GetSysColor(COLOR_WINDOW) : RGB(236, 236, 236);
    T.light[TC_TEXT] = GetSysColor(COLOR_WINDOWTEXT);
    T.light[TC_DIM] = GetSysColor(COLOR_GRAYTEXT);
    T.light[TC_BORDER] = GetSysColor(COLOR_3DSHADOW);
    T.light[TC_MENU] = GetSysColor(COLOR_MENU);
    T.light[TC_MENU_HOT] = GetSysColor(COLOR_HIGHLIGHT);
    T.light[TC_PENDING] = RGB(204, 224, 255);
    T.light[TC_COMPLETED] = RGB(200, 240, 200);
    T.light[TC_ACCENT] = RGB(0, 84, 166);
    T.light[TC_STOPPED] = RGB(255, 200, 200);
    T.light[TC_WATERMARK] = contrast ? GetSysColor(COLOR_GRAYTEXT) : RGB(52, 64, 70);
}

bool theme_dark(void)
{
    return T.dark;
}

COLORREF theme_colour(theme_colour_id c)
{
    return T.dark ? k_dark[c] : T.light[c];
}

HBRUSH theme_brush(theme_colour_id c)
{
    if (!T.brush[c])
        T.brush[c] = CreateSolidBrush(theme_colour(c));
    return T.brush[c];
}

static void drop_brushes(void)
{
    for (int i = 0; i < TC_COUNT; i++) {
        if (T.brush[i])
            DeleteObject(T.brush[i]);
        T.brush[i] = NULL;
    }
}

/* Text colour that reads on a background. */
COLORREF theme_text_on(COLORREF bg)
{
    int lum = (GetRValue(bg) * 299 + GetGValue(bg) * 587 + GetBValue(bg) * 114) / 1000;
    return lum < 128 ? RGB(240, 240, 240) : RGB(0, 0, 0);
}

/* ------------------------------------------------- Windows' dark styles */

static FARPROC by_ordinal(HMODULE m, WORD ord)
{
    return GetProcAddress(m, MAKEINTRESOURCEA(ord));
}

static void load_win10(void)
{
    wchar_t compat[4];
    /* tests: BOOKR_THEME_COMPAT=1 draws as on Windows 7 */
    bool forced_old = GetEnvironmentVariableW(L"BOOKR_THEME_COMPAT", compat, 4) > 0;
    T.win10 = !forced_old && ui_windows_build_at_least(10, 17763);
    T.new_titlebar = ui_windows_build_at_least(10, 18985);
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (dwm)
        T.dwm_set = (HRESULT(WINAPI *)(HWND, DWORD, LPCVOID, DWORD))(void (*)(void))
            GetProcAddress(dwm, "DwmSetWindowAttribute");
    if (!T.win10)
        return;
    HMODULE ux = LoadLibraryExW(L"uxtheme.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux)
        ux = LoadLibraryW(L"uxtheme.dll");
    if (!ux) {
        T.win10 = false;
        return;
    }
    T.allow_dark_window = (BOOL(WINAPI *)(HWND, BOOL))(void (*)(void))by_ordinal(ux, 133);
    if (ui_windows_build_at_least(10, 18362))
        T.set_app_mode = (int(WINAPI *)(int))(void (*)(void))by_ordinal(ux, 135);
    else
        T.allow_dark_app = (BOOL(WINAPI *)(BOOL))(void (*)(void))by_ordinal(ux, 135);
    T.refresh_policy = (void(WINAPI *)(void))(void (*)(void))by_ordinal(ux, 104);
    T.flush_menus = (void(WINAPI *)(void))(void (*)(void))by_ordinal(ux, 136);
    if (!T.allow_dark_window)
        T.win10 = false;
}

static void set_app_mode(void)
{
    if (!T.win10)
        return;
    if (T.set_app_mode)
        T.set_app_mode(T.dark ? 2 /* force dark */ : 3 /* force light */);
    else if (T.allow_dark_app)
        T.allow_dark_app(T.dark);
    if (T.refresh_policy)
        T.refresh_policy();
    if (T.flush_menus)
        T.flush_menus();
}

static void win10_style(HWND h, const wchar_t *cls)
{
    if (!T.win10)
        return;
    T.allow_dark_window(h, T.dark);
    SetWindowTheme(h, T.dark ? cls : L"Explorer", NULL);
}

void theme_titlebar(HWND top)
{
    if (!T.dwm_set)
        return;
    BOOL on = T.dark;
    if (T.win10)
        T.allow_dark_window(top, on);
    if (FAILED(T.dwm_set(top, T.new_titlebar ? 20 : 19, &on, sizeof on)) && T.new_titlebar)
        T.dwm_set(top, 19, &on, sizeof on);
}

/* ------------------------------------------- flipping lightness (Win 7) */

/* Lightness inversion that keeps hue and saturation: adding the same d to
 * each channel turns max+min into 255-(max+min). */
static void flip_pixels(unsigned char *p, size_t n, int lift)
{
    for (size_t i = 0; i < n; i++, p += 4) {
        int b = p[0], g = p[1], r = p[2];
        int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
        int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
        int d = 255 - (mx + mn);
        int c[3] = {b + d, g + d, r + d};
        for (int k = 0; k < 3; k++) {
            int v = c[k] < 0 ? 0 : c[k] > 255 ? 255 : c[k];
            if (lift) /* raise black to the field colour, keep white white */
                v = v + lift * (255 - v) / 255;
            p[k] = (unsigned char)v;
        }
    }
}

/* What the control paints on before flipping: the flipped dialog colour. */
static COLORREF unflipped_bg(void)
{
    unsigned char px[4] = {GetBValue(k_dark[TC_BG]), GetGValue(k_dark[TC_BG]),
                           GetRValue(k_dark[TC_BG]), 0};
    flip_pixels(px, 1, 0);
    return RGB(px[2], px[1], px[0]);
}

static HBRUSH unflipped_brush(void)
{
    static HBRUSH b;
    if (!b)
        b = CreateSolidBrush(unflipped_bg());
    return b;
}

#define FLIP_SUBCLASS 0x57544631 /* "WTF1" */

static LRESULT CALLBACK flip_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id,
                                  DWORD_PTR lift)
{
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        if (!T.dark)
            break;
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        int w = rc.right, ht = rc.bottom;
        if (w > 0 && ht > 0) {
            BITMAPINFO bi = {0};
            bi.bmiHeader.biSize = sizeof bi.bmiHeader;
            bi.bmiHeader.biWidth = w;
            bi.bmiHeader.biHeight = -ht;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            void *bits = NULL;
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
            if (mem && bmp) {
                HBITMAP old = SelectObject(mem, bmp);
                HBRUSH bg = unflipped_brush();
                FillRect(mem, &rc, bg);
                /* a sentinel pixel tells whether WM_PRINTCLIENT drew anything */
                SetPixel(mem, w / 2, ht / 2, RGB(255, 0, 255));
                HWND was = T.inverting;
                T.inverting = h;
                DefSubclassProc(h, WM_PRINTCLIENT, (WPARAM)mem, PRF_CLIENT | PRF_ERASEBKGND);
                if (GetPixel(mem, w / 2, ht / 2) == RGB(255, 0, 255)) {
                    FillRect(mem, &rc, bg);
                    DefSubclassProc(h, WM_PAINT, (WPARAM)mem, 0);
                }
                T.inverting = was;
                GdiFlush();
                flip_pixels(bits, (size_t)w * (size_t)ht, (int)lift);
                BitBlt(dc, 0, 0, w, ht, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old);
            }
            if (bmp)
                DeleteObject(bmp);
            if (mem)
                DeleteDC(mem);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_NCDESTROY:
        RemoveWindowSubclass(h, flip_proc, id);
        break;
    default:
        break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

static void flip(HWND h, int lift)
{
    SetWindowSubclass(h, flip_proc, FLIP_SUBCLASS, (DWORD_PTR)lift);
}

/* -------------------------------------------------------------- controls */

static bool cls_is(HWND h, const wchar_t *name)
{
    wchar_t cls[64];
    return GetClassNameW(h, cls, 64) && _wcsicmp(cls, name) == 0;
}

#define EDIT_SUBCLASS 0x57544544 /* "WTED" */

/* Windows 7 draws edit borders in light colours: paint them over. */
static LRESULT CALLBACK edit_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id,
                                  DWORD_PTR ref)
{
    (void)ref;
    if (msg == WM_NCPAINT && T.dark) {
        LRESULT r = DefSubclassProc(h, msg, wp, lp);
        RECT wr, cr;
        GetWindowRect(h, &wr);
        GetClientRect(h, &cr);
        MapWindowPoints(h, NULL, (POINT *)&cr, 2);
        int left = cr.left - wr.left, top = cr.top - wr.top;
        int border = left < top ? left : top;
        if (border > 0) {
            HDC dc = GetWindowDC(h);
            RECT f = {0, 0, wr.right - wr.left, wr.bottom - wr.top};
            for (int i = 0; i < border; i++) {
                FrameRect(dc, &f, theme_brush(i == 0 ? TC_BORDER : TC_FIELD));
                InflateRect(&f, -1, -1);
            }
            ReleaseDC(h, dc);
        }
        return r;
    }
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(h, edit_proc, id);
    return DefSubclassProc(h, msg, wp, lp);
}

#define LV_SUBCLASS 0x57544C56 /* "WTLV" */

/* Light header text on Windows' dark list header. */
static LRESULT CALLBACK lv_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id,
                                DWORD_PTR ref)
{
    (void)ref;
    if (msg == WM_NOTIFY && T.dark && T.win10) {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->code == NM_CUSTOMDRAW && nm->hwndFrom == ListView_GetHeader(h)) {
            NMCUSTOMDRAW *cd = (NMCUSTOMDRAW *)lp;
            if (cd->dwDrawStage == CDDS_PREPAINT)
                return CDRF_NOTIFYITEMDRAW;
            if (cd->dwDrawStage == CDDS_ITEMPREPAINT) {
                SetTextColor(cd->hdc, theme_colour(TC_TEXT));
                return CDRF_DODEFAULT;
            }
        }
    }
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(h, lv_proc, id);
    return DefSubclassProc(h, msg, wp, lp);
}

void theme_listview(HWND lv)
{
    if (!T.dark)
        return;
    ListView_SetBkColor(lv, theme_colour(TC_FIELD));
    ListView_SetTextBkColor(lv, theme_colour(TC_FIELD));
    ListView_SetTextColor(lv, theme_colour(TC_TEXT));
    win10_style(lv, L"DarkMode_Explorer");
    HWND hdr = ListView_GetHeader(lv);
    if (hdr && T.win10) {
        T.allow_dark_window(hdr, TRUE);
        SetWindowTheme(hdr, L"DarkMode_ItemsView", NULL);
    }
    SetWindowSubclass(lv, lv_proc, LV_SUBCLASS, 0);
}

static void theme_control(HWND c)
{
    LONG style = GetWindowLongW(c, GWL_STYLE);
    if (cls_is(c, L"Button")) {
        LONG type = style & BS_TYPEMASK;
        if (type == BS_OWNERDRAW)
            return;
        if (type == BS_PUSHBUTTON || type == BS_DEFPUSHBUTTON) {
            if (T.win10)
                win10_style(c, L"DarkMode_Explorer");
            else
                flip(c, GetRValue(k_dark[TC_FIELD]));
        } else {
            flip(c, 0); /* check boxes, radio buttons, group boxes */
        }
    } else if (cls_is(c, L"Edit")) {
        win10_style(c, (style & ES_MULTILINE) ? L"DarkMode_Explorer" : L"DarkMode_CFD");
        if (!T.win10 || (style & ES_MULTILINE)) {
            SetWindowSubclass(c, edit_proc, EDIT_SUBCLASS, 0);
            SetWindowPos(c, NULL, 0, 0, 0, 0,
                         SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    } else if (cls_is(c, L"ComboBox")) {
        if (T.win10) {
            win10_style(c, L"DarkMode_CFD");
            COMBOBOXINFO ci = {0};
            ci.cbSize = sizeof ci;
            if (GetComboBoxInfo(c, &ci) && ci.hwndList)
                win10_style(ci.hwndList, L"DarkMode_Explorer");
        } else if ((style & 3) == CBS_DROPDOWNLIST) {
            flip(c, GetRValue(k_dark[TC_FIELD]));
        }
    } else if (cls_is(c, L"SysListView32")) {
        theme_listview(c);
    } else if (cls_is(c, L"SysDateTimePick32")) {
        flip(c, GetRValue(k_dark[TC_FIELD]));
    } else if (cls_is(c, L"ListBox")) {
        win10_style(c, L"DarkMode_Explorer");
    }
}

static BOOL CALLBACK theme_child(HWND c, LPARAM lp)
{
    (void)lp;
    theme_control(c);
    return TRUE;
}

/* The drop-down calendar of a date picker: unthemed, so it takes colours. */
static void theme_calendar(HWND dtp)
{
    HWND mc = (HWND)SendMessageW(dtp, DTM_GETMONTHCAL, 0, 0);
    if (!mc)
        return;
    SetWindowTheme(mc, L"", L"");
    MonthCal_SetColor(mc, MCSC_BACKGROUND, theme_colour(TC_FIELD));
    MonthCal_SetColor(mc, MCSC_MONTHBK, theme_colour(TC_FIELD));
    MonthCal_SetColor(mc, MCSC_TEXT, theme_colour(TC_TEXT));
    MonthCal_SetColor(mc, MCSC_TITLEBK, theme_colour(TC_MENU_HOT));
    MonthCal_SetColor(mc, MCSC_TITLETEXT, theme_colour(TC_TEXT));
    MonthCal_SetColor(mc, MCSC_TRAILINGTEXT, theme_colour(TC_DIM));
    RECT r;
    if (MonthCal_GetMinReqRect(mc, &r)) { /* the classic calendar is a different size */
        HWND drop = GetParent(mc);
        RECT wr, cr;
        GetWindowRect(drop, &wr);
        GetClientRect(drop, &cr);
        int fw = (wr.right - wr.left) - cr.right, fh = (wr.bottom - wr.top) - cr.bottom;
        SetWindowPos(drop, NULL, 0, 0, r.right + fw, r.bottom + fh,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(mc, NULL, 0, 0, r.right, r.bottom, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

/* --------------------------------------------------------------- dialogs */

#define DLG_SUBCLASS 0x57544447 /* "WTDG" */
#define MSGBOX_FLAG 1

static bool system_brush(HBRUSH b)
{
    return !b || b == GetSysColorBrush(COLOR_BTNFACE) || b == GetSysColorBrush(COLOR_WINDOW) ||
           b == GetSysColorBrush(COLOR_3DFACE);
}

static LRESULT ctlcolor(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    LRESULT r = DefSubclassProc(dlg, msg, wp, lp);
    if (!T.dark || !system_brush((HBRUSH)r))
        return r; /* the dialog chose its own colours */
    HDC dc = (HDC)wp;
    HWND c = (HWND)lp;
    if (T.inverting && (T.inverting == c || IsChild(T.inverting, c))) {
        SetTextColor(dc, RGB(0, 0, 0));
        SetBkColor(dc, unflipped_bg());
        return (LRESULT)unflipped_brush();
    }
    bool field = msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORLISTBOX ||
                 (msg == WM_CTLCOLORSTATIC && cls_is(c, L"Edit"));
    SetTextColor(dc, theme_colour(IsWindowEnabled(c) ? TC_TEXT : TC_DIM));
    SetBkColor(dc, theme_colour(field ? TC_FIELD : TC_BG));
    return (LRESULT)theme_brush(field ? TC_FIELD : TC_BG);
}

static LRESULT CALLBACK dlg_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id,
                                 DWORD_PTR flags)
{
    switch (msg) {
    case WM_CTLCOLORDLG:
        if (!T.dark)
            break;
        return (LRESULT)(T.inverting ? unflipped_brush() : theme_brush(TC_BG));
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
        return ctlcolor(dlg, msg, wp, lp);
    case WM_ERASEBKGND:
        if (!T.dark)
            break;
        if (T.inverting) { /* a flipped control asking for its parent's background */
            RECT rc;
            GetClientRect(dlg, &rc);
            FillRect((HDC)wp, &rc, unflipped_brush());
            return 1;
        }
        break;
    case WM_PAINT:
        /* message boxes paint a light panel behind their buttons */
        if (T.dark && (flags & MSGBOX_FLAG)) {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(dlg, &ps);
            FillRect(dc, &ps.rcPaint, theme_brush(TC_BG));
            EndPaint(dlg, &ps);
            return 0;
        }
        break;
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (T.dark && nm->code == DTN_DROPDOWN)
            theme_calendar(nm->hwndFrom);
        break;
    }
    case WM_NCDESTROY:
        RemoveWindowSubclass(dlg, dlg_proc, id);
        break;
    default:
        break;
    }
    return DefSubclassProc(dlg, msg, wp, lp);
}

static void theme_dialog(HWND dlg, bool msgbox)
{
    theme_titlebar(dlg);
    SetWindowSubclass(dlg, dlg_proc, DLG_SUBCLASS, msgbox ? MSGBOX_FLAG : 0);
    EnumChildWindows(dlg, theme_child, 0);
}

static LRESULT CALLBACK hook_proc(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_ACTION) {
        const CWPRETSTRUCT *r = (const CWPRETSTRUCT *)lp;
        if (r->message == WM_INITDIALOG && cls_is(r->hwnd, L"#32770")) {
            bool msgbox = T.next_is_msgbox;
            T.next_is_msgbox = false;
            if (T.dark && !T.suspended)
                theme_dialog(r->hwnd, msgbox);
        }
    }
    return CallNextHookEx(T.hook, code, wp, lp);
}

void theme_suspend(bool on)
{
    T.suspended += on ? 1 : -1;
}

void theme_before_msgbox(void)
{
    T.next_is_msgbox = true;
}

/* ----------------------------------------------------------------- menus */

typedef struct {
    wchar_t *label;
    wchar_t *accel; /* after the tab, or NULL */
    bool bar;
} menu_item;

static void menu_fonts(HWND w)
{
    UINT dpi = ui_dpi(w);
    if (T.menu_font && T.menu_font_dpi == dpi)
        return;
    if (T.menu_font)
        DeleteObject(T.menu_font);
    if (T.check_font)
        DeleteObject(T.check_font);
    LOGFONTW lf;
    ui_menu_logfont(w, &lf);
    T.menu_font = CreateFontIndirectW(&lf);
    LOGFONTW m = {0};
    m.lfHeight = lf.lfHeight;
    m.lfCharSet = SYMBOL_CHARSET;
    wcscpy(m.lfFaceName, L"Marlett"); /* "a" is a check mark on every Windows */
    T.check_font = CreateFontIndirectW(&m);
    T.menu_font_dpi = dpi;
}

static void own_items(HMENU m, bool bar)
{
    int n = GetMenuItemCount(m);
    for (int i = 0; i < n; i++) {
        wchar_t text[128] = L"";
        MENUITEMINFOW mi = {0};
        mi.cbSize = sizeof mi;
        mi.fMask = MIIM_FTYPE | MIIM_STRING | MIIM_SUBMENU | MIIM_DATA;
        mi.dwTypeData = text;
        mi.cch = 127;
        if (!GetMenuItemInfoW(m, (UINT)i, TRUE, &mi))
            continue;
        if (mi.hSubMenu)
            own_items(mi.hSubMenu, false);
        if (mi.fType & MFT_OWNERDRAW)
            continue;
        menu_item *it = calloc(1, sizeof *it);
        if (!it)
            continue;
        it->bar = bar;
        if (!(mi.fType & MFT_SEPARATOR)) {
            wchar_t *tab = wcschr(text, L'\t');
            if (tab) {
                *tab = 0;
                it->accel = _wcsdup(tab + 1);
            }
            it->label = _wcsdup(text);
        }
        MENUITEMINFOW set = {0};
        set.cbSize = sizeof set;
        set.fMask = MIIM_FTYPE | MIIM_DATA;
        set.fType = mi.fType | MFT_OWNERDRAW;
        set.dwItemData = (ULONG_PTR)it;
        SetMenuItemInfoW(m, (UINT)i, TRUE, &set);
    }
}

static void menu_backgrounds(HMENU bar)
{
    MENUINFO mi = {0};
    mi.cbSize = sizeof mi;
    mi.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS;
    mi.hbrBack = theme_brush(TC_MENU);
    SetMenuInfo(bar, &mi);
    MENUINFO top = {0};
    top.cbSize = sizeof top;
    top.fMask = MIM_BACKGROUND;
    top.hbrBack = theme_brush(TC_BG);
    SetMenuInfo(bar, &top);
}

void theme_menu(HWND w)
{
    HMENU bar = GetMenu(w);
    if (!bar)
        return;
    menu_fonts(w);
    own_items(bar, true);
    menu_backgrounds(bar);
    DrawMenuBar(w);
}

static bool measure_menu(HWND w, MEASUREITEMSTRUCT *mi)
{
    const menu_item *it = (const menu_item *)mi->itemData;
    if (!it)
        return false;
    menu_fonts(w);
    if (!it->label) { /* separator */
        mi->itemWidth = 0;
        mi->itemHeight = (UINT)ui_scale(w, 7);
        return true;
    }
    HDC dc = GetDC(w);
    HFONT old = SelectObject(dc, T.menu_font);
    RECT r = {0, 0, 0, 0};
    DrawTextW(dc, it->label, -1, &r, DT_SINGLELINE | DT_CALCRECT);
    int width = r.right, height = r.bottom;
    if (it->accel) {
        RECT a = {0, 0, 0, 0};
        DrawTextW(dc, it->accel, -1, &a, DT_SINGLELINE | DT_CALCRECT);
        width += ui_scale(w, 36) + a.right;
    }
    SelectObject(dc, old);
    ReleaseDC(w, dc);
    if (it->bar) {
        mi->itemWidth = (UINT)(width + ui_scale(w, 6));
        mi->itemHeight = (UINT)(height + ui_scale(w, 4));
    } else {
        mi->itemWidth = (UINT)(width + ui_scale(w, 48));
        mi->itemHeight = (UINT)(height + ui_scale(w, 9));
    }
    return true;
}

static bool draw_menu(HWND w, const DRAWITEMSTRUCT *di)
{
    const menu_item *it = (const menu_item *)di->itemData;
    if (!it)
        return false;
    menu_fonts(w);
    HDC dc = di->hDC;
    RECT r = di->rcItem;
    bool hot = (di->itemState & (ODS_SELECTED | ODS_HOTLIGHT)) != 0;
    bool grey = (di->itemState & (ODS_GRAYED | ODS_DISABLED)) != 0;
    COLORREF bg = hot && !grey ? theme_colour(TC_MENU_HOT)
                               : theme_colour(it->bar ? TC_BG : TC_MENU);
    HBRUSH b = CreateSolidBrush(bg);
    FillRect(dc, &r, b);
    DeleteObject(b);
    if (!it->label) {
        RECT line = {r.left + ui_scale(w, 8), (r.top + r.bottom) / 2, r.right - ui_scale(w, 8),
                     (r.top + r.bottom) / 2 + 1};
        FillRect(dc, &line, theme_brush(TC_BORDER));
        return true;
    }
    SetBkMode(dc, TRANSPARENT);
    COLORREF text = grey ? theme_colour(TC_DIM)
                    : hot && !T.dark && !it->bar ? GetSysColor(COLOR_HIGHLIGHTTEXT)
                    : hot && !T.dark ? GetSysColor(COLOR_HIGHLIGHTTEXT)
                                     : theme_colour(TC_TEXT);
    SetTextColor(dc, text);
    HFONT old = SelectObject(dc, T.menu_font);
    UINT prefix = (di->itemState & ODS_NOACCEL) ? DT_HIDEPREFIX : 0;
    if (it->bar) {
        DrawTextW(dc, it->label, -1, &r, DT_SINGLELINE | DT_CENTER | DT_VCENTER | prefix);
    } else {
        RECT t = r;
        t.left += ui_scale(w, 28);
        t.right -= ui_scale(w, 16);
        DrawTextW(dc, it->label, -1, &t, DT_SINGLELINE | DT_LEFT | DT_VCENTER | prefix);
        if (it->accel)
            DrawTextW(dc, it->accel, -1, &t, DT_SINGLELINE | DT_RIGHT | DT_VCENTER | DT_NOPREFIX);
        if (di->itemState & ODS_CHECKED) {
            SelectObject(dc, T.check_font);
            RECT c = r;
            c.right = c.left + ui_scale(w, 26);
            DrawTextW(dc, L"a", 1, &c, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
        }
    }
    SelectObject(dc, old);
    return true;
}

/* The light line Windows draws under the menu bar. */
static void cover_menu_line(HWND w)
{
    if (!T.dark)
        return;
    MENUBARINFO mbi = {0};
    mbi.cbSize = sizeof mbi;
    if (!GetMenuBarInfo(w, OBJID_MENU, 0, &mbi))
        return;
    RECT wr;
    GetWindowRect(w, &wr);
    RECT line = mbi.rcBar;
    OffsetRect(&line, -wr.left, -wr.top);
    line.top = line.bottom;
    line.bottom = line.top + 1;
    HDC dc = GetWindowDC(w);
    FillRect(dc, &line, theme_brush(TC_BG));
    ReleaseDC(w, dc);
}

bool theme_main_message(HWND w, UINT msg, WPARAM wp, LPARAM lp, LRESULT *result)
{
    switch (msg) {
    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT *mi = (MEASUREITEMSTRUCT *)lp;
        if (mi->CtlType == ODT_MENU && measure_menu(w, mi)) {
            *result = TRUE;
            return true;
        }
        return false;
    }
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT *di = (const DRAWITEMSTRUCT *)lp;
        if (di->CtlType == ODT_MENU && draw_menu(w, di)) {
            *result = TRUE;
            return true;
        }
        return false;
    }
    case WM_NCPAINT:
    case WM_NCACTIVATE:
        *result = DefWindowProcW(w, msg, wp, lp);
        cover_menu_line(w);
        return true;
    case WM_DPICHANGED:
        menu_fonts(w);
        return false;
    default:
        return false;
    }
}

/* ------------------------------------------------------------- start up */

static bool high_contrast(void)
{
    HIGHCONTRASTW hc = {0};
    hc.cbSize = sizeof hc;
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) &&
           (hc.dwFlags & HCF_HIGHCONTRASTON);
}

static bool saved_choice(void)
{
    DWORD v = 1, sz = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, REG_KEY, L"DarkMode", RRF_RT_REG_DWORD, NULL, &v,
                     &sz) != ERROR_SUCCESS)
        v = 1; /* dark unless switched off */
    return v != 0;
}

void theme_init(void)
{
    light_palette();
    load_win10();
    T.dark = saved_choice() && !high_contrast();
    set_app_mode();
    T.hook = SetWindowsHookExW(WH_CALLWNDPROCRET, hook_proc, NULL, GetCurrentThreadId());
}

void theme_shutdown(void)
{
    if (T.hook)
        UnhookWindowsHookEx(T.hook);
    T.hook = NULL;
    drop_brushes();
}

bool theme_set_dark(bool dark)
{
    if (dark && high_contrast())
        return false;
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) ==
        ERROR_SUCCESS) {
        DWORD v = dark;
        RegSetValueExW(k, L"DarkMode", 0, REG_DWORD, (const BYTE *)&v, sizeof v);
        RegCloseKey(k);
    }
    T.dark = dark;
    light_palette();
    drop_brushes();
    set_app_mode();
    return true;
}

void theme_refresh_menu(HWND w)
{
    HMENU bar = GetMenu(w);
    if (bar)
        menu_backgrounds(bar);
    DrawMenuBar(w);
    SetWindowPos(w, NULL, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}
