/* Bookr GUI - the work ticket screen and its charge dialogs. */
#include "gui.h"

#include "invoice.h"
#include "strutil.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* ============================================================ charge forms */

static INT_PTR CALLBACK labour_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    wt_charge *c = (wt_charge *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        ui_set_money(dlg, IDC_L_RATE, g_app.snap.settings.labour_rate);
        ui_set_text(dlg, IDC_L_DESC, TR("Labour"));
        ui_set_check(dlg, IDC_L_TAXABLE, true);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            int64_t h, m;
            if (!ui_get_int(dlg, IDC_L_HOURS, 0, 0, &h, "Hours") ||
                !ui_get_int(dlg, IDC_L_MINUTES, 0, 0, &m, "Minutes") ||
                !ui_get_money(dlg, IDC_L_RATE, g_app.snap.settings.labour_rate, &c->unit,
                              "Rate") ||
                !ui_get_text(dlg, IDC_L_DESC, c->description, sizeof c->description,
                             "Description") ||
                !ui_get_text(dlg, IDC_L_EMPLOYEE, c->employee, sizeof c->employee, "Employee"))
                return TRUE;
            if (h * 60 + m <= 0) {
                ui_msg(dlg, MB_ICONWARNING, TR("Enter the time spent."));
                SetFocus(GetDlgItem(dlg, IDC_L_HOURS));
                return TRUE;
            }
            c->kind = WT_CHARGE_LABOUR_HOURLY;
            c->quantity = h * 60 + m;
            c->taxable = ui_get_check(dlg, IDC_L_TAXABLE);
            if (!c->description[0])
                WT_SET(c->description, "Labour");
            EndDialog(dlg, IDOK);
        } else if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        }
        return TRUE;
    }
    return FALSE;
}

static INT_PTR CALLBACK part_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    wt_charge *c = (wt_charge *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        ui_set_text(dlg, IDC_L_QTY, "1");
        ui_set_check(dlg, IDC_L_TAXABLE, true);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            if (!ui_get_text(dlg, IDC_L_DESC, c->description, sizeof c->description,
                             "Description") ||
                !ui_get_text(dlg, IDC_L_PARTNO, c->stock_no, sizeof c->stock_no, "Part number") ||
                !ui_get_int(dlg, IDC_L_QTY, 1, 1, &c->quantity, "Quantity") ||
                !ui_get_money(dlg, IDC_L_PRICE, -1, &c->unit, "Price") ||
                !ui_get_money(dlg, IDC_L_DISCOUNT, 0, &c->discount_bp, "Discount"))
                return TRUE;
            if (!c->description[0] || c->unit < 0) {
                ui_msg(dlg, MB_ICONWARNING, TR("Enter a description and a price."));
                return TRUE;
            }
            if (c->discount_bp > 10000) {
                ui_msg(dlg, MB_ICONWARNING, TR("The discount can be at most 100%%."));
                return TRUE;
            }
            c->kind = WT_CHARGE_STOCK;
            c->inventory = false;
            c->taxable = ui_get_check(dlg, IDC_L_TAXABLE);
            EndDialog(dlg, IDOK);
        } else if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        }
        return TRUE;
    }
    return FALSE;
}

static INT_PTR CALLBACK percent_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    wt_charge *c = (wt_charge *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        ui_set_text(dlg, IDC_L_DESC, TR("Shop supplies"));
        ui_set_check(dlg, IDC_L_TAXABLE, true);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            if (!ui_get_text(dlg, IDC_L_DESC, c->description, sizeof c->description,
                             "Description") ||
                !ui_get_money(dlg, IDC_L_PERCENT, 0, &c->quantity, "Percentage"))
                return TRUE;
            if (!c->description[0] || c->quantity <= 0 || c->quantity > 100000) {
                ui_msg(dlg, MB_ICONWARNING, TR("Enter a description and a percentage above 0."));
                return TRUE;
            }
            c->kind = WT_CHARGE_PERCENT;
            c->percent_incl_stock = ui_get_check(dlg, IDC_L_WITH_STOCK);
            c->taxable = ui_get_check(dlg, IDC_L_TAXABLE);
            EndDialog(dlg, IDOK);
        } else if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        }
        return TRUE;
    }
    return FALSE;
}

typedef struct {
    wt_cents balance;
    uint32_t customer_no; /* WT_WALK_IN for a walk-in sale */
    char method[21];
    wt_cents discount;
    uint32_t holder; /* with "Post to account": 0 = the customer's own account */
} close_form;

/* The "Bill to" choice only applies to "Post to account". */
static void close_update_holder(HWND dlg)
{
    char m[21];
    if (!ui_get_text(dlg, IDC_X_METHOD, m, sizeof m, "Payment method"))
        m[0] = 0;
    /* while the drop-down list is open the edit text lags behind: use the
       highlighted entry */
    LRESULT sel = SendDlgItemMessageW(dlg, IDC_X_METHOD, CB_GETCURSEL, 0, 0);
    if (sel >= 0) {
        wchar_t w[64];
        if (SendDlgItemMessageW(dlg, IDC_X_METHOD, CB_GETLBTEXTLEN, (WPARAM)sel, 0) < 64 &&
            SendDlgItemMessageW(dlg, IDC_X_METHOD, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)w) > 0) {
            char *u = ui_utf8(w);
            WT_SET(m, wt_tr_back(u));
            free(u);
        }
    }
    bool account = wt_is_account_method(wt_trim(m));
    ui_enable(dlg, IDC_X_HOLDER, account);
    ui_enable(dlg, IDC_X_HOLDER_LBL, account);
}

static INT_PTR CALLBACK close_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    close_form *f = (close_form *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        f = (close_form *)lp;
        char b[24], text[96];
        wt_format_fixed2(f->balance, b);
        snprintf(text, sizeof text, TR("Balance due: %s%s\nThe ticket will be marked collected and "
                 "closed."), g_app.snap.settings.currency, b);
        ui_set_text(dlg, IDC_X_BALANCE, text);
        ui_combo_fill_payment(dlg, IDC_X_METHOD);
        SendDlgItemMessageW(dlg, IDC_X_METHOD, CB_SETCURSEL, 0, 0);
        /* entry 0 is the customer's own account (none for a walk-in);
           the item data is the account holder number */
        const wt_db *db = &g_app.snap;
        HWND h = GetDlgItem(dlg, IDC_X_HOLDER);
        if (f->customer_no != WT_WALK_IN) {
            LRESULT i = SendMessageW(h, CB_ADDSTRING, 0, (LPARAM)trw(L"The customer's own account"));
            SendMessageW(h, CB_SETITEMDATA, (WPARAM)i, 0);
        }
        for (size_t k = 0; k < db->nholders; k++) {
            char line[96];
            snprintf(line, sizeof line, TR("%s (account holder %u)"), db->holders[k].name,
                     (unsigned)db->holders[k].number);
            wchar_t *w = ui_wide(line);
            LRESULT i = SendMessageW(h, CB_ADDSTRING, 0, (LPARAM)w);
            free(w);
            SendMessageW(h, CB_SETITEMDATA, (WPARAM)i, (LPARAM)db->holders[k].number);
        }
        SendMessageW(h, CB_SETCURSEL, 0, 0);
        close_update_holder(dlg);
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDC_X_METHOD &&
            (HIWORD(wp) == CBN_SELCHANGE || HIWORD(wp) == CBN_EDITCHANGE)) {
            if (HIWORD(wp) == CBN_EDITCHANGE)
                SendDlgItemMessageW(dlg, IDC_X_METHOD, CB_SETCURSEL, (WPARAM)-1, 0);
            close_update_holder(dlg);
        } else if (LOWORD(wp) == IDOK) {
            if (!ui_get_text(dlg, IDC_X_METHOD, f->method, sizeof f->method, "Payment method") ||
                !ui_get_money(dlg, IDC_X_DISCOUNT, 0, &f->discount, "Discount"))
                return TRUE;
            wt_trim(f->method);
            if (!f->method[0]) {
                ui_msg(dlg, MB_ICONWARNING, TR("Choose the payment method."));
                return TRUE;
            }
            f->holder = 0;
            if (wt_is_account_method(f->method)) {
                LRESULT i = SendDlgItemMessageW(dlg, IDC_X_HOLDER, CB_GETCURSEL, 0, 0);
                if (i < 0) {
                    ui_msg(dlg, MB_ICONWARNING,
                           TR("A walk-in sale can only be posted to an account holder: add one "
                           "under Accounts > Account holders first."));
                    return TRUE;
                }
                f->holder = (uint32_t)SendDlgItemMessageW(dlg, IDC_X_HOLDER, CB_GETITEMDATA,
                                                          (WPARAM)i, 0);
            }
            EndDialog(dlg, IDOK);
        } else if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        }
        return TRUE;
    }
    return FALSE;
}

