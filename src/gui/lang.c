/* Bookr GUI - the program's language.
 *
 * The language is chosen per PC (Setup > Language) and kept in the
 * registry; the first time, Bookr picks Windows' own language if it has it.
 * The language files are built into Bookr.exe. Windows (dialogs) and the
 * menu are translated as they appear, so the .rc files stay in English;
 * text the code shows goes through TR(), or trw() for wide strings. */
#include "gui.h"
#include "i18n.h"
#include "strutil.h"

#include <stdlib.h>
#include <string.h>

#define REG_KEY L"Software\\Bookr"

static HHOOK s_hook;

/* Wide translations, made once each and kept. */
typedef struct wcache {
    const char *key; /* the translation's UTF-8, stable while loaded */
    wchar_t *w;
    struct wcache *next;
} wcache;
static wcache *s_wide[64];

const wchar_t *trw(const wchar_t *en)
{
    if (!en || !*en || !wt_lang_code()[0])
        return en;
    char *u = ui_utf8(en);
    const char *t = wt_tr(u);
    if (t == u) {
        free(u);
        return en;
    }
    free(u);
    size_t h = ((uintptr_t)t >> 3) % 64;
    for (wcache *c = s_wide[h]; c; c = c->next)
        if (c->key == t)
            return c->w;
    wcache *c = malloc(sizeof *c);
    if (!c)
        return en;
    c->key = t;
    c->w = ui_wide(t);
    c->next = s_wide[h];
    s_wide[h] = c;
    return c->w;
}

/* A control's text, translated in place. "Label\tShortcut" keeps the
 * shortcut as it is. */
static void translate_text(HWND w)
{
    int n = GetWindowTextLengthW(w);
    if (n <= 0 || n > 2000)
        return;
    wchar_t *buf = malloc(((size_t)n + 1) * sizeof *buf);
    if (!buf)
        return;
    GetWindowTextW(w, buf, n + 1);
    const wchar_t *t = trw(buf);
    if (t != buf)
        SetWindowTextW(w, t);
    free(buf);
}

/* ---- Making translated text fit ----
 * Translations are often longer than the English the window was laid out
 * for. A label or button that is now too narrow grows into the free space
 * beside it; only if there is not enough does its text get a little
 * smaller (never below three quarters of its size). */

typedef struct { HFONT base; int pct; HFONT f; } small_font;
static small_font s_small[32];
static int s_nsmall;

static HFONT smaller_font(HFONT base, int pct)
{
    for (int i = 0; i < s_nsmall; i++)
        if (s_small[i].base == base && s_small[i].pct == pct)
            return s_small[i].f;
    LOGFONTW lf;
    if (!GetObjectW(base ? base : GetStockObject(DEFAULT_GUI_FONT), sizeof lf, &lf))
        return NULL;
    lf.lfHeight = lf.lfHeight * pct / 100;
    lf.lfWidth = 0;
    HFONT f = CreateFontIndirectW(&lf);
    if (f && s_nsmall < 32) {
        s_small[s_nsmall].base = base;
        s_small[s_nsmall].pct = pct;
        s_small[s_nsmall].f = f;
        s_nsmall++;
    }
    return f;
}

typedef struct { HWND w; RECT r; bool group; } child_rect;
typedef struct { HWND dlg; child_rect *c; int n, cap; } child_list;

static BOOL CALLBACK collect_child(HWND w, LPARAM lp)
{
    child_list *l = (child_list *)lp;
    if (GetParent(w) != l->dlg)
        return TRUE;
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 64;
        child_rect *c = realloc(l->c, (size_t)cap * sizeof *c);
        if (!c)
            return FALSE;
        l->c = c;
        l->cap = cap;
    }
    child_rect *c = &l->c[l->n++];
    c->w = w;
    GetWindowRect(w, &c->r);
    MapWindowPoints(NULL, l->dlg, (POINT *)&c->r, 2);
    wchar_t cls[16];
    GetClassNameW(w, cls, 16);
    c->group = _wcsicmp(cls, L"Button") == 0 &&
               (GetWindowLongW(w, GWL_STYLE) & BS_TYPEMASK) == BS_GROUPBOX;
    return TRUE;
}

