/* Bookr GUI - accounts: account holders, accepting and cancelling
 * account payments, invoices and monthly statements.
 *
 * Tickets closed with "Post to account" are owed by the customer's own
 * account or by an account holder until paid, in full or in parts. */
#include "gui.h"

#include "fsutil.h"
#include "invoice.h"
#include "strutil.h"

#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------- helpers */

static void account_title(wt_account a, char *out, size_t outsz)
{
    const wt_customer *r = wt_db_account_record(&g_app.snap, a);
    snprintf(out, outsz, "%s (%s %u)", r ? r->name : "(removed)",
             a.kind == WT_ACCOUNT_HOLDER ? TR("account holder") : "customer", (unsigned)a.number);
}

static void money_text(wt_cents v, char out[40])
{
    char m[24];
    wt_format_fixed2(v, m);
    snprintf(out, 40, "%s%s", g_app.snap.settings.currency, m);
}

static void set_header(HWND dlg, wt_account a)
{
    char title[160], owed[40], text[256];
    account_title(a, title, sizeof title);
    money_text(wt_db_account_balance(&g_app.snap, a), owed);
    snprintf(text, sizeof text, TR("Account: %s\nBalance owed: %s"), title, owed);
    ui_set_text(dlg, IDC_AC_HEADER, text);
}

static void lv_checkboxes(HWND lv)
{
    ListView_SetExtendedListViewStyle(lv, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER |
                                              LVS_EX_CHECKBOXES);
}

/* Write a page into DATA\<sub>\<name> and open it in the web browser for
 * printing. Messages are shown with no transaction open. */

void ui_make_page(HWND owner, const char *sub, const char *name, ui_page_writer fn,
                  const void *arg)
{
    char *dir = wt_path_join(g_app.dir, sub);
    char *path = dir ? wt_path_join(dir, name) : NULL;
    wt_status st = !path ? WT_ERR_NOMEM : wt_mkdir(dir);
    if (st == WT_OK)
        st = fn(arg, path);
    if (st != WT_OK) {
        ui_error(owner, TR("Creating the page failed"), st);
    } else {
        wchar_t skip[4];
        /* tests set BOOKR_NO_OPEN so no browser window pops up */
        if (GetEnvironmentVariableW(L"BOOKR_NO_OPEN", skip, 4) == 0) {
            wchar_t *w = ui_wide(path);
            HINSTANCE r = ShellExecuteW(owner, L"open", w, NULL, NULL, SW_SHOWNORMAL);
            free(w);
            if ((INT_PTR)r <= 32)
                ui_msg(owner, MB_ICONWARNING,
                       TR("Saved %s\n\nIt could not be opened: open it in a web browser to print "
                       "it."),
                       path);
        } else {
            ui_msg(owner, MB_ICONINFORMATION, TR("Saved %s"), path);
        }
    }
    free(path);
    free(dir);
}

/* ================================================================ choosing */

typedef struct {
    const char *title;
    bool owing_default;
    wt_account *accounts; /* rows' tags index this */
    size_t naccounts;
    wt_account chosen;
} pick_ctx;

static bool has_account_history(const wt_db *db, wt_account a)
{
    for (size_t i = 0; i < db->ntickets; i++)
        if (wt_ticket_on_account(&db->tickets[i]) &&
            wt_account_eq(wt_ticket_account(&db->tickets[i]), a))
            return true;
    return false;
}