/* ============================================================ ticket screen */

/* The same screen edits work tickets and, with quote set (IDD_QUOTE
 * layout), quotations: their lines and totals work the same way. */
typedef struct {
    bool is_new;
    bool quote;
    char number[WT_TICKET_NO_LEN + 1]; /* once it exists */
    uint32_t customer_no;              /* for a new ticket */
    bool changed;
    char converted[WT_TICKET_NO_LEN + 1]; /* ticket made from the quotation */
    wt_ticket shown;  /* the ticket as the form last showed it (no charges) */
    bool have_shown;
    checklist_form checks; /* a new ticket's checklist, saved when it is created */
    bool stopped;          /* the status box holds one that completes the work */
    bool compact;          /* a new ticket: no charges yet, so a shorter window */
    int charges_height;    /* what the shorter window leaves out, in pixels */
} ticket_ctx;

/* After a save the window stays open: the Save button says so briefly. */
enum { TIMER_SAVED = 41 };
static void show_saved(HWND dlg)
{
    SetDlgItemTextW(dlg, IDOK, trw(L"Saved"));
    SetTimer(dlg, TIMER_SAVED, 1500, NULL);
}

/* ----------------------------- the look of the ticket and quotation windows */

/* The two heading fonts are kept for the next ticket window. */
static void set_fonts(HWND dlg)
{
    static HFONT title_font, head_font;
    static LONG height;
    LOGFONTW lf;
    if (!GetObjectW((HFONT)SendMessageW(dlg, WM_GETFONT, 0, 0), sizeof lf, &lf))
        return;
    if (!head_font || height != lf.lfHeight) { /* the first time, or another scaling */
        height = lf.lfHeight;
        lf.lfWeight = FW_SEMIBOLD;
        head_font = CreateFontIndirectW(&lf);
        lf.lfHeight = MulDiv(lf.lfHeight, 3, 2);
        title_font = CreateFontIndirectW(&lf);
    }
    SendDlgItemMessageW(dlg, IDC_T_HEADER, WM_SETFONT, (WPARAM)title_font, FALSE);
    static const int heads[] = {IDC_T_SEC_DEVICE, IDC_T_SEC_REPAIR, IDC_T_CHARGES_LBL,
                                IDC_T_BALANCE_LBL, IDC_T_BALANCE};
    for (size_t i = 0; i < WT_ARRAY_LEN(heads); i++)
        SendDlgItemMessageW(dlg, heads[i], WM_SETFONT, (WPARAM)head_font, FALSE);
}

/* Colours for the headings, the grey line under the title and the rules. */
static HBRUSH static_colour(HWND ctl, HDC dc)
{
    switch (GetDlgCtrlID(ctl)) {
    case IDC_T_RULE1:
    case IDC_T_RULE2:
    case IDC_T_RULE3:
    case IDC_T_RULE_TOTAL:
        return theme_brush(TC_BORDER);
    case IDC_T_SEC_DEVICE:
    case IDC_T_SEC_REPAIR:
    case IDC_T_CHARGES_LBL:
        SetTextColor(dc, theme_colour(TC_ACCENT));
        break;
    case IDC_T_SUB:
    case IDC_T_APPROVAL:
    case IDC_T_UNTAXED:
    case IDC_Q_HINT:
        SetTextColor(dc, theme_colour(TC_DIM));
        break;
    default:
        return NULL;
    }
    SetBkColor(dc, theme_colour(TC_BG));
    return theme_brush(TC_BG);
}

/* Take the charges part out of the window, or put it back: the buttons below
 * move and the window stays centred where it was, within the screen. */
