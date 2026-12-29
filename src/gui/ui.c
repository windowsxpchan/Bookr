/* Bookr GUI - control and conversion helpers. */
#include "gui.h"

#include "strutil.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

wchar_t *ui_wide(const char *utf8)
{
    if (!utf8)
        utf8 = "";
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    wchar_t *w = calloc(n > 0 ? (size_t)n : 1, sizeof *w);
    if (!w)
        abort(); /* a few bytes: nothing sensible to do without them */
    if (n > 0)
        MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, n);
    return w;
}

char *ui_utf8(const wchar_t *w)
{
    if (!w)
        w = L"";
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = calloc(n > 0 ? (size_t)n : 1, 1);
    if (!s)
        abort();
    if (n > 0)
        WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}

void ui_set_window_text(HWND w, const char *utf8)
{
    wchar_t *t = ui_wide(utf8);
    SetWindowTextW(w, t);
    free(t);
}

void ui_set_text(HWND dlg, int id, const char *utf8)
{
    /* Edit controls want CRLF line breaks; the data holds LF. */
    size_t n = strlen(utf8 ? utf8 : ""), extra = 0;
    for (size_t i = 0; i < n; i++)
        extra += utf8[i] == '\n' && (i == 0 || utf8[i - 1] != '\r');
    char *crlf = malloc(n + extra + 1);
    if (!crlf)
        abort();
    size_t j = 0;
    for (size_t i = 0; i < n; i++) {
        if (utf8[i] == '\n' && (i == 0 || utf8[i - 1] != '\r'))
            crlf[j++] = '\r';
        crlf[j++] = utf8[i];
    }
    crlf[j] = '\0';
    ui_set_window_text(GetDlgItem(dlg, id), crlf);
    free(crlf);
}

bool ui_get_text(HWND dlg, int id, char *out, size_t outsz, const char *what)
{
    HWND c = GetDlgItem(dlg, id);
    int len = GetWindowTextLengthW(c);
    wchar_t *w = calloc((size_t)len + 1, sizeof *w);
    if (!w)
        abort();
    GetWindowTextW(c, w, len + 1);
    char *s = ui_utf8(w);
    free(w);
    /* CRLF -> LF, and trim */
    size_t j = 0;
    for (size_t i = 0; s[i]; i++) {
        if (s[i] != '\r')
            s[j++] = s[i];
    }
    s[j] = '\0';
    wt_trim(s);
    /* a fixed choice (status, payment method) is stored in English */
    wchar_t cls[16];
    const char *keep = s;
    if (GetClassNameW(c, cls, 16) && _wcsicmp(cls, L"ComboBox") == 0)
        keep = wt_tr_back(s);
    bool fits = wt_strcpy(out, outsz, keep);
    free(s);
    if (!fits) {
        ui_msg(dlg, MB_ICONWARNING, TR("%s is too long (at most %zu characters)."), TR(what),
               outsz - 1);
        SetFocus(c);
    }
    return fits;
}

void ui_set_check(HWND dlg, int id, bool on)
{
    CheckDlgButton(dlg, id, on ? BST_CHECKED : BST_UNCHECKED);
}

bool ui_get_check(HWND dlg, int id)
{
    return IsDlgButtonChecked(dlg, id) == BST_CHECKED;
}

void ui_show(HWND dlg, int id, bool visible)
{
    ShowWindow(GetDlgItem(dlg, id), visible ? SW_SHOW : SW_HIDE);
}

void ui_enable(HWND dlg, int id, bool enabled)
{
    EnableWindow(GetDlgItem(dlg, id), enabled);
}

static bool get_short_text(HWND dlg, int id, char out[64])
{
    return ui_get_text(dlg, id, out, 64, "The number");
}

bool ui_get_money(HWND dlg, int id, int64_t blank_value, int64_t *out, const char *what)
{
    char buf[64];
    if (!get_short_text(dlg, id, buf))
        return false;
    if (!buf[0]) {
        *out = blank_value;
        return true;
    }
    int64_t v;
    if (wt_parse_fixed2(buf, &v) != WT_OK || v < 0) {
        ui_msg(dlg, MB_ICONWARNING, TR("%s: \"%s\" is not a valid amount."), TR(what), buf);
        SetFocus(GetDlgItem(dlg, id));
        return false;
    }
    *out = v;
    return true;
}