static void pick_fill(HWND dlg, pick_ctx *cx)
{
    HWND lv = GetDlgItem(dlg, IDC_AC_LIST);
    static const wchar_t *const cols[] = {L"Account", L"Name", L"Owes"};
    static const int widths[] = {110, 200, -90};
    ui_lv_setup(lv, cols, widths, 3);
    char q[100];
    if (!ui_get_text(dlg, IDC_AC_SEARCH, q, sizeof q, "Search"))
        q[0] = 0;
    wt_trim(q);
    bool owing = ui_get_check(dlg, IDC_AC_OWING);
    const wt_db *db = &g_app.snap;
    SendMessageW(lv, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(lv);
    for (size_t i = 0; i < cx->naccounts; i++) {
        wt_account a = cx->accounts[i];
        const wt_customer *r = wt_db_account_record(db, a);
        wt_cents owes = wt_db_account_balance(db, a);
        if ((owing && owes == 0) || !r || (*q && !wt_customer_matches(r, q)))
            continue;
        char acct[40], m[40];
        snprintf(acct, sizeof acct, "%s %u", a.kind == WT_ACCOUNT_HOLDER ? TR("Holder") : TR("Customer"),
                 (unsigned)a.number);
        money_text(owes, m);
        const char *cells[] = {acct, r->name, m};
        ui_lv_add(lv, (LPARAM)i, cells, 3);
    }
    ui_lv_select(lv, 0);
    SendMessageW(lv, WM_SETREDRAW, TRUE, 0);
}

static INT_PTR CALLBACK pick_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    pick_ctx *cx = (pick_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        cx = (pick_ctx *)lp;
        ui_set_window_text(dlg, cx->title);
        ui_set_check(dlg, IDC_AC_OWING, cx->owing_default);
        SendDlgItemMessageW(dlg, IDC_AC_SEARCH, EM_LIMITTEXT, 90, 0);
        SendDlgItemMessageW(dlg, IDC_AC_SEARCH, EM_SETCUEBANNER, TRUE, (LPARAM)trw(L"Name or number"));
        pick_fill(dlg, cx);
        return TRUE;
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom == IDC_AC_LIST && nm->code == NM_DBLCLK)
            PostMessageW(dlg, WM_COMMAND, IDOK, 0);
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if ((id == IDC_AC_SEARCH && code == EN_CHANGE) || (id == IDC_AC_OWING && code == BN_CLICKED)) {
            pick_fill(dlg, cx);
        } else if (id == IDOK) {
            HWND lv = GetDlgItem(dlg, IDC_AC_LIST);
            int sel = ui_lv_selected(lv);
            if (sel < 0) {
                ui_msg(dlg, MB_ICONINFORMATION,
                       ListView_GetItemCount(lv) ? TR("Choose an account in the list.")
                                                 : TR("No account matches. Untick \"Only accounts "
                                                   "that owe money\" to see them all."));
                return TRUE;
            }
            cx->chosen = cx->accounts[(size_t)ui_lv_tag(lv, sel)];
            EndDialog(dlg, IDOK);
        } else if (id == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        }
        return TRUE;
    }
    }
    return FALSE;
}

/* Customers who have had tickets on account, and every account holder. */
static bool pick_account(HWND owner, const char *title, bool owing_default, wt_account *out)
{
    const wt_db *db = &g_app.snap;
    pick_ctx cx = {title, owing_default, NULL, 0, {WT_ACCOUNT_CUSTOMER, 0}};
    cx.accounts = calloc(db->ncustomers + db->nholders + 1, sizeof *cx.accounts);
    if (!cx.accounts)
        return false;
    for (size_t i = 0; i < db->ncustomers; i++) {
        wt_account a = {WT_ACCOUNT_CUSTOMER, db->customers[i].number};
        if (has_account_history(db, a))
            cx.accounts[cx.naccounts++] = a;
    }
    for (size_t i = 0; i < db->nholders; i++)
        cx.accounts[cx.naccounts++] = (wt_account){WT_ACCOUNT_HOLDER, db->holders[i].number};
    bool ok = false;
    if (cx.naccounts == 0) {
        ui_msg(owner, MB_ICONINFORMATION,
               TR("No accounts yet. A ticket goes on account when it is closed with the payment "
               "method \"Post to account\"."));
    } else {
        ok = DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_PICK_ACCOUNT), owner, pick_proc,
                             (LPARAM)&cx) == IDOK;
        *out = cx.chosen;
    }
    free(cx.accounts);
    return ok;
}