static void set_compact(HWND dlg, ticket_ctx *cx, bool on)
{
    if (cx->compact == on)
        return;
    cx->compact = on;
    RECT top_rule, end_rule;
    GetWindowRect(GetDlgItem(dlg, IDC_T_RULE2), &top_rule);
    GetWindowRect(GetDlgItem(dlg, IDC_T_RULE3), &end_rule);
    if (on)
        cx->charges_height = end_rule.top - top_rule.top;
    int dy = on ? -cx->charges_height : cx->charges_height;
    static const int below[] = {IDC_T_RULE3, IDC_T_PRINT,  IDC_T_NOTIFY,  IDC_T_HISTORY,
                                IDC_T_CLOSE, IDC_T_REOPEN, IDC_Q_CONVERT, IDOK,
                                IDCANCEL};
    for (size_t i = 0; i < WT_ARRAY_LEN(below); i++) {
        HWND c = GetDlgItem(dlg, below[i]);
        RECT r;
        if (!c) /* only in the other window */
            continue;
        GetWindowRect(c, &r);
        MapWindowPoints(NULL, dlg, (POINT *)&r, 2);
        SetWindowPos(c, NULL, r.left, r.top + dy, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    RECT w;
    GetWindowRect(dlg, &w);
    int height = w.bottom - w.top + dy, top = w.top - dy / 2;
    MONITORINFO mi = {0};
    mi.cbSize = sizeof mi;
    if (GetMonitorInfoW(MonitorFromWindow(dlg, MONITOR_DEFAULTTONEAREST), &mi)) {
        if (top + height > mi.rcWork.bottom)
            top = mi.rcWork.bottom - height;
        if (top < mi.rcWork.top)
            top = mi.rcWork.top;
    }
    SetWindowPos(dlg, NULL, w.left, top, w.right - w.left, height, SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(dlg, NULL, TRUE);
}

/* A long text box's scroll bar shows only while its text doesn't fit. */
static void fit_scrollbar(HWND edit)
{
    HDC dc = GetDC(edit);
    HGDIOBJ old = SelectObject(dc, (HFONT)SendMessageW(edit, WM_GETFONT, 0, 0));
    TEXTMETRICW tm;
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, old);
    ReleaseDC(edit, dc);
    RECT r;
    SendMessageW(edit, EM_GETRECT, 0, (LPARAM)&r);
    bool need = SendMessageW(edit, EM_GETLINECOUNT, 0, 0) * tm.tmHeight > r.bottom - r.top;
    bool shown = (GetWindowLongW(edit, GWL_STYLE) & WS_VSCROLL) != 0;
    if (need != shown)
        ShowScrollBar(edit, SB_VERT, need);
}

/* "Add charge": one button with the four kinds of line under it. */
static void charge_menu(HWND dlg)
{
    static const struct {
        int id;
        const wchar_t *text;
    } items[] = {{IDC_T_ADD_LABOUR, TRW_NOOP(L"Add &labour...")},
                 {IDC_T_ADD_STOCK, TRW_NOOP(L"Add s&tock...")},
                 {IDC_T_ADD_PART, TRW_NOOP(L"Add p&art...")},
                 {IDC_T_ADD_PERCENT, TRW_NOOP(L"Per&centage...")}};
    HMENU m = CreatePopupMenu();
    if (!m)
        return;
    for (size_t i = 0; i < WT_ARRAY_LEN(items); i++)
        AppendMenuW(m, MF_STRING, (UINT_PTR)items[i].id, trw(items[i].text));
    RECT r;
    GetWindowRect(GetDlgItem(dlg, IDC_T_ADD_CHARGE), &r);
    TPMPARAMS tp = {sizeof tp, r}; /* open below the button, or above it */
    int id = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_VERTICAL,
                              r.left, r.bottom, dlg, &tp);
    DestroyMenu(m);
    if (id)
        PostMessageW(dlg, WM_COMMAND, (WPARAM)id, 0);
}

static const wt_quote *snap_quote(const ticket_ctx *cx)
{
    return cx->quote && !cx->is_new ? wt_db_quote(&g_app.snap, cx->number) : NULL;
}

static const wt_ticket *snap_ticket(const ticket_ctx *cx)
{
    if (cx->is_new)
        return NULL;
    if (cx->quote) {
        const wt_quote *q = snap_quote(cx);
        return q ? &q->t : NULL;
    }
    return wt_db_ticket(&g_app.snap, cx->number);
}

static const char *kind_name(const wt_charge *c)
{
    switch (c->kind) {
    case WT_CHARGE_LABOUR_HOURLY: return TR("Labour");
    case WT_CHARGE_LABOUR_FLAT: return TR("Std labour");
    case WT_CHARGE_STOCK: return c->inventory ? TR("Stock") : TR("Part");
    case WT_CHARGE_PERCENT: return TR("Percent");
    }
    return "?";
}

/* The totals, one "Label<tab>amount" a line: the labels and amounts go in two
 * columns, the last one (what is to pay) stands out below them, and a line
 * with no amount is the note about "*". */
static void show_totals(HWND dlg, char *text)
{
    char labels[400] = "", amounts[400] = "";
    const char *last_label = "", *last_amount = "", *untaxed = "";
    for (char *line = text; line && *line;) {
        char *next = strchr(line, '\n');
        if (next)
            *next++ = '\0';
        char *tab = strchr(line, '\t');
        if (tab) {
            *tab = '\0';
            if (last_label[0]) {
                size_t l = strlen(labels), a = strlen(amounts);
                snprintf(labels + l, sizeof labels - l, "%s\n", last_label);
                snprintf(amounts + a, sizeof amounts - a, "%s\n", last_amount);
            }
            last_label = line;
            last_amount = tab + 1;
        } else if (*line) {
            untaxed = line;
        }
        while (next && *next == '\n')
            next++;
        line = next;
    }
    ui_set_text(dlg, IDC_T_TOTALS, labels);
    ui_set_text(dlg, IDC_T_AMOUNTS, amounts);
    ui_set_text(dlg, IDC_T_BALANCE_LBL, last_label);
    ui_set_text(dlg, IDC_T_BALANCE, last_amount);
    ui_set_text(dlg, IDC_T_UNTAXED, untaxed);
}

static void fill_charges(HWND dlg, const wt_ticket *t)
{
    HWND lv = GetDlgItem(dlg, IDC_T_CHARGES);
    ListView_DeleteAllItems(lv);
    const wt_settings *s = &g_app.snap.settings;
    char totals[400] = "";
    if (!t) {
        show_totals(dlg, totals);
        return;
    }
    wt_totals tot = wt_ticket_totals(t, s->tax_rate_bp);
    for (size_t i = 0; i < t->ncharges; i++) {
        const wt_charge *c = &t->charges[i];
        char detail[64] = "", a[24], b[24], amount[24];
        wt_cents amt = wt_charge_amount(c);
        switch (c->kind) {
        case WT_CHARGE_LABOUR_HOURLY:
            wt_format_fixed2(c->unit, a);
            snprintf(detail, sizeof detail, "%lldh %02lldm @ %s%s%s",
                     (long long)(c->quantity / 60), (long long)(c->quantity % 60), a,
                     c->employee[0] ? ", " : "", c->employee);
            break;
        case WT_CHARGE_STOCK:
            wt_format_fixed2(c->unit, a);
            snprintf(detail, sizeof detail, "%lld x %s", (long long)c->quantity, a);
            if (c->discount_bp) {
                wt_format_fixed2(c->discount_bp, b);
                size_t l = strlen(detail);
                snprintf(detail + l, sizeof detail - l, TR(" less %s%%"), b);
            }
            break;
        case WT_CHARGE_PERCENT:
            wt_format_fixed2(c->quantity, a);
            snprintf(detail, sizeof detail, TR("%s%% of labour%s"), a,
                     c->percent_incl_stock ? TR(" + stock") : "");
            amt = wt_apply_bp(tot.labour + (c->percent_incl_stock ? tot.stock : 0), c->quantity);
            break;
        case WT_CHARGE_LABOUR_FLAT:
            break;
        }
        wt_format_fixed2(amt, amount);
        if (!c->taxable)
            strcat(amount, " *");
        const char *cells[] = {kind_name(c), c->description, detail, amount};
        ui_lv_add(lv, (LPARAM)i, cells, 4);
    }

    char sub[24], tax[24], disc[24], total[24], dep[24], bal[24];
    wt_format_fixed2(tot.subtotal, sub);
    wt_format_fixed2(tot.tax, tax);
    wt_format_fixed2(tot.discount, disc);
    wt_format_fixed2(tot.total, total);
    wt_format_fixed2(tot.deposit, dep);
    wt_format_fixed2(tot.balance, bal);
    if (t->number[0] == 'Q') /* a quotation: no deposit or balance */
        snprintf(totals, sizeof totals, TR("Subtotal\t%s\nTax\t%s\n%s%s%sTotal\t%s%s\n\n* not taxed"),
                 sub, tax, tot.discount ? TR("Discount\t-") : "", tot.discount ? disc : "",
                 tot.discount ? "\n" : "", s->currency, total);
    else
        snprintf(totals, sizeof totals,
                 TR("Subtotal\t%s\nTax\t%s\n%s%s%sTotal\t%s\nDeposit\t%s\nBalance\t%s%s\n\n* not taxed"),
                 sub, tax, tot.discount ? TR("Discount\t-") : "", tot.discount ? disc : "",
                 tot.discount ? "\n" : "", total, dep, s->currency, bal);
    show_totals(dlg, totals);
}

static void set_header(HWND dlg, const ticket_ctx *cx, const wt_ticket *t)
{
    const wt_db *db = &g_app.snap;
    uint32_t cn = t ? t->customer_no : cx->customer_no;
    const wt_customer *c = wt_db_customer((wt_db *)db, cn);
    char head[256], recv[11] = "";
    if (t)
        wt_date_format(t->received, recv);
    else
        wt_date_format(wt_date_today(), recv);
    const char *phone = c ? (c->phone[0] ? c->phone : c->mobile) : "";
    const char *dot = "  \xC2\xB7  ";
    if (cx->quote) {
        const wt_quote *q = snap_quote(cx);
        char state[64] = "", quoted[48], who[48], title[64], line[256];
        if (q && q->ticket_no[0])
            snprintf(state, sizeof state, TR("Converted to ticket %s"), q->ticket_no);
        else if (q && q->declined)
            snprintf(state, sizeof state, "%s", TR("Declined"));
        if (t)
            snprintf(title, sizeof title, TR("Quotation %s"), t->number);
        else
            snprintf(title, sizeof title, "%s", TR("New quote"));
        snprintf(head, sizeof head, "%s%s%s", title, dot, c ? c->name : "?");
        ui_set_text(dlg, IDC_T_HEADER, head);
        snprintf(quoted, sizeof quoted, TR("Quoted %s"), recv);
        snprintf(who, sizeof who, TR("Customer %u"), (unsigned)cn);
        snprintf(line, sizeof line, "%s%s%s%s%s%s%s", state, state[0] ? dot : "", phone,
                 phone[0] ? dot : "", quoted, dot, who);
        ui_set_text(dlg, IDC_T_SUB, line);
        char cap[64];
        snprintf(cap, sizeof cap, TR("Quotation %s"), t ? t->number : TR("- new"));
        ui_set_window_text(dlg, cap);
        return;
    }
    snprintf(head, sizeof head, "%s%s%s%s%s",
             t ? (t->sale ? TR("Sale") : TR("Ticket")) : TR("New ticket"), t ? " " : "",
             t ? t->number : "", dot, c ? c->name : (cn == WT_WALK_IN ? TR("(walk-in)") : "?"));
    ui_set_text(dlg, IDC_T_HEADER, head);
    char sub[256], cust[48] = "", got[48];
    snprintf(got, sizeof got, TR("Received %s"), recv);
    if (cn != WT_WALK_IN)
        snprintf(cust, sizeof cust, TR("Customer %u"), (unsigned)cn);
    snprintf(sub, sizeof sub, "%s%s%s%s%s%s%s", t && t->closed ? TR("Closed") : "",
             t && t->closed ? dot : "", phone, phone[0] ? dot : "", got, cust[0] ? dot : "", cust);
    ui_set_text(dlg, IDC_T_SUB, sub);
    char cap[200];
    snprintf(cap, sizeof cap, "%s %s", t && t->sale ? TR("Sale") : TR("Work ticket"),
             t ? t->number : TR("- new"));
    /* a service contract gives this ticket's new lines their discounts */
    const wt_contract *k = wt_db_contract_for(db, cn, t ? t->received : wt_date_today());
    if (k && !(t && t->closed)) {
        char lab[24], parts[24];
        wt_format_fixed2(k->labour_bp, lab);
        wt_format_fixed2(k->parts_bp, parts);
        size_t len = strlen(cap);
        snprintf(cap + len, sizeof cap - len,
                 TR("   -   service contract %s: %s%% off labour, %s%% off parts"), k->number, lab,
                 parts);
    }
    ui_set_window_text(dlg, cap);
}

/* The "Work complete" tick follows the status: picking one from the list sets
 * or clears it, as in the network ticket view; while typing, only the statuses
 * that end a repair do. */
static void status_changed(HWND dlg, ticket_ctx *cx, bool picked)
{
    wchar_t w[64] = L"";
    LRESULT sel = SendDlgItemMessageW(dlg, IDC_T_STATUS, CB_GETCURSEL, 0, 0);
    if (!picked) /* the box's text lags behind the list, so read the list then */
        GetDlgItemTextW(dlg, IDC_T_STATUS, w, 64);
    else if (sel < 0 || SendDlgItemMessageW(dlg, IDC_T_STATUS, CB_GETLBTEXTLEN, (WPARAM)sel, 0) >= 64 ||
             SendDlgItemMessageW(dlg, IDC_T_STATUS, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)w) <= 0)
        return;
    char *u = ui_utf8(w);
    const char *st = wt_tr_back(u);
    bool stopped = wt_status_stopped(st);
    if (picked)
        ui_set_check(dlg, IDC_T_COMPLETED, stopped || wt_strcasecmp(st, "Work complete") == 0 ||
                                               wt_strcasecmp(st, "Ready for collection") == 0);
    else if (stopped != cx->stopped)
        ui_set_check(dlg, IDC_T_COMPLETED, stopped);
    cx->stopped = stopped;
    free(u);
}

