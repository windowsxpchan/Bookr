/* Bookr GUI - lay-bys: starting one, the lay-by with its payments, and
 * taking a payment. The list of lay-bys is one of the list windows
 * (dlg_lists.c). See layby.h. */
#include "gui.h"

#include "invoice.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static wt_status write_page(const void *arg, const char *path)
{
    const wt_layby *l = wt_db_layby(&g_app.snap, arg);
    return l ? wt_layby_write(&g_app.snap, l, path) : WT_ERR_NOT_FOUND;
}

static void print_statement(HWND owner, const char *number)
{
    char name[48];
    snprintf(name, sizeof name, "layby-%s.html", number);
    ui_make_page(owner, "statements", name, write_page, number);
}

static void fill_methods(HWND dlg, int id)
{
    ui_combo_fill_payment(dlg, id);
    LRESULT acct = SendDlgItemMessageW(dlg, id, CB_FINDSTRINGEXACT, (WPARAM)-1,
                                       (LPARAM)trw(L"Post to account"));
    if (acct >= 0) /* a lay-by is paid as it goes, not posted to an account */
        SendDlgItemMessageW(dlg, id, CB_DELETESTRING, (WPARAM)acct, 0);
    SendDlgItemMessageW(dlg, id, CB_SETCURSEL, 0, 0);
}

/* ------------------------------------------------------------- payment */

typedef struct {
    char number[WT_LAYBY_NO_LEN + 1];
    bool changed;
} pay_ctx;

static INT_PTR CALLBACK pay_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    pay_ctx *cx = (pay_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        cx = (pay_ctx *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)cx);
        SetWindowTextW(dlg, trw(L"Lay-by payment"));
        const wt_layby *l = wt_db_layby(&g_app.snap, cx->number);
        const wt_customer *c = wt_db_customer(&g_app.snap, l->customer_no);
        wt_cents due = wt_db_layby_due(&g_app.snap, l);
        char due_s[24], info[240];
        wt_format_fixed2(due, due_s);
        snprintf(info, sizeof info, TR("Lay-by %s for %s: %s.\nStill to pay: %s%s."), l->number,
                 c ? c->name : "?", l->description, g_app.snap.settings.currency, due_s);
        ui_set_text(dlg, IDC_KP_INFO, info);
        ui_set_money(dlg, IDC_KP_AMOUNT, due);
        fill_methods(dlg, IDC_KP_METHOD);
        ui_set_date(dlg, IDC_KP_DATE, wt_date_today());
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        } else if (LOWORD(wp) == IDOK) {
            wt_layby_payment p = {0};
            WT_SET(p.layby, cx->number);
            if (!ui_get_money(dlg, IDC_KP_AMOUNT, 0, &p.amount, "Amount") ||
                !ui_get_text(dlg, IDC_KP_METHOD, p.method, sizeof p.method, "Paid by"))
                return TRUE;
            wt_trim(p.method);
            p.date = ui_get_date(dlg, IDC_KP_DATE);
            wt_db db;
            if (!app_begin(&db))
                return TRUE;
            wt_status st = wt_db_add_layby_payment(&db, &p);
            if (st != WT_OK) {
                wt_layby *l = wt_db_layby(&db, cx->number);
                wt_cents due = l ? wt_db_layby_due(&db, l) : 0;
                app_abort(&db);
                if (st == WT_ERR_CONFLICT) {
                    ui_msg(dlg, MB_ICONWARNING, TR("This lay-by has been released or cancelled."));
                } else if (st == WT_ERR_INVALID) {
                    char m[24];
                    wt_format_fixed2(due, m);
                    if (!p.method[0])
                        ui_msg(dlg, MB_ICONWARNING, TR("Choose how it was paid."));
                    else
                        ui_msg(dlg, MB_ICONWARNING,
                               TR("Enter an amount from 0.01 up to what is still to pay (%s)."), m);
                    SetFocus(GetDlgItem(dlg, IDC_KP_AMOUNT));
                } else {
                    ui_error(dlg, TR("Taking the payment failed"), st);
                }
                return TRUE;
            }
            if (app_commit(&db)) {
                cx->changed = true;
                EndDialog(dlg, IDOK);
            }
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_layby_payment(HWND owner, const char *number)
{
    const wt_layby *l = wt_db_layby(&g_app.snap, number);
    if (!l)
        return false;
    if (l->released || l->cancelled) {
        ui_msg(owner, MB_ICONINFORMATION, TR("Lay-by %s has been %s: nothing more is owed on it."),
               l->number, l->released ? "released" : "cancelled");
        return false;
    }
    if (wt_db_layby_due(&g_app.snap, l) <= 0) {
        ui_msg(owner, MB_ICONINFORMATION, TR("Lay-by %s is paid in full: release the item."),
               l->number);
        return false;
    }
    pay_ctx cx = {0};
    WT_SET(cx.number, l->number);
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_CONTRACT_PAY), owner, pay_proc,
                    (LPARAM)&cx);
    return cx.changed;
}