bool ui_get_int(HWND dlg, int id, int64_t blank_value, int64_t min, int64_t *out,
                const char *what)
{
    char buf[64];
    if (!get_short_text(dlg, id, buf))
        return false;
    if (!buf[0]) {
        *out = blank_value;
        return true;
    }
    char *end;
    long long v = strtoll(buf, &end, 10);
    if (*end || v < min) {
        ui_msg(dlg, MB_ICONWARNING, TR("%s must be a whole number of at least %lld."), TR(what),
               (long long)min);
        SetFocus(GetDlgItem(dlg, id));
        return false;
    }
    *out = v;
    return true;
}

void ui_set_money(HWND dlg, int id, int64_t cents)
{
    char buf[24];
    wt_format_fixed2(cents, buf);
    ui_set_text(dlg, id, buf);
}

void ui_set_int(HWND dlg, int id, int64_t v)
{
    char buf[24];
    snprintf(buf, sizeof buf, "%lld", (long long)v);
    ui_set_text(dlg, id, buf);
}

void ui_combo_add(HWND dlg, int id, const char *utf8)
{
    wchar_t *w = ui_wide(TR(utf8)); /* fixed choices show translated */
    SendDlgItemMessageW(dlg, id, CB_ADDSTRING, 0, (LPARAM)w);
    free(w);
}

void ui_combo_fill_payment(HWND dlg, int id)
{
    static const char *const methods[] = {
        TR_NOOP("Cash"), TR_NOOP("Credit card"), TR_NOOP("Debit card"), TR_NOOP("Bank transfer"), TR_NOOP("Cheque"), TR_NOOP("Post to account"),
    };
    for (size_t i = 0; i < WT_ARRAY_LEN(methods); i++)
        ui_combo_add(dlg, id, methods[i]);
}

void ui_set_date(HWND dlg, int id, wt_date d)
{
    HWND c = GetDlgItem(dlg, id);
    if (!wt_date_is_set(d)) {
        DateTime_SetSystemtime(c, GDT_NONE, NULL);
        return;
    }
    SYSTEMTIME st = {0};
    st.wYear = (WORD)d.year;
    st.wMonth = (WORD)d.month;
    st.wDay = (WORD)d.day;
    DateTime_SetSystemtime(c, GDT_VALID, &st);
}

wt_date ui_get_date(HWND dlg, int id)
{
    SYSTEMTIME st;
    HWND c = GetDlgItem(dlg, id); /* a form without this field: no date */
    if (!c || DateTime_GetSystemtime(c, &st) != GDT_VALID)
        return (wt_date){0, 0, 0};
    return (wt_date){st.wYear, st.wMonth, st.wDay};
}

void ui_set_time(HWND dlg, int id, int minutes)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    if (minutes < 0)
        minutes = 17 * 60; /* a sensible default collection time */
    st.wHour = (WORD)(minutes / 60);
    st.wMinute = (WORD)(minutes % 60);
    st.wSecond = 0;
    DateTime_SetSystemtime(GetDlgItem(dlg, id), GDT_VALID, &st);
}

int ui_get_time(HWND dlg, int id)
{
    SYSTEMTIME st;
    HWND c = GetDlgItem(dlg, id);
    if (!c || DateTime_GetSystemtime(c, &st) != GDT_VALID)
        return -1;
    return st.wHour * 60 + st.wMinute;
}