static void sync_collect_controls(HWND dlg)
{
    bool has_date = wt_date_is_set(ui_get_date(dlg, IDC_T_COLLECT_DATE));
    ui_enable(dlg, IDC_T_COLLECT_TIME, has_date);
    const wt_settings *s = &g_app.snap.settings;
    ui_set_text(dlg, IDC_T_COLLECT_LBL,
                ui_get_check(dlg, IDC_T_COLLECTED) ? s->collected_label : s->collect_label);
}

/* The charges part: out of sight until there is a ticket or quotation to add
 * them to; its buttons go when nothing more can be added. */
static void show_charges(HWND dlg, ticket_ctx *cx, bool existing, bool locked)
{
    static const int ids[] = {IDC_T_RULE2,   IDC_T_CHARGES_LBL, IDC_T_CHARGES,    IDC_T_TOTALS,
                              IDC_T_AMOUNTS, IDC_T_BALANCE_LBL, IDC_T_BALANCE,    IDC_T_RULE_TOTAL,
                              IDC_T_UNTAXED, IDC_Q_HINT};
    set_compact(dlg, cx, !existing);
    for (size_t i = 0; i < WT_ARRAY_LEN(ids); i++)
        ui_show(dlg, ids[i], existing);
    ui_show(dlg, IDC_T_ADD_CHARGE, existing && !locked);
    ui_show(dlg, IDC_T_REMOVE, existing && !locked);
}

static void load_quote_form(HWND dlg, ticket_ctx *cx)
{
    const wt_quote *q = snap_quote(cx);
    const wt_ticket *t = q ? &q->t : NULL;
    set_header(dlg, cx, t);
    if (q) {
        ui_set_text(dlg, IDC_T_DESC, t->description);
        ui_set_text(dlg, IDC_T_MAKE, t->manufacturer);
        ui_set_text(dlg, IDC_T_MODEL, t->model);
        ui_set_text(dlg, IDC_T_SERIAL, t->serial);
        ui_set_text(dlg, IDC_T_WORK, t->work_required);
        ui_set_text(dlg, IDC_T_NOTES, t->notes);
        ui_set_date(dlg, IDC_Q_VALID, q->valid_until);
        ui_set_check(dlg, IDC_Q_DECLINED, q->declined);
    }
    fill_charges(dlg, t);
    bool existing = q != NULL, locked = q && q->ticket_no[0];
    show_charges(dlg, cx, existing, locked);
    ui_show(dlg, IDC_Q_HINT, existing && !locked);
    int field_ids[] = {IDC_T_DESC, IDC_T_MAKE,  IDC_T_MODEL, IDC_T_SERIAL,
                       IDC_T_WORK, IDC_T_NOTES, IDC_Q_VALID, IDC_Q_DECLINED};
    for (size_t i = 0; i < WT_ARRAY_LEN(field_ids); i++)
        ui_enable(dlg, field_ids[i], !locked);
    ui_show(dlg, IDC_T_PRINT, existing);
    ui_show(dlg, IDC_Q_CONVERT, !locked);
    ui_set_text(dlg, IDOK, locked ? "OK" : existing ? TR("Save") : TR("Create"));
    fit_scrollbar(GetDlgItem(dlg, IDC_T_WORK));
    fit_scrollbar(GetDlgItem(dlg, IDC_T_NOTES));
}

/* The approval line and the Approval and Checklist buttons. The checklist is
 * optional: its button shows when it is on in Settings, or already used. */
static void show_booking(HWND dlg, const wt_ticket *t)
{
    bool sale = t && t->sale;
    char line[400] = "";
    if (t && !sale) {
        wt_approval_text(t, &g_app.snap.settings, line, sizeof line);
        if (wt_approval_outdated(t)) {
            size_t n = strlen(line);
            snprintf(line + n, sizeof line - n, " (%s)", TR("the estimate has changed since"));
        }
    }
    ui_set_text(dlg, IDC_T_APPROVAL, line);
    ui_show(dlg, IDC_T_APPROVE, t && !sale && !t->closed);
    ui_show(dlg, IDC_T_CHECKLIST,
            !sale && (g_app.snap.settings.checklist || (t && wt_check_any(t))));
}