/* ------------------------------------------------------------- the lay-by */

typedef struct {
    char number[WT_LAYBY_NO_LEN + 1];
    bool changed;
} layby_ctx;

static void refresh(HWND dlg, layby_ctx *cx)
{
    const wt_db *db = &g_app.snap;
    const wt_layby *l = wt_db_layby(&g_app.snap, cx->number);
    if (!l)
        return;
    const wt_customer *c = wt_db_customer(&g_app.snap, l->customer_no);
    char head[400], d[11];
    wt_date_format(l->created, d);
    snprintf(head, sizeof head, TR("%s, started %s: %s\n%s%s%s\n%s%s%s%s"), l->number, d,
             wt_layby_state_name(wt_layby_state_of(l)), c ? c->name : "?",
             c && (c->phone[0] || c->mobile[0]) ? ", " : "",
             c ? (c->phone[0] ? c->phone : c->mobile) : "", l->description,
             l->stock_no[0] ? TR(" (stock ") : "", l->stock_no, l->stock_no[0] ? ")" : "");
    if (l->serial[0]) {
        size_t n = strlen(head);
        snprintf(head + n, sizeof head - n, TR(", serial %s"), l->serial);
    }
    ui_set_text(dlg, IDC_LB_HEAD, head);

    HWND lv = GetDlgItem(dlg, IDC_LB_PAYMENTS);
    ListView_DeleteAllItems(lv);
    for (size_t i = 0; i < db->nlayby_payments; i++) {
        const wt_layby_payment *p = &db->layby_payments[i];
        if (strcmp(p->layby, l->number) != 0)
            continue;
        char id[16], date[11], amount[24];
        snprintf(id, sizeof id, "%u", (unsigned)p->id);
        wt_date_format(p->date, date);
        wt_format_fixed2(p->amount, amount);
        const char *cells[] = {id, date, amount, p->method, p->cancelled ? TR("Cancelled") : ""};
        ui_lv_add(lv, (LPARAM)p->id, cells, 5);
    }
    char price[24], paid[24], due[24], t[160];
    wt_format_fixed2(l->price, price);
    wt_format_fixed2(wt_db_layby_paid(db, l), paid);
    wt_format_fixed2(wt_db_layby_due(db, l), due);
    snprintf(t, sizeof t, TR("Price: %s\nPaid: %s\nStill to pay: %s"), price, paid, due);
    ui_set_text(dlg, IDC_LB_BALANCE, t);
    bool open = wt_layby_state_of(l) == WT_LAYBY_OPEN;
    ui_enable(dlg, IDC_LB_PAY, open && wt_db_layby_due(db, l) > 0);
    ui_enable(dlg, IDC_LB_UNPAY, open);
    ui_enable(dlg, IDC_LB_RELEASE, open);
    ui_enable(dlg, IDC_LB_CANCEL, open);
}

static bool change(HWND dlg, layby_ctx *cx, wt_status (*fn)(wt_db *, const char *), const char *what)
{
    wt_db db;
    if (!app_begin(&db))
        return false;
    wt_status st = fn(&db, cx->number);
    if (st != WT_OK) {
        wt_layby *l = wt_db_layby(&db, cx->number);
        char due[24] = "";
        if (l)
            wt_format_fixed2(wt_db_layby_due(&db, l), due);
        app_abort(&db);
        if (st == WT_ERR_CONFLICT && fn == wt_db_release_layby)
            ui_msg(dlg, MB_ICONWARNING,
                   TR("The item can be released once it is paid for in full. Still to pay: %s."),
                   due);
        else if (st == WT_ERR_CONFLICT)
            ui_msg(dlg, MB_ICONWARNING,
                   TR("Payments have been taken on this lay-by. Refund them and cancel each payment "
                   "first, then cancel the lay-by."));
        else
            ui_error(dlg, what, st);
        return false;
    }
    if (app_commit(&db))
        cx->changed = true;
    refresh(dlg, cx);
    return true;
}