void ui_lv_setup(HWND lv, const wchar_t *const *cols, const int *widths, int ncols)
{
    ListView_SetExtendedListViewStyle(lv, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    while (ListView_DeleteColumn(lv, 0))
        ;
    /* shrink the columns in proportion when they would not fit beside the
       vertical scroll bar, so no horizontal scroll bar appears */
    int total = 0;
    for (int i = 0; i < ncols; i++)
        total += ui_scale(lv, abs(widths[i]));
    RECT rc;
    GetClientRect(lv, &rc);
    int room = rc.right - ui_metric(lv, SM_CXVSCROLL) - 2;
    bool shrink = room > 0 && total > room;
    for (int i = 0; i < ncols; i++) {
        LVCOLUMNW c = {0};
        c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        c.fmt = widths[i] < 0 ? LVCFMT_RIGHT : LVCFMT_LEFT; /* negative = numeric */
        c.cx = shrink ? MulDiv(ui_scale(lv, abs(widths[i])), room, total)
                       : ui_scale(lv, abs(widths[i]));
        c.pszText = (wchar_t *)trw(cols[i]);
        SendMessageW(lv, LVM_INSERTCOLUMNW, (WPARAM)i, (LPARAM)&c);
    }
}

int ui_lv_add(HWND lv, LPARAM tag, const char *const *cells, int ncells)
{
    LVITEMW it = {0};
    it.mask = LVIF_TEXT | LVIF_PARAM;
    it.iItem = ListView_GetItemCount(lv);
    it.lParam = tag;
    wchar_t *w = ui_wide(cells[0]);
    it.pszText = w;
    int idx = (int)SendMessageW(lv, LVM_INSERTITEMW, 0, (LPARAM)&it);
    free(w);
    for (int i = 1; i < ncells && idx >= 0; i++) {
        w = ui_wide(cells[i]);
        LVITEMW sub = {0};
        sub.iSubItem = i;
        sub.pszText = w;
        SendMessageW(lv, LVM_SETITEMTEXTW, (WPARAM)idx, (LPARAM)&sub);
        free(w);
    }
    return idx;
}

int ui_lv_selected(HWND lv)
{
    return ListView_GetNextItem(lv, -1, LVNI_SELECTED);
}

LPARAM ui_lv_tag(HWND lv, int index)
{
    LVITEMW it = {0};
    it.mask = LVIF_PARAM;
    it.iItem = index;
    SendMessageW(lv, LVM_GETITEMW, 0, (LPARAM)&it);
    return it.lParam;
}

void ui_lv_select(HWND lv, int index)
{
    if (index < 0 || index >= ListView_GetItemCount(lv))
        return;
    ListView_SetItemState(lv, index, LVIS_SELECTED | LVIS_FOCUSED,
                          LVIS_SELECTED | LVIS_FOCUSED);
    ListView_EnsureVisible(lv, index, FALSE);
}

int ui_msg(HWND owner, UINT flags, const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, TR(fmt), ap); /* the format is looked up: its %s stay */
    va_end(ap);
    wchar_t *w = ui_wide(buf);
    theme_before_msgbox();
    int rc = MessageBoxW(owner, w, trw(L"Bookr"), flags);
    free(w);
    return rc;
}

void ui_error(HWND owner, const char *what, wt_status st)
{
    const char *hint = "";
    if (st == WT_ERR_BUSY)
        hint = TR("\n\nAnother workstation is saving. Try again in a moment.");
    else if (st == WT_ERR_IO)
        hint = TR("\n\nCheck the data folder is reachable and not read-only.");
    ui_msg(owner, MB_ICONERROR, "%s: %s.%s", TR(what), TR(wt_status_str(st)), TR(hint));
}

int ui_scale(HWND w, int px)
{
    return MulDiv(px, (int)ui_dpi(w), 96);
}

/* ---------------------------------------------------------- ticket lists */

typedef struct {
    HWND lv;
    int col;
    bool desc;
} sort_ctx;

int ui_compare_cells(const wchar_t *a, const wchar_t *b)
{
    /* numeric columns compare as numbers */
    wchar_t *ea, *eb;
    double na = wcstod(a, &ea), nb = wcstod(b, &eb);
    if (ea != a && eb != b && *ea == 0 && *eb == 0)
        return na < nb ? -1 : na > nb;
    return CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a, -1,
                           b, -1, NULL, NULL, 0) - 2;
}

static int CALLBACK lv_compare(LPARAM a, LPARAM b, LPARAM lp)
{
    const sort_ctx *s = (const sort_ctx *)lp;
    wchar_t ta[256], tb[256];
    ListView_GetItemText(s->lv, (int)a, s->col, ta, 256);
    ListView_GetItemText(s->lv, (int)b, s->col, tb, 256);
    int r = ui_compare_cells(ta, tb);
    return s->desc ? -r : r;
}

void ui_lv_sort(HWND lv, int col, bool desc)
{
    sort_ctx s = {lv, col, desc};
    ListView_SortItemsEx(lv, lv_compare, (LPARAM)&s);
}

ui_ticket_state ui_ticket_state_of(const wt_ticket *t)
{
    if (t->closed)
        return UI_TICKET_CLOSED;
    return t->completed ? UI_TICKET_COMPLETED : UI_TICKET_PENDING;
}

COLORREF ui_ticket_colour(ui_ticket_state s)
{
    switch (s) {
    case UI_TICKET_PENDING: return theme_colour(TC_PENDING);     /* blue */
    case UI_TICKET_COMPLETED: return theme_colour(TC_COMPLETED); /* green */
    case UI_TICKET_CLOSED: break;
    }
    return theme_colour(TC_FIELD); /* white; the list colour in dark mode */
}