/* Put a ticket (or the new-ticket defaults) into the controls. */
static void load_form(HWND dlg, ticket_ctx *cx)
{
    if (cx->quote) {
        load_quote_form(dlg, cx);
        return;
    }
    const wt_ticket *t = snap_ticket(cx);
    set_header(dlg, cx, t);
    if (t) {
        cx->shown = *t;
        cx->shown.charges = NULL;
        cx->shown.ncharges = cx->shown.capcharges = 0;
        cx->have_shown = true;
        ui_set_text(dlg, IDC_T_DESC, t->description);
        ui_set_text(dlg, IDC_T_MAKE, t->manufacturer);
        ui_set_text(dlg, IDC_T_MODEL, t->model);
        ui_set_text(dlg, IDC_T_SERIAL, t->serial);
        ui_set_text(dlg, IDC_T_STATUS, TR(t->status));
        cx->stopped = wt_status_stopped(t->status);
        ui_set_text(dlg, IDC_T_PASSCODE, t->device_password);
        ui_set_text(dlg, IDC_T_WORK, t->work_required);
        ui_set_text(dlg, IDC_T_NOTES, t->notes);
        ui_set_check(dlg, IDC_T_PRIORITY, t->priority);
        ui_set_check(dlg, IDC_T_COLLECTED, t->collected);
        ui_set_check(dlg, IDC_T_COMPLETED, t->completed);
        ui_set_date(dlg, IDC_T_COLLECT_DATE, t->collect_date);
        ui_set_time(dlg, IDC_T_COLLECT_TIME, t->collect_time);
        ui_set_money(dlg, IDC_T_DEPOSIT, t->deposit);
        ui_set_money(dlg, IDC_T_ESTIMATE, t->estimate);
        ui_set_text(dlg, IDC_T_DEPMETHOD, t->deposit_method);
    }
    fill_charges(dlg, t);
    show_booking(dlg, t);

    bool closed = t && t->closed;
    bool existing = t != NULL;
    show_charges(dlg, cx, existing, closed);
    /* a closed ticket is read-only until reopened */
    int field_ids[] = {IDC_T_DESC, IDC_T_MAKE, IDC_T_MODEL, IDC_T_SERIAL, IDC_T_STATUS,
                       IDC_T_COLLECT_DATE, IDC_T_COLLECT_TIME, IDC_T_COLLECTED, IDC_T_PRIORITY,
                       IDC_T_COMPLETED, IDC_T_WORK, IDC_T_NOTES, IDC_T_DEPOSIT, IDC_T_DEPMETHOD, IDC_T_ESTIMATE, IDC_T_PASSCODE};
    for (size_t i = 0; i < WT_ARRAY_LEN(field_ids); i++)
        ui_enable(dlg, field_ids[i], !closed);
    ui_show(dlg, IDC_T_CLOSE, existing && !closed);
    /* a new ticket can be created and its slip printed in one go */
    ui_show(dlg, IDC_T_PRINT, true);
    ui_set_text(dlg, IDC_T_PRINT, existing ? TR("&Print slip") : TR("Create and &print"));
    ui_show(dlg, IDC_T_NOTIFY, existing);
    ui_show(dlg, IDC_T_HISTORY, existing);
    ui_show(dlg, IDC_T_REOPEN, closed);
    ui_set_text(dlg, IDOK, closed ? "OK" : existing ? TR("Save") : TR("Create"));
    fit_scrollbar(GetDlgItem(dlg, IDC_T_WORK));
    fit_scrollbar(GetDlgItem(dlg, IDC_T_NOTES));
    sync_collect_controls(dlg);
    if (closed)
        ui_enable(dlg, IDC_T_COLLECT_TIME, false);
}

/* Read the header fields into f. False (with a message) if invalid. */
static bool read_form(HWND dlg, wt_ticket *f)
{
    /* a ticket needs an estimated cost, 0 included: -1 marks it as left blank.
     * The quotation window has no such box. */
    wt_cents blank_estimate = GetDlgItem(dlg, IDC_T_ESTIMATE) ? -1 : 0;
    wt_ticket_init(f);
    if (!ui_get_text(dlg, IDC_T_DESC, f->description, sizeof f->description,
                     "Brief description") ||
        !ui_get_text(dlg, IDC_T_MAKE, f->manufacturer, sizeof f->manufacturer, "Manufacturer") ||
        !ui_get_text(dlg, IDC_T_MODEL, f->model, sizeof f->model, "Model") ||
        !ui_get_text(dlg, IDC_T_SERIAL, f->serial, sizeof f->serial, "Serial number") ||
        (GetDlgItem(dlg, IDC_T_PASSCODE) &&
         !ui_get_text(dlg, IDC_T_PASSCODE, f->device_password, sizeof f->device_password,
                      "Password")) ||
        !ui_get_text(dlg, IDC_T_STATUS, f->status, sizeof f->status, "Status") ||
        !ui_get_text(dlg, IDC_T_WORK, f->work_required, sizeof f->work_required,
                     "Work required") ||
        !ui_get_text(dlg, IDC_T_NOTES, f->notes, sizeof f->notes, "Notes") ||
        !ui_get_money(dlg, IDC_T_DEPOSIT, 0, &f->deposit, "Deposit") ||
        !ui_get_money(dlg, IDC_T_ESTIMATE, blank_estimate, &f->estimate, "Estimated cost") ||
        !ui_get_text(dlg, IDC_T_DEPMETHOD, f->deposit_method, sizeof f->deposit_method,
                     "Deposit method"))
        return false;
    if (!f->description[0]) {
        ui_msg(dlg, MB_ICONWARNING, TR("The brief description of the work is required."));
        SetFocus(GetDlgItem(dlg, IDC_T_DESC));
        return false;
    }
    if (f->estimate < 0) {
        ui_msg(dlg, MB_ICONWARNING,
               TR("The estimated cost is required. Enter 0 if there is nothing to pay."));
        SetFocus(GetDlgItem(dlg, IDC_T_ESTIMATE));
        return false;
    }
    f->priority = ui_get_check(dlg, IDC_T_PRIORITY);
    f->collected = ui_get_check(dlg, IDC_T_COLLECTED);
    f->completed = ui_get_check(dlg, IDC_T_COMPLETED) || wt_status_stopped(f->status);
    f->collect_date = ui_get_date(dlg, IDC_T_COLLECT_DATE);
    f->collect_time = wt_date_is_set(f->collect_date) ? ui_get_time(dlg, IDC_T_COLLECT_TIME) : -1;
    if (f->deposit && !f->deposit_method[0])
        WT_SET(f->deposit_method, "Cash");
    return true;
}

static void apply_form(wt_ticket *t, const wt_ticket *f)
{
    memcpy(t->description, f->description, sizeof t->description);
    memcpy(t->manufacturer, f->manufacturer, sizeof t->manufacturer);
    memcpy(t->model, f->model, sizeof t->model);
    memcpy(t->serial, f->serial, sizeof t->serial);
    memcpy(t->device_password, f->device_password, sizeof t->device_password);
    memcpy(t->status, f->status, sizeof t->status);
    memcpy(t->work_required, f->work_required, sizeof t->work_required);
    memcpy(t->notes, f->notes, sizeof t->notes);
    memcpy(t->deposit_method, f->deposit_method, sizeof t->deposit_method);
    t->deposit = f->deposit;
    t->estimate = f->estimate;
    t->priority = f->priority;
    t->collected = f->collected;
    t->completed = f->completed;
    t->collect_date = f->collect_date;
    t->collect_time = f->collect_time;
}

/* Save only the fields changed in this window since it showed the ticket, so
 * changes made meanwhile on another PC or in the network ticket view (a note,
 * the status, work complete) are kept. */
static void apply_form_changes(wt_ticket *t, const wt_ticket *f, const wt_ticket *base)
{
    if (!base) {
        apply_form(t, f);
        return;
    }
#define TAKE_STR(x) \
    if (strcmp(f->x, base->x) != 0) \
    memcpy(t->x, f->x, sizeof t->x)
#define TAKE(x) \
    if (f->x != base->x) \
    t->x = f->x
    TAKE_STR(description);
    TAKE_STR(manufacturer);
    TAKE_STR(model);
    TAKE_STR(serial);
    TAKE_STR(device_password);
    TAKE_STR(status);
    TAKE_STR(work_required);
    TAKE_STR(notes);
    TAKE_STR(deposit_method);
    TAKE(deposit);
    TAKE(estimate);
    TAKE(priority);
    TAKE(collected);
    TAKE(completed);
    if (wt_date_compare(f->collect_date, base->collect_date) != 0)
        t->collect_date = f->collect_date;
    TAKE(collect_time);
#undef TAKE_STR
#undef TAKE
}

/* Actions run while the data folder is locked, so they never show a message box
 * (that would block every other workstation until someone clicks OK). They leave
 * any message in note[] and transact() shows it once the lock is released. */
typedef struct {
    char text[256];
    UINT icon;
} note;

static void note_set(note *n, UINT icon, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(n->text, sizeof n->text, fmt, ap);
    va_end(ap);
    n->icon = icon;
}

typedef bool (*ticket_action)(wt_db *db, wt_ticket *t, void *arg, note *n);