/* Tickets of an account (only the ones still owing, or all). */
typedef struct {
    char number[WT_TICKET_NO_LEN + 1];
    wt_cents due;
    wt_cents pay;
} acct_ticket;

static size_t account_tickets(wt_account a, bool owing_only, acct_ticket **out)
{
    const wt_db *db = &g_app.snap;
    *out = calloc(db->ntickets + 1, sizeof **out);
    size_t n = 0;
    for (size_t i = 0; *out && i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (!wt_ticket_on_account(t) || !wt_account_eq(wt_ticket_account(t), a))
            continue;
        wt_cents due = wt_db_ticket_due(db, t);
        if (owing_only && due == 0)
            continue;
        WT_SET((*out)[n].number, t->number);
        (*out)[n].due = due;
        (*out)[n].pay = due;
        n++;
    }
    return n;
}

static void add_ticket_row(HWND lv, size_t tag, const acct_ticket *at, bool with_pay)
{
    const wt_ticket *t = wt_db_ticket(&g_app.snap, at->number);
    if (!t)
        return;
    char closed[11], due[40], pay[40];
    wt_date_format(t->closed_on, closed);
    money_text(at->due, due);
    money_text(at->pay, pay);
    const char *cells[] = {t->number, closed, t->description, due, pay};
    ui_lv_add(lv, (LPARAM)tag, cells, with_pay ? 5 : 4);
}

/* ========================================================= taking payments */

typedef struct {
    wt_account account;
    acct_ticket *tickets;
    size_t n;
    bool loading; /* ignore the amount box's EN_CHANGE while filling it */
    bool changed;
} pay_ctx;

static bool row_checked(HWND lv, int i)
{
    return ListView_GetCheckState(lv, i) != 0;
}

static void pay_update_total(HWND dlg, pay_ctx *cx)
{
    HWND lv = GetDlgItem(dlg, IDC_AC_LIST);
    wt_cents total = 0;
    int count = 0;
    for (int i = 0; i < ListView_GetItemCount(lv); i++) {
        if (row_checked(lv, i)) {
            total += cx->tickets[ui_lv_tag(lv, i)].pay;
            count++;
        }
    }
    char m[40], text[96];
    money_text(total, m);
    snprintf(text, sizeof text, TR("Payment: %s\nfor %d ticket%s"), m, count, count == 1 ? "" : "s");
    ui_set_text(dlg, IDC_AC_TOTAL, text);
    ui_enable(dlg, IDOK, count > 0 && total > 0);
}

static void pay_show_selected(HWND dlg, pay_ctx *cx)
{
    HWND lv = GetDlgItem(dlg, IDC_AC_LIST);
    int sel = ui_lv_selected(lv);
    cx->loading = true;
    if (sel >= 0)
        ui_set_money(dlg, IDC_AC_AMOUNT, cx->tickets[ui_lv_tag(lv, sel)].pay);
    else
        ui_set_text(dlg, IDC_AC_AMOUNT, "");
    cx->loading = false;
    ui_enable(dlg, IDC_AC_AMOUNT, sel >= 0);
}

/* The amount box changed: store it for the selected ticket. */
static void pay_amount_changed(HWND dlg, pay_ctx *cx)
{
    HWND lv = GetDlgItem(dlg, IDC_AC_LIST);
    int sel = ui_lv_selected(lv);
    if (sel < 0 || cx->loading)
        return;
    char text[32];
    int64_t v;
    if (!ui_get_text(dlg, IDC_AC_AMOUNT, text, sizeof text, "Amount"))
        return;
    if (wt_parse_fixed2(wt_trim(text), &v) != WT_OK || v < 0)
        return; /* checked again on OK */
    acct_ticket *at = &cx->tickets[ui_lv_tag(lv, sel)];
    at->pay = v;
    char m[40];
    money_text(v, m);
    wchar_t *w = ui_wide(m);
    ListView_SetItemText(lv, sel, 4, w);
    free(w);
    if ((v > 0) != row_checked(lv, sel))
        ListView_SetCheckState(lv, sel, v > 0);
    pay_update_total(dlg, cx);
}