static void cancel_payment(HWND dlg, layby_ctx *cx)
{
    HWND lv = GetDlgItem(dlg, IDC_LB_PAYMENTS);
    int sel = ui_lv_selected(lv);
    if (sel < 0) {
        ui_msg(dlg, MB_ICONINFORMATION, TR("Select the payment in the list first."));
        return;
    }
    uint32_t id = (uint32_t)ui_lv_tag(lv, sel);
    const wt_layby_payment *p = wt_db_layby_payment(&g_app.snap, id);
    if (!p)
        return;
    if (p->cancelled) {
        ui_msg(dlg, MB_ICONINFORMATION, TR("That payment is already cancelled."));
        return;
    }
    char m[24];
    wt_format_fixed2(p->amount, m);
    if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2,
               TR("Cancel payment %u of %s (%s)?\n\nIt is kept in the list, marked cancelled, and "
               "the amount is owed again."),
               (unsigned)id, m, p->method) != IDYES)
        return;
    wt_db db;
    if (!app_begin(&db))
        return;
    wt_status st = wt_db_cancel_layby_payment(&db, id);
    if (st != WT_OK) {
        app_abort(&db);
        ui_error(dlg, TR("Cancelling the payment failed"), st);
        return;
    }
    if (app_commit(&db))
        cx->changed = true;
    refresh(dlg, cx);
}

static INT_PTR CALLBACK layby_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    layby_ctx *cx = (layby_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        cx = (layby_ctx *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)cx);
        static const wchar_t *const cols[] = {L"No.", L"Date", L"Amount", L"Paid by", L""};
        static const int widths[] = {-40, 80, -70, 110, 70};
        ui_lv_setup(GetDlgItem(dlg, IDC_LB_PAYMENTS), cols, widths, 5);
        char title[40];
        snprintf(title, sizeof title, TR("Lay-by %s"), cx->number);
        ui_set_window_text(dlg, title);
        refresh(dlg, cx);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_LB_PAY:
            if (dlg_layby_payment(dlg, cx->number))
                cx->changed = true;
            refresh(dlg, cx);
            break;
        case IDC_LB_UNPAY: cancel_payment(dlg, cx); break;
        case IDC_LB_RELEASE: {
            const wt_layby *l = wt_db_layby(&g_app.snap, cx->number);
            if (l && wt_db_layby_due(&g_app.snap, l) == 0 &&
                ui_msg(dlg, MB_YESNO | MB_ICONQUESTION,
                       TR("Release %s to the customer? It's paid in full; after this its payments "
                       "can't be cancelled."),
                       l->description) != IDYES)
                break;
            change(dlg, cx, wt_db_release_layby, TR("Releasing the item failed"));
            break;
        }
        case IDC_LB_CANCEL: {
            const wt_layby *l = wt_db_layby(&g_app.snap, cx->number);
            if (l && wt_db_layby_paid(&g_app.snap, l) == 0 &&
                ui_msg(dlg, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2,
                       TR("Cancel lay-by %s?%s"), l->number,
                       l->stock_no[0] ? TR(" The item goes back into stock.") : "") != IDYES)
                break;
            change(dlg, cx, wt_db_cancel_layby, TR("Cancelling the lay-by failed"));
            break;
        }
        case IDC_LB_PRINT: print_statement(dlg, cx->number); break;
        case IDOK:
        case IDCANCEL: EndDialog(dlg, IDOK); break;
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_layby(HWND owner, const char *number)
{
    const wt_layby *l = wt_db_layby(&g_app.snap, number);
    if (!l)
        return false;
    layby_ctx cx = {0};
    WT_SET(cx.number, l->number);
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_LAYBY), owner, layby_proc, (LPARAM)&cx);
    return cx.changed;
}

/* ------------------------------------------------------------ new lay-by */