/* One transaction: save the form fields, then run the action (if any). */
static bool transact(HWND dlg, ticket_ctx *cx, ticket_action action, void *arg)
{
    wt_ticket form;
    if (!read_form(dlg, &form))
        return false;
    wt_date valid = ui_get_date(dlg, IDC_Q_VALID);
    bool declined = ui_get_check(dlg, IDC_Q_DECLINED);
    wt_db db;
    if (!app_begin(&db))
        return false;
    wt_quote *q = cx->quote ? wt_db_quote(&db, cx->number) : NULL;
    wt_ticket *t = cx->quote ? (q ? &q->t : NULL) : wt_db_ticket(&db, cx->number);
    if (!t) {
        app_abort(&db);
        ui_msg(dlg, MB_ICONERROR, TR("%s %s no longer exists (removed on another computer?)."),
               cx->quote ? TR("Quotation") : TR("Ticket"), cx->number);
        return false;
    }
    if (q && !q->ticket_no[0]) {
        apply_form(t, &form);
        q->valid_until = valid;
        q->declined = declined;
    } else if (!q && !t->closed) {
        apply_form_changes(t, &form, cx->have_shown ? &cx->shown : NULL);
    }
    note n = {{0}, 0};
    bool ok;
    if (action && !action(&db, t, arg, &n)) {
        app_abort(&db);
        ok = false;
    } else {
        ok = app_commit(&db);
        if (ok)
            cx->changed = true;
    }
    load_form(dlg, cx);
    if (n.text[0])
        ui_msg(dlg, n.icon, "%s", n.text);
    return ok;
}

static bool act_add_charge(wt_db *db, wt_ticket *t, void *arg, note *n)
{
    wt_charge c = *(const wt_charge *)arg;
    wt_db_apply_contract(db, t, &c); /* a service contract's discount */
    wt_status st = wt_ticket_add_charge(t, &c);
    if (st != WT_OK)
        note_set(n, MB_ICONERROR, TR("Adding the charge failed: %s."), wt_status_str(st));
    return st == WT_OK;
}

static bool act_add_stock(wt_db *db, wt_ticket *t, void *arg, note *n)
{
    const wt_stock_pick *p = arg;
    const wt_stock_item *s = wt_db_stock(db, p->stock_no);
    if (s && p->price < 0 && s->price == WT_PRICE_FLEXIBLE &&
        !(db->settings.repairs_at_cost && !t->sale)) {
        note_set(n, MB_ICONWARNING, TR("%s has a flexible price: enter the price."), s->description);
        return false;
    }
    /* a quotation only prices the item; a ticket takes it out of stock */
    wt_quote *q = t->number[0] == 'Q' ? wt_db_quote(db, t->number) : NULL;
    wt_status st = q ? wt_db_quote_stock(db, q, p->stock_no, p->qty, p->price, p->discount_bp)
                     : wt_db_charge_stock(db, t, p->stock_no, p->qty, p->price, p->discount_bp);
    if (st != WT_OK) {
        note_set(n, MB_ICONERROR, TR("Adding the stock failed: %s."),
                 st == WT_ERR_NOT_FOUND ? TR("the item no longer exists") : wt_status_str(st));
        return false;
    }
    s = wt_db_stock(db, p->stock_no);
    if (!q && s && s->quantity < 0)
        note_set(n, MB_ICONWARNING, TR("%s is now oversold: %lld in stock."), s->description,
                 (long long)s->quantity);
    return true;
}

static bool act_remove(wt_db *db, wt_ticket *t, void *arg, note *n)
{
    size_t idx = *(size_t *)arg;
    wt_status st = wt_db_remove_charge(db, t, idx);
    if (st != WT_OK)
        note_set(n, MB_ICONERROR, TR("Removing the charge failed: %s."), wt_status_str(st));
    return st == WT_OK;
}

static bool act_close(wt_db *db, wt_ticket *t, void *arg, note *n)
{
    const close_form *f = arg;
    wt_status st = wt_db_close_ticket(db, t, f->method, f->discount, f->holder, wt_date_today());
    if (st != WT_OK) {
        note_set(n, MB_ICONERROR, TR("Closing the ticket failed: %s."), wt_status_str(st));
        return false;
    }
    if (!t->collected) {
        t->collected = true;
        t->collect_date = wt_date_today();
        SYSTEMTIME now;
        GetLocalTime(&now);
        t->collect_time = now.wHour * 60 + now.wMinute;
    }
    return true;
}

static bool act_reopen(wt_db *db, wt_ticket *t, void *arg, note *n)
{
    (void)arg;
    if (wt_db_reopen_ticket(db, t) != WT_OK) {
        note_set(n, MB_ICONWARNING,
                 TR("Account payments have been taken for this ticket, so it can't be reopened.\n"
                 "Cancel them first (Accounts > Cancel payment)."));
        return false;
    }
    return true;
}

static bool act_checklist(wt_db *db, wt_ticket *t, void *arg, note *n)
{
    (void)db;
    (void)n;
    const checklist_form *f = arg;
    WT_SET(t->checklist, f->checklist);
    WT_SET(t->condition, f->condition);
    return true;
}

static void edit_checklist(HWND dlg, ticket_ctx *cx)
{
    if (cx->is_new) {
        checklist_form f = cx->checks;
        if (dlg_checklist(dlg, &f))
            cx->checks = f; /* goes on the ticket when it is created */
        return;
    }
    const wt_ticket *t = snap_ticket(cx);
    if (!t)
        return;
    checklist_form f = {0};
    WT_SET(f.checklist, t->checklist);
    WT_SET(f.condition, t->condition);
    f.read_only = t->closed;
    if (dlg_checklist(dlg, &f) && transact(dlg, cx, act_checklist, &f))
        show_saved(dlg);
}

static bool act_approval(wt_db *db, wt_ticket *t, void *arg, note *n)
{
    (void)db;
    const approval_form *f = arg;
    wt_status st = t->closed ? WT_ERR_CONFLICT
                             : wt_ticket_set_approval(t, f->state, f->amount, f->by, f->method,
                                                      wt_date_today(), wt_time_now());
    if (st != WT_OK)
        note_set(n, MB_ICONERROR, TR("Recording the approval failed: %s."), wt_status_str(st));
    return st == WT_OK;
}

static void edit_approval(HWND dlg, ticket_ctx *cx)
{
    /* save what is on screen first, so the estimate is the one just typed */
    if (!transact(dlg, cx, NULL, NULL))
        return;
    const wt_ticket *t = snap_ticket(cx);
    if (!t || t->closed)
        return;
    const wt_customer *c = wt_db_customer(&g_app.snap, t->customer_no);
    approval_form f = {0};
    wt_approval_text(t, &g_app.snap.settings, f.now, sizeof f.now);
    f.amount = t->estimate ? t->estimate : t->approval_amount;
    f.state = t->approval;
    WT_SET(f.method, t->approval_method);
    WT_SET(f.by, t->approval_by[0] ? t->approval_by : c ? c->name : "");
    if (dlg_approval(dlg, &f) && transact(dlg, cx, act_approval, &f))
        show_saved(dlg);
}

/* print: the booking slip now, whatever the auto-print setting (the user asked) */
static bool create_ticket(HWND dlg, ticket_ctx *cx, bool print)
{
    wt_ticket t;
    if (!read_form(dlg, &t))
        return false;
    t.customer_no = cx->customer_no;
    t.received = wt_date_today();
    WT_SET(t.checklist, cx->checks.checklist);
    WT_SET(t.condition, cx->checks.condition);
    wt_db db;
    if (!app_begin(&db))
        return false;
    wt_status st = wt_db_add_ticket(&db, &t);
    if (st != WT_OK) {
        app_abort(&db);
        ui_error(dlg, TR("Creating the ticket failed"), st);
        return false;
    }
    if (!app_commit(&db))
        return false;
    /* stay open, now as the existing ticket, so charges can be added */
    cx->is_new = false;
    WT_SET(cx->number, t.number);
    cx->changed = true;
    load_form(dlg, cx);
    SetDlgItemTextW(dlg, IDCANCEL, trw(L"Close"));
    ui_print_slip(dlg, cx->number, !print); /* automatic: only if set up to */
    return true;
}