static bool pay_commit(HWND dlg, pay_ctx *cx)
{
    HWND lv = GetDlgItem(dlg, IDC_AC_LIST);
    char method[21];
    if (!ui_get_text(dlg, IDC_AC_METHOD, method, sizeof method, "Payment method"))
        return false;
    wt_trim(method);
    if (!method[0] || wt_is_account_method(method)) {
        ui_msg(dlg, MB_ICONWARNING, TR("Choose how the money was paid (cash, card, cheque...)."));
        SetFocus(GetDlgItem(dlg, IDC_AC_METHOD));
        return false;
    }
    /* the amount box may still hold text that does not parse */
    char text[32];
    int64_t v;
    if (ui_lv_selected(lv) >= 0 &&
        (!ui_get_text(dlg, IDC_AC_AMOUNT, text, sizeof text, "Amount") ||
         wt_parse_fixed2(wt_trim(text), &v) != WT_OK || v < 0)) {
        ui_msg(dlg, MB_ICONWARNING, "The amount is not a valid amount of money.");
        SetFocus(GetDlgItem(dlg, IDC_AC_AMOUNT));
        return false;
    }
    for (int i = 0; i < ListView_GetItemCount(lv); i++) {
        const acct_ticket *at = &cx->tickets[ui_lv_tag(lv, i)];
        if (row_checked(lv, i) && (at->pay <= 0 || at->pay > at->due)) {
            char due[40];
            money_text(at->due, due);
            ui_lv_select(lv, i);
            ui_msg(dlg, MB_ICONWARNING,
                   TR("Ticket %s: the amount must be more than 0 and at most %s, the amount due."),
                   at->number, due);
            return false;
        }
    }

    wt_date date = ui_get_date(dlg, IDC_AC_DATE);
    if (!wt_date_is_set(date))
        date = wt_date_today();
    SYSTEMTIME now;
    GetLocalTime(&now);
    wt_db db;
    if (!app_begin(&db))
        return false;
    wt_status st = WT_OK;
    wt_cents total = 0;
    int count = 0;
    const char *failed = NULL;
    for (int i = 0; i < ListView_GetItemCount(lv) && st == WT_OK; i++) {
        if (!row_checked(lv, i))
            continue;
        const acct_ticket *at = &cx->tickets[ui_lv_tag(lv, i)];
        wt_payment p = {0};
        p.date = date;
        p.time = now.wHour * 60 + now.wMinute;
        p.account = cx->account;
        p.amount = at->pay;
        WT_SET(p.ticket, at->number);
        WT_SET(p.method, method);
        st = wt_db_add_payment(&db, &p);
        if (st != WT_OK)
            failed = at->number;
        total += at->pay;
        count++;
    }
    if (st != WT_OK) {
        app_abort(&db); /* nothing recorded */
        ui_msg(dlg, MB_ICONERROR,
               TR("The payment for ticket %s could not be recorded (%s): someone may have "
               "changed it on another computer. Nothing was recorded."),
               failed ? failed : "?", wt_status_str(st));
        return false;
    }
    if (!app_commit(&db))
        return false;
    cx->changed = true;
    char m[40];
    money_text(total, m);
    ui_msg(dlg, MB_ICONINFORMATION, TR("Payment of %s by %s recorded for %d ticket%s."), m, method,
           count, count == 1 ? "" : "s");
    return true;
}