/* The width the control's text needs, or 0 if it is not one to fit. */
static int needed_width(HWND w, HFONT font, int *align)
{
    wchar_t cls[16];
    GetClassNameW(w, cls, 16);
    LONG style = GetWindowLongW(w, GWL_STYLE);
    int pad;
    *align = 0; /* 0 left, 1 right, 2 centre */
    if (_wcsicmp(cls, L"Static") == 0) {
        LONG t = style & SS_TYPEMASK;
        if (t != SS_LEFT && t != SS_RIGHT && t != SS_CENTER && t != SS_LEFTNOWORDWRAP &&
            t != SS_SIMPLE)
            return 0;
        pad = 2;
        *align = t == SS_RIGHT ? 1 : t == SS_CENTER ? 2 : 0;
    } else if (_wcsicmp(cls, L"Button") == 0) {
        LONG t = style & BS_TYPEMASK;
        if (t == BS_CHECKBOX || t == BS_AUTOCHECKBOX || t == BS_RADIOBUTTON ||
            t == BS_AUTORADIOBUTTON || t == BS_3STATE || t == BS_AUTO3STATE)
            pad = GetSystemMetrics(SM_CXMENUCHECK) + 8;
        else if (t == BS_PUSHBUTTON || t == BS_DEFPUSHBUTTON) {
            pad = 14;
            *align = 2;
        } else
            return 0; /* group boxes, owner-drawn */
        if (style & BS_MULTILINE)
            return 0;
    } else
        return 0;
    int len = GetWindowTextLengthW(w);
    if (len <= 0 || len > 500)
        return 0;
    wchar_t buf[512];
    GetWindowTextW(w, buf, 512);
    if (wcschr(buf, L'\n'))
        return 0;
    HDC dc = GetDC(w);
    HGDIOBJ old = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    RECT r = {0, 0, 0, 0};
    DrawTextW(dc, buf, -1, &r, DT_CALCRECT | DT_SINGLELINE);
    TEXTMETRICW tm;
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, old);
    ReleaseDC(w, dc);
    /* a label two or more lines tall wraps instead */
    RECT cr;
    GetClientRect(w, &cr);
    if (_wcsicmp(cls, L"Static") == 0 && cr.bottom >= tm.tmHeight * 2)
        return 0;
    return r.right + pad;
}