static const wchar_t *const k_ticket_cols[] = {L"Ticket",    L"Received", L"Customer",
                                               L"Description", L"Equipment", L"Status",
                                               L"Total", L"Estimate"};
static const int k_ticket_widths[] = {80, 85, 140, 155, 130, 165, -75, -75};

void ui_lv_setup_tickets(HWND lv)
{
    ui_lv_setup(lv, k_ticket_cols, k_ticket_widths, (int)WT_ARRAY_LEN(k_ticket_cols));
}

void ui_ticket_cell(size_t index, int col, wchar_t *out, int size)
{
    if (size <= 0)
        return;
    out[0] = 0;
    const wt_db *db = &g_app.snap;
    if (index >= db->ntickets)
        return;
    const wt_ticket *t = &db->tickets[index];
    char buf[80] = "";
    const char *s = buf;
    switch (col) {
    case 0: snprintf(buf, sizeof buf, "%s%s", t->number, t->priority ? " !" : ""); break;
    case 1: wt_date_format(t->received, buf); break;
    case 2: {
        const wt_customer *c = wt_db_customer(&g_app.snap, t->customer_no);
        s = c ? c->name : (t->customer_no == WT_WALK_IN ? TR("(walk-in)") : "?");
        break;
    }
    case 3: s = t->description; break;
    case 4:
        snprintf(buf, sizeof buf, "%s %s", t->manufacturer, t->model);
        s = wt_trim(buf);
        break;
    case 5:
        s = t->closed      ? TR("Closed")
            : t->status[0] ? TR(t->status)
            : t->completed ? TR("Completed")
                           : TR("Pending");
        break;
    case 6: wt_format_fixed2(wt_ticket_totals(t, db->settings.tax_rate_bp).total, buf); break;
    case 7:
        if (t->estimate > 0) /* blank when no estimate was given */
            wt_format_fixed2(t->estimate, buf);
        break;
    default: break;
    }
    wchar_t *w = ui_wide(s);
    wcsncpy(out, w, (size_t)size - 1);
    out[size - 1] = 0;
    free(w);
}

LRESULT ui_ticket_customdraw(NMLVCUSTOMDRAW *cd, size_t i)
{
    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        return CDRF_NOTIFYITEMDRAW;
    case CDDS_ITEMPREPAINT:
        if (i < g_app.snap.ntickets) {
            const wt_ticket *t = &g_app.snap.tickets[i];
            cd->clrTextBk = wt_ticket_stopped(t) ? theme_colour(TC_STOPPED)
                                                 : ui_ticket_colour(ui_ticket_state_of(t));
            cd->clrText = theme_text_on(cd->clrTextBk);
        }
        return CDRF_NEWFONT;
    default:
        return CDRF_DODEFAULT;
    }
}

/* Multi-line edit boxes want CR LF line breaks; the data keeps LF. */
void ui_set_multiline(HWND dlg, int id, const char *utf8, size_t limit)
{
    if (limit)
        SendDlgItemMessageW(dlg, id, EM_SETLIMITTEXT, limit, 0);
    size_t n = strlen(utf8);
    char *shown = malloc(n * 2 + 1);
    if (!shown)
        return;
    size_t o = 0;
    for (const char *p = utf8; *p; p++) {
        if (*p == '\n')
            shown[o++] = '\r';
        shown[o++] = *p;
    }
    shown[o] = 0;
    ui_set_text(dlg, id, shown);
    free(shown);
}

bool ui_get_multiline(HWND dlg, int id, char *out, size_t outsz, const char *what)
{
    size_t cap = outsz * 2 + 2;
    char *text = malloc(cap);
    if (!text)
        return false;
    if (!ui_get_text(dlg, id, text, cap, what)) {
        free(text);
        return false;
    }
    size_t o = 0; /* CR LF -> LF */
    for (const char *q = text; *q; q++)
        if (*q != '\r')
            text[o++] = *q;
    text[o] = 0;
    bool ok = wt_strcpy(out, outsz, wt_trim(text));
    free(text);
    if (!ok) {
        ui_msg(dlg, MB_ICONWARNING, TR("%s is too long (at most %u characters)."), TR(what),
               (unsigned)(outsz - 1));
        SetFocus(GetDlgItem(dlg, id));
    }
    return ok;
}