typedef struct {
    uint32_t customer;
    char stock_no[WT_STOCK_NO_LEN + 1];
    char made[WT_LAYBY_NO_LEN + 1];
} new_ctx;

static void show_choice(HWND dlg, new_ctx *cx)
{
    const wt_customer *c = wt_db_customer(&g_app.snap, cx->customer);
    char t[160];
    snprintf(t, sizeof t, "%s", c ? c->name : TR("(choose the customer)"));
    ui_set_text(dlg, IDC_LN_CUSTOMER, t);
}

static INT_PTR CALLBACK new_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    new_ctx *cx = (new_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        cx = (new_ctx *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)cx);
        show_choice(dlg, cx);
        SendDlgItemMessageW(dlg, IDC_LN_DESC, EM_LIMITTEXT, 60, 0);
        SendDlgItemMessageW(dlg, IDC_LN_SERIAL, EM_LIMITTEXT, 30, 0);
        fill_methods(dlg, IDC_LN_METHOD);
        ui_set_check(dlg, IDC_LN_PRINT, true);
        ui_set_money(dlg, IDC_LN_FIRST, 0);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_LN_CHOOSE_CUST: {
            uint32_t no;
            if (dlg_pick_customer(dlg, &no)) {
                cx->customer = no;
                show_choice(dlg, cx);
            }
            break;
        }
        case IDC_LN_CHOOSE_STOCK: {
            char no[WT_STOCK_NO_LEN + 1];
            if (!dlg_pick_stock_item(dlg, no))
                break;
            const wt_stock_item *s = wt_db_stock(&g_app.snap, no);
            if (!s)
                break;
            WT_SET(cx->stock_no, s->number);
            ui_set_text(dlg, IDC_LN_DESC, s->description);
            if (s->price != WT_PRICE_FLEXIBLE)
                ui_set_money(dlg, IDC_LN_PRICE, s->price);
            if (s->quantity <= 0)
                ui_msg(dlg, MB_ICONWARNING, TR("%s shows %lld in stock."), s->description,
                       (long long)s->quantity);
            break;
        }
        case IDOK: {
            wt_layby l = {0};
            wt_cents first = 0;
            char method[21] = "";
            l.customer_no = cx->customer;
            WT_SET(l.stock_no, cx->stock_no);
            if (!ui_get_text(dlg, IDC_LN_DESC, l.description, sizeof l.description, "Item") ||
                !ui_get_text(dlg, IDC_LN_SERIAL, l.serial, sizeof l.serial, "Serial number") ||
                !ui_get_money(dlg, IDC_LN_PRICE, 0, &l.price, "Price") ||
                !ui_get_money(dlg, IDC_LN_FIRST, 0, &first, "First payment") ||
                !ui_get_text(dlg, IDC_LN_METHOD, method, sizeof method, "Paid by"))
                break;
            const char *problem = !cx->customer             ? TR("Choose the customer.")
                                  : !l.description[0]       ? TR("Choose the stock item or type the item.")
                                  : l.price <= 0            ? TR("Type the price.")
                                  : first > l.price         ? TR("The first payment is more than the price.")
                                  : first > 0 && !method[0] ? TR("Choose how the first payment was made.")
                                                            : NULL;
            if (problem) {
                ui_msg(dlg, MB_ICONWARNING, "%s", problem);
                break;
            }
            wt_db db;
            if (!app_begin(&db))
                break;
            wt_status st = wt_db_add_layby(&db, &l, first, method);
            if (st != WT_OK) {
                app_abort(&db);
                ui_error(dlg, TR("Starting the lay-by failed"), st);
                break;
            }
            if (!app_commit(&db))
                break;
            WT_SET(cx->made, l.number);
            if (ui_get_check(dlg, IDC_LN_PRINT))
                print_statement(dlg, l.number);
            EndDialog(dlg, IDOK);
            break;
        }
        case IDCANCEL: EndDialog(dlg, IDCANCEL); break;
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_new_layby(HWND owner)
{
    new_ctx cx = {0};
    if (!dlg_pick_customer(owner, &cx.customer))
        return false;
    if (DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_LAYBY_NEW), owner, new_proc,
                        (LPARAM)&cx) != IDOK)
        return false;
    dlg_layby(owner, cx.made);
    return true;
}