static INT_PTR CALLBACK pay_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    pay_ctx *cx = (pay_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        cx = (pay_ctx *)lp;
        set_header(dlg, cx->account);
        HWND lv = GetDlgItem(dlg, IDC_AC_LIST);
        static const wchar_t *const cols[] = {L"Ticket", L"Completed", L"Description", L"Due",
                                              L"Paying"};
        static const int widths[] = {80, 80, 170, -80, -80};
        ui_lv_setup(lv, cols, widths, 5);
        lv_checkboxes(lv);
        cx->loading = true; /* no LVN_ITEMCHANGED work while filling */
        for (size_t i = 0; i < cx->n; i++) {
            add_ticket_row(lv, i, &cx->tickets[i], true);
            ListView_SetCheckState(lv, (int)i, TRUE);
        }
        cx->loading = false;
        ui_combo_fill_payment(dlg, IDC_AC_METHOD);
        /* "Post to account" is not a way to pay an account */
        LRESULT k = SendDlgItemMessageW(dlg, IDC_AC_METHOD, CB_FINDSTRINGEXACT, (WPARAM)-1,
                                        (LPARAM)trw(L"" WT_POST_TO_ACCOUNT));
        if (k >= 0)
            SendDlgItemMessageW(dlg, IDC_AC_METHOD, CB_DELETESTRING, (WPARAM)k, 0);
        SendDlgItemMessageW(dlg, IDC_AC_METHOD, CB_SETCURSEL, 0, 0);
        ui_set_date(dlg, IDC_AC_DATE, wt_date_today());
        ui_lv_select(lv, 0);
        pay_show_selected(dlg, cx);
        pay_update_total(dlg, cx);
        return TRUE;
    }
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom == IDC_AC_LIST && nm->code == LVN_ITEMCHANGED && !cx->loading) {
            NMLISTVIEW *v = (NMLISTVIEW *)nm;
            if ((v->uChanged & LVIF_STATE) && (v->uNewState ^ v->uOldState) & LVIS_SELECTED)
                pay_show_selected(dlg, cx);
            if ((v->uChanged & LVIF_STATE) &&
                ((v->uNewState ^ v->uOldState) & LVIS_STATEIMAGEMASK)) {
                /* ticking a row with nothing to pay pays it in full */
                HWND lv = GetDlgItem(dlg, IDC_AC_LIST);
                acct_ticket *at = &cx->tickets[ui_lv_tag(lv, v->iItem)];
                if (row_checked(lv, v->iItem) && at->pay == 0) {
                    at->pay = at->due;
                    char m[40];
                    money_text(at->pay, m);
                    wchar_t *w = ui_wide(m);
                    ListView_SetItemText(lv, v->iItem, 4, w);
                    free(w);
                    if (v->iItem == ui_lv_selected(lv))
                        pay_show_selected(dlg, cx);
                }
                pay_update_total(dlg, cx);
            }
        }
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id == IDC_AC_AMOUNT && code == EN_CHANGE)
            pay_amount_changed(dlg, cx);
        else if (id == IDOK) {
            if (pay_commit(dlg, cx))
                EndDialog(dlg, IDOK);
        } else if (id == IDCANCEL)
            EndDialog(dlg, IDCANCEL);
        return TRUE;
    }
    }
    return FALSE;
}

bool dlg_accept_payment(HWND owner)
{
    pay_ctx cx = {0};
    if (!pick_account(owner, TR("Accept payment: choose account"), true, &cx.account))
        return false;
    cx.n = account_tickets(cx.account, true, &cx.tickets);
    if (!cx.tickets)
        return false;
    if (cx.n == 0)
        ui_msg(owner, MB_ICONINFORMATION, TR("This account owes nothing."));
    else
        DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_PAYMENT), owner, pay_proc,
                        (LPARAM)&cx);
    free(cx.tickets);
    return cx.changed;
}

/* ====================================================== cancelling payments */

typedef struct {
    wt_account account;
    bool changed;
} payments_ctx;