static bool create_quote(HWND dlg, ticket_ctx *cx)
{
    wt_quote q;
    wt_quote_init(&q);
    if (!read_form(dlg, &q.t))
        return false;
    q.t.customer_no = cx->customer_no;
    q.t.received = wt_date_today();
    q.valid_until = ui_get_date(dlg, IDC_Q_VALID);
    q.declined = ui_get_check(dlg, IDC_Q_DECLINED);
    wt_db db;
    if (!app_begin(&db))
        return false;
    wt_status st = wt_db_add_quote(&db, &q);
    if (st != WT_OK) {
        app_abort(&db);
        wt_quote_free(&q);
        ui_error(dlg, TR("Creating the quotation failed"), st);
        return false;
    }
    if (!app_commit(&db))
        return false;
    cx->is_new = false; /* stay open so lines can be added */
    WT_SET(cx->number, q.t.number);
    cx->changed = true;
    load_form(dlg, cx);
    return true;
}

static bool act_convert(wt_db *db, wt_ticket *t, void *arg, note *n)
{
    wt_quote *q = wt_db_quote(db, t->number);
    wt_status st = q ? wt_db_convert_quote(db, q, wt_date_today(), arg) : WT_ERR_NOT_FOUND;
    if (st != WT_OK) {
        note_set(n, MB_ICONERROR, TR("Converting the quotation failed: %s."), wt_status_str(st));
        return false;
    }
    return true;
}

/* "Save and convert to ticket": the form is saved and converted in one go. */
static void convert_from_form(HWND dlg, ticket_ctx *cx)
{
    if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION,
               TR("Save this quotation and make a work ticket from it?\n\nStock on it comes out of "
               "inventory now.")) != IDYES)
        return;
    if (cx->is_new && !create_quote(dlg, cx))
        return;
    char tno[WT_TICKET_NO_LEN + 1] = "";
    if (transact(dlg, cx, act_convert, tno) && tno[0]) {
        WT_SET(cx->converted, tno);
        EndDialog(dlg, IDOK);
    }
}

static wt_status write_quote_page(const void *arg, const char *path)
{
    const wt_quote *q = wt_db_quote(&g_app.snap, arg);
    return q ? wt_quote_write(&g_app.snap, q, path) : WT_ERR_NOT_FOUND;
}

static void print_quote(HWND owner, const char *number)
{
    char name[48];
    snprintf(name, sizeof name, "quote-%s.html", number);
    ui_make_page(owner, "quotes", name, write_quote_page, number);
}

static INT_PTR CALLBACK ticket_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    ticket_ctx *cx = (ticket_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        cx = (ticket_ctx *)lp;
        if (cx->quote && cx->is_new) {
            int days = g_app.snap.settings.quote_days;
            ui_set_date(dlg, IDC_Q_VALID,
                        days > 0 ? wt_date_add_days(wt_date_today(), days) : (wt_date){0, 0, 0});
        }
        set_fonts(dlg);
        wchar_t add[64];
        _snwprintf(add, 63, L"%ls  \x25BE", trw(L"Add charge")); /* a menu opens */
        add[63] = 0;
        SetDlgItemTextW(dlg, IDC_T_ADD_CHARGE, add);
        const wt_settings *s = &g_app.snap.settings;
        char lbl[32];
        snprintf(lbl, sizeof lbl, "%s:", s->serial_label);
        ui_set_text(dlg, IDC_T_SERIAL_LBL, lbl);
        static const char *const statuses[] = {TR_NOOP("Waiting for parts"), TR_NOOP("In progress"),
                                               TR_NOOP("Waiting for approval"), TR_NOOP("Estimate declined"),
                                               TR_NOOP("Beyond Economical Repair"),
                                               TR_NOOP("Work complete"),
                                               TR_NOOP("Ready for collection")};
        for (size_t i = 0; i < WT_ARRAY_LEN(statuses); i++)
            ui_combo_add(dlg, IDC_T_STATUS, statuses[i]);
        ui_combo_fill_payment(dlg, IDC_T_DEPMETHOD);
        SendDlgItemMessageW(dlg, IDC_T_DESC, EM_SETLIMITTEXT, 40, 0);
        SendDlgItemMessageW(dlg, IDC_T_WORK, EM_SETLIMITTEXT, WT_LONG_TEXT - 1, 0);
        SendDlgItemMessageW(dlg, IDC_T_NOTES, EM_SETLIMITTEXT, WT_LONG_TEXT - 1, 0);

        static const wchar_t *const cols[] = {L"Type", L"Description", L"Detail", L"Amount"};
        static const int widths[] = {60, 170, 170, -80};
        ui_lv_setup(GetDlgItem(dlg, IDC_T_CHARGES), cols, widths, 4);
        if (cx->is_new) {
            ui_set_date(dlg, IDC_T_COLLECT_DATE, (wt_date){0, 0, 0});
            ui_set_time(dlg, IDC_T_COLLECT_TIME, -1);
        }
        load_form(dlg, cx);
        if (cx->is_new && !cx->quote)
            ui_set_text(dlg, IDC_T_STATUS, TR("In progress"));
        if (!cx->is_new && !cx->quote)
            SetDlgItemTextW(dlg, IDCANCEL, trw(L"Close"));
        SetFocus(GetDlgItem(dlg, IDC_T_DESC));
        /* the drop-downs select their text when filled: posted, to come last */
        PostMessageW(GetDlgItem(dlg, IDC_T_STATUS), CB_SETEDITSEL, 0, MAKELPARAM(-1, 0));
        PostMessageW(GetDlgItem(dlg, IDC_T_DEPMETHOD), CB_SETEDITSEL, 0, MAKELPARAM(-1, 0));
        return FALSE; /* focus set */
    }
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom == IDC_T_COLLECT_DATE && nm->code == DTN_DATETIMECHANGE)
            sync_collect_controls(dlg);
        else if (nm->idFrom == IDC_T_CHARGES && nm->code == LVN_KEYDOWN &&
                 ((NMLVKEYDOWN *)lp)->wVKey == VK_DELETE &&
                 IsWindowVisible(GetDlgItem(dlg, IDC_T_REMOVE)))
            PostMessageW(dlg, WM_COMMAND, IDC_T_REMOVE, 0);
        return TRUE;
    }
    case WM_CTLCOLORSTATIC:
        return (INT_PTR)static_colour((HWND)lp, (HDC)wp);
    case WM_TIMER:
        if (wp == TIMER_SAVED) {
            KillTimer(dlg, TIMER_SAVED);
            SetDlgItemTextW(dlg, IDOK, trw(L"Save"));
            return TRUE;
        }
        break;
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id == IDC_T_COLLECTED && HIWORD(wp) == BN_CLICKED) {
            sync_collect_controls(dlg);
        } else if ((id == IDC_T_WORK || id == IDC_T_NOTES) && HIWORD(wp) == EN_CHANGE) {
            fit_scrollbar((HWND)lp);
        } else if (id == IDC_T_COMPLETED && HIWORD(wp) == BN_CLICKED) {
            /* the status follows the tick */
            wchar_t st[64];
            GetDlgItemTextW(dlg, IDC_T_STATUS, st, 64);
            if (ui_get_check(dlg, IDC_T_COMPLETED))
                ui_set_text(dlg, IDC_T_STATUS, TR("Work complete"));
            else if (cx->stopped || _wcsicmp(st, trw(L"Work complete")) == 0 ||
                     _wcsicmp(st, L"Work complete") == 0)
                ui_set_text(dlg, IDC_T_STATUS, TR("In progress"));
            cx->stopped = false;
        } else if (id == IDC_T_STATUS && !cx->quote &&
                   (HIWORD(wp) == CBN_SELCHANGE || HIWORD(wp) == CBN_EDITCHANGE)) {
            status_changed(dlg, cx, HIWORD(wp) == CBN_SELCHANGE);
        } else if (id == IDOK && cx->quote) {
            const wt_quote *q = snap_quote(cx);
            if (cx->is_new)
                create_quote(dlg, cx);
            else if ((q && q->ticket_no[0]) || transact(dlg, cx, NULL, NULL))
                EndDialog(dlg, IDOK);
        } else if (id == IDC_Q_CONVERT) {
            convert_from_form(dlg, cx);
        } else if (id == IDOK) {
            if (cx->is_new) {
                create_ticket(dlg, cx, false);
            } else {
                const wt_ticket *t = snap_ticket(cx);
                if (t && t->closed) {
                    EndDialog(dlg, IDOK); /* nothing editable */
                } else if (transact(dlg, cx, NULL, NULL)) {
                    show_saved(dlg); /* stay open for more changes */
                }
            }
        } else if (id == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        } else if (id == IDC_T_ADD_CHARGE) {
            charge_menu(dlg);
        } else if (id == IDC_T_ADD_LABOUR || id == IDC_T_ADD_PART || id == IDC_T_ADD_PERCENT) {
            wt_charge c = {0};
            int tmpl = id == IDC_T_ADD_LABOUR ? IDD_LABOUR : id == IDC_T_ADD_PART ? IDD_PART
                                                                                   : IDD_PERCENT;
            DLGPROC proc = id == IDC_T_ADD_LABOUR ? labour_proc
                           : id == IDC_T_ADD_PART ? part_proc
                                                  : percent_proc;
            if (DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(tmpl), dlg, proc, (LPARAM)&c) ==
                IDOK)
                transact(dlg, cx, act_add_charge, &c);
        } else if (id == IDC_T_ADD_STOCK) {
            const wt_ticket *cur = snap_ticket(cx);
            bool at_cost = g_app.snap.settings.repairs_at_cost && !(cur && cur->sale);
            wt_stock_pick p;
            if (dlg_pick_stock(dlg, at_cost, &p))
                transact(dlg, cx, act_add_stock, &p);
        } else if (id == IDC_T_REMOVE) {
            HWND lv = GetDlgItem(dlg, IDC_T_CHARGES);
            int sel = ui_lv_selected(lv);
            if (sel < 0) {
                ui_msg(dlg, MB_ICONINFORMATION, TR("Select a charge to remove."));
            } else {
                size_t idx = (size_t)ui_lv_tag(lv, sel);
                const wt_ticket *t = snap_ticket(cx);
                bool inv = t && idx < t->ncharges && t->charges[idx].inventory;
                if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION, TR("Remove this charge?%s"),
                           inv ? TR("\nThe stock goes back into inventory.") : "") == IDYES)
                    transact(dlg, cx, act_remove, &idx);
            }
        } else if (id == IDC_T_CLOSE) {
            const wt_ticket *t = snap_ticket(cx);
            if (!t)
                return TRUE;
            close_form f = {0};
            f.balance = wt_ticket_totals(t, g_app.snap.settings.tax_rate_bp).balance;
            f.customer_no = t->customer_no;
            if (DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_CLOSE), dlg, close_proc,
                                (LPARAM)&f) == IDOK)
                transact(dlg, cx, act_close, &f);
        } else if (id == IDC_T_PRINT && cx->quote) {
            const wt_quote *q = snap_quote(cx);
            /* save what is on screen first, so the page shows it */
            if (q && (q->ticket_no[0] || transact(dlg, cx, NULL, NULL)))
                print_quote(dlg, cx->number);
        } else if (id == IDC_T_PRINT) {
            if (cx->is_new) {
                create_ticket(dlg, cx, true);
            } else {
                /* save what is on screen first, so the slip shows it */
                const wt_ticket *t = snap_ticket(cx);
                bool closed = t && t->closed; /* saving reloads the data, which frees t */
                if (t && (closed || transact(dlg, cx, NULL, NULL))) {
                    if (!closed)
                        show_saved(dlg);
                    ui_print_slip(dlg, cx->number, false);
                }
            }
        } else if (id == IDC_T_CHECKLIST) {
            edit_checklist(dlg, cx);
        } else if (id == IDC_T_APPROVE) {
            edit_approval(dlg, cx);
        } else if (id == IDC_T_HISTORY) {
            dlg_history(dlg, cx->number);
        } else if (id == IDC_T_NOTIFY) {
            const wt_ticket *t = wt_db_ticket(&g_app.snap, cx->number);
            /* save what is on screen first, so the message uses it */
            if (t && (t->closed || transact(dlg, cx, NULL, NULL)) &&
                dlg_notify(dlg, cx->number))
                cx->changed = true;
        } else if (id == IDC_T_REOPEN) {
            if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION, TR("Reopen this ticket?")) == IDYES)
                transact(dlg, cx, act_reopen, NULL);
        }
        return TRUE;
    }
    }
    return FALSE;
}