static void fit_one(HWND dlg, child_list *l, int i)
{
    child_rect *me = &l->c[i];
    HFONT font = (HFONT)SendMessageW(me->w, WM_GETFONT, 0, 0);
    int align;
    int need = needed_width(me->w, font, &align);
    RECT r = me->r;
    int have = r.right - r.left;
    if (need <= have)
        return;
    RECT client;
    GetClientRect(dlg, &client);
    int lo = 4, hi = client.right - 4;
    for (int j = 0; j < l->n; j++) {
        if (j == i)
            continue;
        RECT s = l->c[j].r;
        if (l->c[j].group) {
            /* the box it sits in */
            if (s.left <= r.left && s.right >= r.right && s.top <= r.top && s.bottom >= r.bottom) {
                if (s.right - 6 < hi)
                    hi = s.right - 6;
                if (s.left + 6 > lo)
                    lo = s.left + 6;
            }
            continue;
        }
        if (s.top >= r.bottom || s.bottom <= r.top || !(GetWindowLongW(l->c[j].w, GWL_STYLE) & WS_VISIBLE))
            continue;
        if (s.left >= r.right - 1 && s.left - 4 < hi)
            hi = s.left - 4;
        if (s.right <= r.left + 1 && s.right + 4 > lo)
            lo = s.right + 4;
    }
    if (hi < r.right)
        hi = r.right;
    if (lo > r.left)
        lo = r.left;
    int extra = need - have;
    if (align == 1) { /* right-aligned: grow left first */
        int g = r.left - lo < extra ? r.left - lo : extra;
        r.left -= g, extra -= g;
        g = hi - r.right < extra ? hi - r.right : extra;
        r.right += g, extra -= g;
    } else if (align == 2) { /* centred: both ways */
        int g = hi - r.right < extra / 2 ? hi - r.right : extra / 2;
        r.right += g, extra -= g;
        g = r.left - lo < extra ? r.left - lo : extra;
        r.left -= g, extra -= g;
        g = hi - r.right < extra ? hi - r.right : extra;
        r.right += g, extra -= g;
    } else {
        int g = hi - r.right < extra ? hi - r.right : extra;
        r.right += g, extra -= g;
    }
    /* still short: move the field beside a label to the right, or narrow it */
    if (extra > 0 && align == 0) {
        int nb = -1;
        for (int j = 0; j < l->n; j++) {
            RECT s = l->c[j].r;
            if (j == i || l->c[j].group || s.top >= r.bottom || s.bottom <= r.top || s.left < r.right - 1)
                continue;
            if (nb < 0 || s.left < l->c[nb].r.left)
                nb = j;
        }
        wchar_t cls[32] = L"";
        if (nb >= 0)
            GetClassNameW(l->c[nb].w, cls, 32);
        bool field = _wcsicmp(cls, L"Edit") == 0 || _wcsicmp(cls, L"ComboBox") == 0 ||
                     _wcsicmp(cls, L"SysDateTimePick32") == 0;
        if (field) {
            RECT n = l->c[nb].r;
            int hi2 = hi > n.right ? hi : client.right - 4;
            if (hi2 > client.right - 4)
                hi2 = client.right - 4;
            for (int j = 0; j < l->n; j++) {
                RECT s = l->c[j].r;
                if (j == nb || j == i || s.top >= n.bottom || s.bottom <= n.top)
                    continue;
                if (l->c[j].group) {
                    if (s.left <= n.left && s.right >= n.right && s.top <= n.top && s.bottom >= n.bottom &&
                        s.right - 6 < hi2)
                        hi2 = s.right - 6;
                    continue;
                }
                if (s.left >= n.right - 1 && s.left - 4 < hi2)
                    hi2 = s.left - 4;
                wchar_t c2[32];
                GetClassNameW(l->c[j].w, c2, 32);
                if (_wcsicmp(c2, L"msctls_updown32") == 0 && s.left <= n.right + 2 && s.right >= n.left)
                    hi2 = n.right; /* a spin box is attached: leave it */
            }
            int shift = hi2 - n.right < extra ? hi2 - n.right : extra;
            if (shift < 0)
                shift = 0;
            int w = n.right - n.left;
            int narrow = _wcsicmp(cls, L"SysDateTimePick32") == 0 ? 0 : w / 3;
            if (narrow > extra - shift)
                narrow = extra - shift;
            if (shift + narrow > 0) {
                n.left += shift + narrow;
                n.right += shift;
                SetWindowPos(l->c[nb].w, NULL, n.left, n.top, n.right - n.left, n.bottom - n.top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
                l->c[nb].r = n;
                r.right += shift + narrow;
                extra -= shift + narrow;
            }
        }
    }
    if (r.left != me->r.left || r.right != me->r.right) {
        SetWindowPos(me->w, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        me->r = r;
    }
    if (extra > 0) {
        int pct = (r.right - r.left) * 100 / need;
        if (pct < 75)
            pct = 75;
        HFONT f = smaller_font(font, pct);
        if (f)
            SendMessageW(me->w, WM_SETFONT, (WPARAM)f, TRUE);
    }
}

static void fit_window(HWND dlg)
{
    child_list l = {dlg, NULL, 0, 0};
    EnumChildWindows(dlg, collect_child, (LPARAM)&l);
    for (int i = 0; i < l.n; i++)
        fit_one(dlg, &l, i);
    free(l.c);
}

static BOOL CALLBACK translate_child(HWND w, LPARAM lp)
{
    (void)lp;
    wchar_t cls[32];
    GetClassNameW(w, cls, 32);
    /* labels, buttons, tick boxes and group boxes; never edit boxes, which
     * hold the user's data by now */
    if (_wcsicmp(cls, L"Static") == 0 || _wcsicmp(cls, L"Button") == 0)
        translate_text(w);
    return TRUE;
}

void lang_window(HWND dlg)
{
    if (!wt_lang_code()[0])
        return;
    translate_text(dlg);
    EnumChildWindows(dlg, translate_child, 0);
    fit_window(dlg);
}

static LRESULT CALLBACK hook_proc(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_ACTION) {
        const CWPRETSTRUCT *r = (const CWPRETSTRUCT *)lp;
        if (r->message == WM_INITDIALOG) {
            wchar_t cls[16];
            GetClassNameW(r->hwnd, cls, 16);
            /* a window that translated itself early (Settings) sets BookrLangDone */
            if (wcscmp(cls, L"#32770") == 0 && !GetPropW(r->hwnd, L"BookrLangDone"))
                lang_window(r->hwnd);
        }
    }
    return CallNextHookEx(s_hook, code, wp, lp);
}

void lang_menu(HMENU m)
{
    if (!m || !wt_lang_code()[0])
        return;
    int count = GetMenuItemCount(m);
    for (int i = 0; i < count; i++) {
        wchar_t buf[256];
        MENUITEMINFOW mi = {0};
        mi.cbSize = sizeof mi;
        mi.fMask = MIIM_STRING | MIIM_SUBMENU | MIIM_FTYPE;
        mi.dwTypeData = buf;
        mi.cch = 256;
        if (!GetMenuItemInfoW(m, (UINT)i, TRUE, &mi))
            continue;
        if (mi.hSubMenu)
            lang_menu(mi.hSubMenu);
        if ((mi.fType & MFT_SEPARATOR) || !buf[0])
            continue;
        wchar_t *tab = wcschr(buf, L'\t');
        wchar_t accel[64] = L"";
        if (tab) {
            wcsncpy(accel, tab, 63);
            accel[63] = 0;
            *tab = 0;
        }
        const wchar_t *t = trw(buf);
        if (t == buf)
            continue;
        wchar_t out[320];
        _snwprintf(out, 320, L"%ls%ls", t, accel);
        out[319] = 0;
        MENUITEMINFOW set = {0};
        set.cbSize = sizeof set;
        set.fMask = MIIM_STRING;
        set.dwTypeData = out;
        SetMenuItemInfoW(m, (UINT)i, TRUE, &set);
    }
}

/* The saved choice: a code, or NULL if none was ever made. */
static bool saved_code(char out[8])
{
    wchar_t v[8];
    DWORD sz = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, REG_KEY, L"Language", RRF_RT_REG_SZ, NULL, v, &sz) !=
        ERROR_SUCCESS)
        return false;
    WideCharToMultiByte(CP_UTF8, 0, v, -1, out, 8, NULL, NULL);
    return true;
}