static void payments_fill(HWND dlg, payments_ctx *cx)
{
    set_header(dlg, cx->account);
    HWND lv = GetDlgItem(dlg, IDC_AC_LIST);
    static const wchar_t *const cols[] = {L"No.", L"Date", L"Ticket", L"Method", L"Amount",
                                          L"Status"};
    static const int widths[] = {-50, 80, 80, 110, -80, 80};
    ui_lv_setup(lv, cols, widths, 6);
    ListView_DeleteAllItems(lv);
    const wt_db *db = &g_app.snap;
    int last_active = -1;
    for (size_t i = 0; i < db->npayments; i++) {
        const wt_payment *p = &db->payments[i];
        if (!wt_account_eq(p->account, cx->account))
            continue;
        char id[16], date[11], m[40];
        snprintf(id, sizeof id, "%u", (unsigned)p->id);
        wt_date_format(p->date, date);
        money_text(p->amount, m);
        const char *cells[] = {id, date, p->ticket, p->method, m,
                               p->cancelled ? TR("Cancelled") : ""};
        int row = ui_lv_add(lv, (LPARAM)p->id, cells, 6);
        if (!p->cancelled)
            last_active = row;
    }
    ui_lv_select(lv, last_active);
}

static INT_PTR CALLBACK payments_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    payments_ctx *cx = (payments_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        cx = (payments_ctx *)lp;
        payments_fill(dlg, cx);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDC_AC_REMOVE) {
            HWND lv = GetDlgItem(dlg, IDC_AC_LIST);
            int sel = ui_lv_selected(lv);
            if (sel < 0) {
                ui_msg(dlg, MB_ICONINFORMATION, TR("Choose the payment to cancel."));
                return TRUE;
            }
            uint32_t id = (uint32_t)ui_lv_tag(lv, sel);
            const wt_payment *p = wt_db_payment(&g_app.snap, id);
            if (!p)
                return TRUE;
            if (p->cancelled) {
                ui_msg(dlg, MB_ICONINFORMATION, TR("That payment is already cancelled."));
                return TRUE;
            }
            char m[40];
            money_text(p->amount, m);
            if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2,
                       TR("Cancel payment %u: %s by %s for ticket %s?\n\nThe amount goes back on "
                       "the account."),
                       (unsigned)id, m, p->method, p->ticket) != IDYES)
                return TRUE;
            wt_db db;
            if (!app_begin(&db))
                return TRUE;
            wt_status st = wt_db_cancel_payment(&db, id);
            if (st != WT_OK) {
                app_abort(&db);
                ui_error(dlg, TR("Cancelling the payment failed"), st);
                return TRUE;
            }
            if (app_commit(&db))
                cx->changed = true;
            payments_fill(dlg, cx);
        } else if (LOWORD(wp) == IDCANCEL || LOWORD(wp) == IDOK) {
            EndDialog(dlg, IDCANCEL);
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_cancel_payment(HWND owner)
{
    payments_ctx cx = {{WT_ACCOUNT_CUSTOMER, 0}, false};
    if (!pick_account(owner, TR("Cancel payment: choose account"), false, &cx.account))
        return false;
    bool any = false;
    for (size_t i = 0; i < g_app.snap.npayments && !any; i++)
        any = wt_account_eq(g_app.snap.payments[i].account, cx.account);
    if (!any) {
        ui_msg(owner, MB_ICONINFORMATION, TR("No payments have been taken on this account."));
        return false;
    }
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_PAYMENTS), owner, payments_proc,
                    (LPARAM)&cx);
    return cx.changed;
}

/* ================================================================ invoices */

typedef struct {
    wt_account account;
    acct_ticket *tickets;
    size_t n;
} invoice_ctx;

typedef struct {
    const char *const *numbers;
    size_t n;
} invoice_arg;

static wt_status write_invoice(const void *arg, const char *path)
{
    const invoice_arg *a = arg;
    return wt_invoice_write(&g_app.snap, a->numbers, a->n, wt_date_today(), path);
}