bool dlg_ticket(HWND owner, const char *number)
{
    ticket_ctx cx = {0};
    WT_SET(cx.number, number);
    if (!wt_db_ticket(&g_app.snap, number))
        return false;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_TICKET), owner, ticket_proc, (LPARAM)&cx);
    return cx.changed;
}

bool dlg_new_ticket(HWND owner)
{
    ticket_ctx cx = {0};
    cx.is_new = true;
    bool picked_changed = false;
    uint32_t cust;
    /* choosing may add a customer, which is a change in itself */
    size_t before = g_app.snap.ncustomers;
    if (!dlg_pick_customer(owner, &cust))
        return g_app.snap.ncustomers != before;
    picked_changed = g_app.snap.ncustomers != before;
    cx.customer_no = cust;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_TICKET), owner, ticket_proc, (LPARAM)&cx);
    return cx.changed || picked_changed;
}

/* ============================================================== quotations */

/* After a conversion: the booking slip (if set up), then the new ticket. */
static void open_converted(HWND owner, const char *ticket_no)
{
    ui_print_slip(owner, ticket_no, true);
    dlg_ticket(owner, ticket_no);
}

bool dlg_quote(HWND owner, const char *number)
{
    ticket_ctx cx = {0};
    cx.quote = true;
    if (!wt_db_quote(&g_app.snap, number))
        return false;
    WT_SET(cx.number, wt_db_quote(&g_app.snap, number)->t.number);
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_QUOTE), owner, ticket_proc, (LPARAM)&cx);
    if (cx.converted[0])
        open_converted(owner, cx.converted);
    return cx.changed || cx.converted[0];
}

bool dlg_new_quote(HWND owner)
{
    ticket_ctx cx = {0};
    cx.quote = cx.is_new = true;
    size_t before = g_app.snap.ncustomers;
    uint32_t cust;
    if (!dlg_pick_customer(owner, &cust))
        return g_app.snap.ncustomers != before;
    bool picked_changed = g_app.snap.ncustomers != before;
    cx.customer_no = cust;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_QUOTE), owner, ticket_proc, (LPARAM)&cx);
    if (cx.converted[0])
        open_converted(owner, cx.converted);
    return cx.changed || picked_changed || cx.converted[0];
}

bool ui_convert_quote(HWND owner, const char *number)
{
    const wt_quote *q = wt_db_quote(&g_app.snap, number);
    if (!q)
        return false;
    if (q->ticket_no[0]) {
        ui_msg(owner, MB_ICONINFORMATION, TR("Quotation %s is already ticket %s."), q->t.number,
               q->ticket_no);
        return false;
    }
    char num[WT_TICKET_NO_LEN + 1];
    WT_SET(num, q->t.number);
    if (ui_msg(owner, MB_YESNO | MB_ICONQUESTION,
               TR("Make a work ticket from quotation %s, %s?\n\nStock on it comes out of inventory "
               "now."),
               num, q->t.description) != IDYES)
        return false;
    wt_db db;
    if (!app_begin(&db))
        return false;
    wt_quote *w = wt_db_quote(&db, num);
    char tno[WT_TICKET_NO_LEN + 1];
    wt_status st = w ? wt_db_convert_quote(&db, w, wt_date_today(), tno) : WT_ERR_NOT_FOUND;
    if (st != WT_OK) {
        app_abort(&db);
        ui_error(owner, TR("Converting the quotation failed"), st);
        return false;
    }
    if (!app_commit(&db))
        return false;
    open_converted(owner, tno);
    return true;
}