/* Windows' language, if Bookr has it. */
static const char *windows_code(void)
{
    LANGID id = GetUserDefaultUILanguage();
    switch (PRIMARYLANGID(id)) {
    case LANG_SPANISH: return "es";
    case LANG_FRENCH: return "fr";
    case LANG_GERMAN: return "de";
    case LANG_ITALIAN: return "it";
    case LANG_PORTUGUESE: return "pt";
    case LANG_POLISH: return "pl";
    case LANG_DUTCH: return "nl";
    case LANG_TURKISH: return "tr";
    default: return "";
    }
}

static bool load_code(const char *code)
{
    if (!code[0]) {
        wt_lang_unload();
        return true;
    }
    wchar_t name[16];
    _snwprintf(name, 16, L"LANG_%hs", code);
    name[15] = 0;
    _wcsupr(name);
    HRSRC r = FindResourceW(g_app.inst, name, MAKEINTRESOURCEW(10)); /* RT_RCDATA */
    HGLOBAL g = r ? LoadResource(g_app.inst, r) : NULL;
    const char *data = g ? LockResource(g) : NULL;
    if (!data)
        return false;
    return wt_lang_load(code, data, SizeofResource(g_app.inst, r));
}

void lang_init(void)
{
    char code[8] = "";
    const char *forced = getenv("BOOKR_LANG"); /* for testing a language without changing the setting */
    if (forced && strlen(forced) < sizeof code)
        wt_strcpy(code, sizeof code, forced);
    else if (!saved_code(code))
        wt_strcpy(code, sizeof code, windows_code());
    if (!load_code(code))
        wt_lang_unload();
    s_hook = SetWindowsHookExW(WH_CALLWNDPROCRET, hook_proc, NULL, GetCurrentThreadId());
}