static INT_PTR CALLBACK invoice_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    invoice_ctx *cx = (invoice_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        cx = (invoice_ctx *)lp;
        set_header(dlg, cx->account);
        HWND lv = GetDlgItem(dlg, IDC_AC_LIST);
        static const wchar_t *const cols[] = {L"Ticket", L"Completed", L"Description",
                                              L"Due"};
        static const int widths[] = {80, 80, 240, -80};
        ui_lv_setup(lv, cols, widths, 4);
        lv_checkboxes(lv);
        for (size_t i = 0; i < cx->n; i++) {
            add_ticket_row(lv, i, &cx->tickets[i], false);
            ListView_SetCheckState(lv, (int)i, cx->tickets[i].due != 0);
        }
        ui_lv_select(lv, 0);
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            HWND lv = GetDlgItem(dlg, IDC_AC_LIST);
            const char **nums = calloc(cx->n + 1, sizeof *nums);
            size_t k = 0;
            for (int i = 0; nums && i < ListView_GetItemCount(lv); i++)
                if (row_checked(lv, i))
                    nums[k++] = cx->tickets[ui_lv_tag(lv, i)].number;
            if (k == 0) {
                ui_msg(dlg, MB_ICONINFORMATION, TR("Tick the tickets to invoice."));
            } else {
                char name[64];
                snprintf(name, sizeof name, "invoice-%s%s.html", nums[0],
                         k > 1 ? "-combined" : "");
                invoice_arg arg = {nums, k};
                ui_make_page(dlg, "invoices", name, write_invoice, &arg);
                EndDialog(dlg, IDOK);
            }
            free(nums);
        } else if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_invoice(HWND owner)
{
    invoice_ctx cx = {{WT_ACCOUNT_CUSTOMER, 0}, NULL, 0};
    if (!pick_account(owner, TR("Print invoice: choose account"), true, &cx.account))
        return false;
    cx.n = account_tickets(cx.account, false, &cx.tickets);
    if (!cx.tickets)
        return false;
    if (cx.n == 0)
        ui_msg(owner, MB_ICONINFORMATION, TR("This account has no tickets on account."));
    else
        DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_INVOICE), owner, invoice_proc,
                        (LPARAM)&cx);
    free(cx.tickets);
    return false; /* nothing in the data changes */
}

/* ============================================================== statements */

typedef struct {
    wt_account account;
    int year, month;
} statement_arg;

static wt_status write_statement(const void *arg, const char *path)
{
    const statement_arg *a = arg;
    return wt_statement_write(&g_app.snap, a->account, a->year, a->month, wt_date_today(),
                              path);
}

static INT_PTR CALLBACK statement_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    statement_arg *cx = (statement_arg *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        cx = (statement_arg *)lp;
        set_header(dlg, cx->account);
        HWND m = GetDlgItem(dlg, IDC_AC_MONTH);
        SendMessageW(m, DTM_SETFORMATW, 0, (LPARAM)trw(L"MMMM yyyy"));
        /* default: last month */
        wt_date t = wt_date_today();
        SYSTEMTIME st = {0};
        st.wYear = (WORD)(t.month == 1 ? t.year - 1 : t.year);
        st.wMonth = (WORD)(t.month == 1 ? 12 : t.month - 1);
        st.wDay = 1;
        SendMessageW(m, DTM_SETSYSTEMTIME, GDT_VALID, (LPARAM)&st);
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            SYSTEMTIME st;
            if (SendDlgItemMessageW(dlg, IDC_AC_MONTH, DTM_GETSYSTEMTIME, 0, (LPARAM)&st) !=
                GDT_VALID)
                return TRUE;
            cx->year = st.wYear;
            cx->month = st.wMonth;
            char name[64];
            snprintf(name, sizeof name, "statement-%c%u-%04d-%02d.html",
                     cx->account.kind == WT_ACCOUNT_HOLDER ? 'h' : 'c',
                     (unsigned)cx->account.number, cx->year, cx->month);
            ui_make_page(dlg, "statements", name, write_statement, cx);
            EndDialog(dlg, IDOK);
        } else if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_statement(HWND owner)
{
    statement_arg cx = {{WT_ACCOUNT_CUSTOMER, 0}, 0, 0};
    if (!pick_account(owner, TR("Account statement: choose account"), false, &cx.account))
        return false;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_STATEMENT), owner, statement_proc,
                    (LPARAM)&cx);
    return false;
}