void lang_shutdown(void)
{
    if (s_hook)
        UnhookWindowsHookEx(s_hook);
    s_hook = NULL;
}

bool lang_save(const char *code)
{
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) !=
        ERROR_SUCCESS)
        return false;
    wchar_t *w = ui_wide(code);
    LONG rc = RegSetValueExW(k, L"Language", 0, REG_SZ, (const BYTE *)w,
                             (DWORD)((wcslen(w) + 1) * sizeof *w));
    free(w);
    RegCloseKey(k);
    return rc == ERROR_SUCCESS;
}

/* Setup > Language: one item a language, each in its own language. */
void lang_add_menu(HMENU bar)
{
    HMENU pop = CreatePopupMenu();
    if (!pop)
        return;
    for (size_t i = 0; i < wt_language_count; i++) {
        wchar_t *w = ui_wide(wt_languages[i].name);
        AppendMenuW(pop, MF_STRING, IDM_LANG_FIRST + (UINT)i, w);
        free(w);
        if (strcmp(wt_languages[i].code, wt_lang_code()) == 0)
            CheckMenuRadioItem(pop, IDM_LANG_FIRST, IDM_LANG_FIRST + (UINT)wt_language_count - 1,
                               IDM_LANG_FIRST + (UINT)i, MF_BYCOMMAND);
    }
    /* after Dark mode, in the Setup menu */
    int n = GetMenuItemCount(bar);
    for (int i = 0; i < n; i++) {
        HMENU sub = GetSubMenu(bar, i);
        if (sub && GetMenuState(sub, IDM_DARK_MODE, MF_BYCOMMAND) != (UINT)-1) {
            AppendMenuW(sub, MF_POPUP, (UINT_PTR)pop, L"&Language");
            return;
        }
    }
    DestroyMenu(pop);
}

/* A language item was picked: save it and offer to restart. */
void lang_choose(HWND owner, UINT id)
{
    size_t i = id - IDM_LANG_FIRST;
    if (i >= wt_language_count || strcmp(wt_languages[i].code, wt_lang_code()) == 0)
        return;
    if (!lang_save(wt_languages[i].code)) {
        ui_msg(owner, MB_ICONERROR, "%s", TR("The language couldn't be saved."));
        return;
    }
    if (ui_msg(owner, MB_ICONQUESTION | MB_YESNO, "%s",
               TR("Bookr shows the new language after it restarts. Restart now?")) != IDYES)
        return;
    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return;
    STARTUPINFOW si = {0};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi;
    if (CreateProcessW(exe, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        PostMessageW(owner, WM_CLOSE, 0, 0);
    }
}