/* ========================================================= account holders */

static void holders_fill(HWND dlg, uint32_t select)
{
    HWND lv = GetDlgItem(dlg, IDC_AC_LIST);
    static const wchar_t *const cols[] = {L"No.", L"Name", L"Contact", L"Phone", L"Owes"};
    static const int widths[] = {-50, 160, 110, 100, -80};
    ui_lv_setup(lv, cols, widths, 5);
    ListView_DeleteAllItems(lv);
    const wt_db *db = &g_app.snap;
    int pick = 0;
    for (size_t i = 0; i < db->nholders; i++) {
        const wt_account_holder *h = &db->holders[i];
        char num[16], m[40];
        snprintf(num, sizeof num, "%u", (unsigned)h->number);
        money_text(wt_db_account_balance(db, (wt_account){WT_ACCOUNT_HOLDER, h->number}), m);
        const char *cells[] = {num, h->name, h->contact, h->phone, m};
        int row = ui_lv_add(lv, (LPARAM)h->number, cells, 5);
        if (h->number == select)
            pick = row;
    }
    ui_lv_select(lv, pick);
    bool any = db->nholders > 0;
    ui_enable(dlg, IDC_AC_EDIT, any);
    ui_enable(dlg, IDC_AC_REMOVE, any);
}

static uint32_t selected_holder(HWND dlg)
{
    HWND lv = GetDlgItem(dlg, IDC_AC_LIST);
    int sel = ui_lv_selected(lv);
    return sel < 0 ? 0 : (uint32_t)ui_lv_tag(lv, sel);
}

static INT_PTR CALLBACK holders_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    bool *changed = (bool *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        holders_fill(dlg, 0);
        return TRUE;
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom == IDC_AC_LIST && (nm->code == NM_DBLCLK || nm->code == NM_RETURN))
            PostMessageW(dlg, WM_COMMAND, IDC_AC_EDIT, 0);
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        uint32_t no = selected_holder(dlg);
        if (id == IDC_AC_ADD) {
            size_t before = g_app.snap.nholders;
            if (dlg_holder(dlg, 0)) {
                *changed = true;
                holders_fill(dlg, g_app.snap.nholders > before
                                      ? g_app.snap.holders[g_app.snap.nholders - 1].number
                                      : 0);
            }
        } else if (id == IDC_AC_EDIT && no) {
            if (dlg_holder(dlg, no)) {
                *changed = true;
                holders_fill(dlg, no);
            }
        } else if (id == IDC_AC_REMOVE && no) {
            const wt_account_holder *h = wt_db_holder(&g_app.snap, no);
            if (!h || ui_msg(dlg, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2,
                             TR("Remove account holder %u, %s?"), (unsigned)no, h->name) != IDYES)
                return TRUE;
            wt_db db;
            if (!app_begin(&db))
                return TRUE;
            wt_status st = wt_db_remove_holder(&db, no);
            if (st != WT_OK) {
                app_abort(&db);
                if (st == WT_ERR_CONFLICT)
                    ui_msg(dlg, MB_ICONWARNING,
                           TR("This account holder still owes money, so it can't be removed."));
                else
                    ui_error(dlg, TR("Removing the account holder failed"), st);
                return TRUE;
            }
            if (app_commit(&db))
                *changed = true;
            holders_fill(dlg, 0);
        } else if (id == IDCANCEL || id == IDOK) {
            EndDialog(dlg, IDCANCEL);
        }
        return TRUE;
    }
    }
    return FALSE;
}

bool dlg_holders(HWND owner)
{
    bool changed = false;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_HOLDERS), owner, holders_proc,
                    (LPARAM)&changed);
    return changed;
}
