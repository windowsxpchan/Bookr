/* Bookr GUI - service contracts: the contract form with its payments,
 * and taking a payment. The list of contracts is one of the list windows
 * (dlg_lists.c). */
#include "gui.h"

#include "invoice.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char number[WT_CONTRACT_NO_LEN + 1]; /* "" until saved */
    uint32_t customer;
    bool changed;
} contract_ctx;

static const wt_customer *customer_of(uint32_t no)
{
    return wt_db_customer(&g_app.snap, no);
}

/* ------------------------------------------------------------- payment */

typedef struct {
    char number[WT_CONTRACT_NO_LEN + 1];
    bool changed;
} pay_ctx;

static INT_PTR CALLBACK pay_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    pay_ctx *cx = (pay_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        cx = (pay_ctx *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)cx);
        const wt_contract *k = wt_db_contract(&g_app.snap, cx->number);
        if (!k) {
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        const wt_customer *c = customer_of(k->customer_no);
        wt_cents due = wt_db_contract_due(&g_app.snap, k);
        char due_s[24], info[200];
        wt_format_fixed2(due, due_s);
        snprintf(info, sizeof info, TR("Contract %s for %s.\nStill to pay: %s%s."), k->number,
                 c ? c->name : "?", g_app.snap.settings.currency, due_s);
        ui_set_text(dlg, IDC_KP_INFO, info);
        ui_set_money(dlg, IDC_KP_AMOUNT, due);
        ui_combo_fill_payment(dlg, IDC_KP_METHOD);
        LRESULT acct = SendDlgItemMessageW(dlg, IDC_KP_METHOD, CB_FINDSTRINGEXACT, (WPARAM)-1,
                                           (LPARAM)trw(L"Post to account"));
        if (acct >= 0) /* a contract is paid, not posted to an account */
            SendDlgItemMessageW(dlg, IDC_KP_METHOD, CB_DELETESTRING, (WPARAM)acct, 0);
        SendDlgItemMessageW(dlg, IDC_KP_METHOD, CB_SETCURSEL, 0, 0);
        ui_set_date(dlg, IDC_KP_DATE, wt_date_today());
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        } else if (LOWORD(wp) == IDOK) {
            wt_contract_payment p = {0};
            WT_SET(p.contract, cx->number);
            if (!ui_get_money(dlg, IDC_KP_AMOUNT, 0, &p.amount, "Amount") ||
                !ui_get_text(dlg, IDC_KP_METHOD, p.method, sizeof p.method, "Paid by"))
                return TRUE;
            wt_trim(p.method);
            p.date = ui_get_date(dlg, IDC_KP_DATE);
            wt_db db;
            if (!app_begin(&db))
                return TRUE;
            wt_status st = wt_db_add_contract_payment(&db, &p);
            if (st != WT_OK) {
                wt_contract *k = wt_db_contract(&db, cx->number);
                wt_cents due = k ? wt_db_contract_due(&db, k) : 0;
                app_abort(&db);
                if (st == WT_ERR_CONFLICT) {
                    ui_msg(dlg, MB_ICONWARNING, TR("This contract has been cancelled."));
                } else if (st == WT_ERR_INVALID) {
                    char m[24];
                    wt_format_fixed2(due, m);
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

bool dlg_contract_payment(HWND owner, const char *number)
{
    const wt_contract *k = wt_db_contract(&g_app.snap, number);
    if (!k)
        return false;
    if (k->cancelled) {
        ui_msg(owner, MB_ICONINFORMATION, TR("Contract %s has been cancelled: nothing more is owed "
                                          "on it."), k->number);
        return false;
    }
    if (wt_db_contract_due(&g_app.snap, k) <= 0) {
        ui_msg(owner, MB_ICONINFORMATION, TR("Contract %s is paid in full."), k->number);
        return false;
    }
    pay_ctx cx = {0};
    WT_SET(cx.number, k->number);
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_CONTRACT_PAY), owner, pay_proc,
                    (LPARAM)&cx);
    return cx.changed;
}

/* ---------------------------------------------------------------- form */

static void show_customer(HWND dlg, contract_ctx *cx)
{
    const wt_customer *c = customer_of(cx->customer);
    char t[120];
    WT_SET(t, TR("(choose the customer)"));
    if (c)
        snprintf(t, sizeof t, "%u  %s%s%s", (unsigned)c->number, c->name,
                 c->phone[0] ? "  " : "", c->phone);
    ui_set_text(dlg, IDC_K_CUSTOMER, t);
}

static void fill_payments(HWND dlg, contract_ctx *cx)
{
    HWND lv = GetDlgItem(dlg, IDC_K_PAYMENTS);
    ListView_DeleteAllItems(lv);
    const wt_db *db = &g_app.snap;
    const wt_contract *k = cx->number[0] ? wt_db_contract(&g_app.snap, cx->number) : NULL;
    for (size_t i = 0; k && i < db->ncontract_payments; i++) {
        const wt_contract_payment *p = &db->contract_payments[i];
        if (strcmp(p->contract, k->number) != 0)
            continue;
        char id[16], date[11], amount[24];
        snprintf(id, sizeof id, "%u", (unsigned)p->id);
        wt_date_format(p->date, date);
        wt_format_fixed2(p->amount, amount);
        const char *cells[] = {id, date, amount, p->method, p->cancelled ? TR("Cancelled") : ""};
        ui_lv_add(lv, (LPARAM)p->id, cells, 5);
    }
    char t[200] = "";
    if (k) {
        char fee[24], paid[24], due[24], cost[24];
        wt_format_fixed2(k->fee, fee);
        wt_format_fixed2(wt_db_contract_paid(db, k), paid);
        wt_format_fixed2(wt_db_contract_due(db, k), due);
        wt_format_fixed2(wt_db_contract_cost(db, k), cost);
        snprintf(t, sizeof t, TR("Fee: %s\nPaid: %s\nStill to pay: %s\nDiscount given: %s"), fee,
                 paid, due, cost);
    } else {
        WT_SET(t, "Save the contract to take payments.");
    }
    ui_set_text(dlg, IDC_K_BALANCE, t);
}

/* Enable what fits the contract's state, and show the state. */
static void refresh_state(HWND dlg, contract_ctx *cx)
{
    const wt_contract *k = cx->number[0] ? wt_db_contract(&g_app.snap, cx->number) : NULL;
    bool cancelled = k && k->cancelled;
    char title[64], state[160];
    WT_SET(state, TR("New contract"));
    snprintf(title, sizeof title, TR("Service contract %s"), k ? k->number : TR("(new)"));
    ui_set_window_text(dlg, title);
    ui_set_text(dlg, IDC_K_NUMBER, k ? k->number : TR("(new)"));
    if (k) {
        wt_contract_state s = wt_contract_state_on(k, wt_date_today());
        if (s == WT_CONTRACT_CANCELLED) {
            char d[11];
            wt_date_format(k->cancelled_on, d);
            snprintf(state, sizeof state, TR("Cancelled from %s: it can no longer be changed."), d);
        } else {
            WT_SET(state, wt_contract_state_name(s));
        }
    }
    ui_set_text(dlg, IDC_K_STATE, state);
    int edits[] = {IDC_K_CHOOSE, IDC_K_DESC, IDC_K_START, IDC_K_END, IDC_K_FEE,
                   IDC_K_LABOUR, IDC_K_PARTS, IDC_K_NOTES, IDOK, IDC_K_CANCEL};
    for (size_t i = 0; i < WT_ARRAY_LEN(edits); i++)
        ui_enable(dlg, edits[i], !cancelled);
    ui_enable(dlg, IDC_K_PAY, !cancelled && (!k || wt_db_contract_due(&g_app.snap, k) > 0));
    ui_enable(dlg, IDC_K_CANCEL, k && !cancelled);
    ui_enable(dlg, IDC_K_UNPAY, k != NULL);
    /* only a contract with no payments taken can be moved to someone else */
    bool paid = false;
    for (size_t i = 0; k && i < g_app.snap.ncontract_payments; i++)
        paid |= strcmp(g_app.snap.contract_payments[i].contract, k->number) == 0;
    if (paid)
        ui_enable(dlg, IDC_K_CHOOSE, false);
    fill_payments(dlg, cx);
}

static void load(HWND dlg, contract_ctx *cx)
{
    const wt_contract *k = cx->number[0] ? wt_db_contract(&g_app.snap, cx->number) : NULL;
    if (k) {
        cx->customer = k->customer_no;
        ui_set_text(dlg, IDC_K_DESC, k->description);
        ui_set_date(dlg, IDC_K_START, k->start);
        ui_set_date(dlg, IDC_K_END, k->end);
        ui_set_money(dlg, IDC_K_FEE, k->fee);
        ui_set_money(dlg, IDC_K_LABOUR, k->labour_bp);
        ui_set_money(dlg, IDC_K_PARTS, k->parts_bp);
        ui_set_multiline(dlg, IDC_K_NOTES, k->notes, sizeof k->notes - 1);
    } else {
        wt_date today = wt_date_today(), next = {today.year + 1, today.month, today.day};
        if (!wt_date_valid(next))
            next.day--; /* 29 February */
        ui_set_date(dlg, IDC_K_START, today);
        ui_set_date(dlg, IDC_K_END, wt_date_add_days(next, -1));
        ui_set_multiline(dlg, IDC_K_NOTES, "", sizeof k->notes - 1);
    }
    show_customer(dlg, cx);
    refresh_state(dlg, cx);
}

static bool read_percent(HWND dlg, int id, int64_t *bp, const char *what)
{
    if (!ui_get_money(dlg, id, 0, bp, what))
        return false;
    if (*bp < 0 || *bp > 10000) {
        ui_msg(dlg, MB_ICONWARNING, TR("%s must be a percentage from 0 to 100."), what);
        SetFocus(GetDlgItem(dlg, id));
        return false;
    }
    return true;
}

/* Save the form (adding the contract when new). False, after saying why,
 * if something is wrong; messages come after the transaction is closed. */
static bool save(HWND dlg, contract_ctx *cx)
{
    wt_contract k = {0};
    if (cx->number[0]) {
        const wt_contract *cur = wt_db_contract(&g_app.snap, cx->number);
        if (!cur)
            return false;
        k = *cur;
    }
    k.customer_no = cx->customer;
    if (!k.customer_no) {
        ui_msg(dlg, MB_ICONWARNING, TR("Choose the customer first."));
        SetFocus(GetDlgItem(dlg, IDC_K_CHOOSE));
        return false;
    }
    if (!ui_get_text(dlg, IDC_K_DESC, k.description, sizeof k.description, "Description") ||
        !ui_get_money(dlg, IDC_K_FEE, 0, &k.fee, "Contract fee") ||
        !read_percent(dlg, IDC_K_LABOUR, &k.labour_bp, "The discount on labour") ||
        !read_percent(dlg, IDC_K_PARTS, &k.parts_bp, "The discount on parts") ||
        !ui_get_multiline(dlg, IDC_K_NOTES, k.notes, sizeof k.notes, "The notes"))
        return false;
    wt_trim(k.description);
    if (!k.description[0]) {
        ui_msg(dlg, MB_ICONWARNING, TR("Describe the contract, e.g. \"Annual care plan\"."));
        SetFocus(GetDlgItem(dlg, IDC_K_DESC));
        return false;
    }
    if (k.fee < 0) {
        ui_msg(dlg, MB_ICONWARNING, TR("The fee can't be negative."));
        SetFocus(GetDlgItem(dlg, IDC_K_FEE));
        return false;
    }
    k.start = ui_get_date(dlg, IDC_K_START);
    k.end = ui_get_date(dlg, IDC_K_END);
    if (wt_date_compare(k.start, k.end) > 0) {
        ui_msg(dlg, MB_ICONWARNING, TR("The contract must end on or after the day it starts."));
        SetFocus(GetDlgItem(dlg, IDC_K_END));
        return false;
    }
    wt_db db;
    if (!app_begin(&db))
        return false;
    wt_cents paid = 0;
    wt_status st;
    if (cx->number[0]) {
        wt_contract *cur = wt_db_contract(&db, cx->number);
        paid = cur ? wt_db_contract_paid(&db, cur) : 0;
        st = wt_db_update_contract(&db, &k);
    } else {
        st = wt_db_add_contract(&db, &k);
    }
    if (st != WT_OK) {
        app_abort(&db);
        if (st == WT_ERR_CONFLICT) {
            ui_msg(dlg, MB_ICONWARNING, TR("This contract has been cancelled."));
        } else if (st == WT_ERR_INVALID && k.fee < paid) {
            char m[24];
            wt_format_fixed2(paid, m);
            ui_msg(dlg, MB_ICONWARNING, TR("%s has already been paid: the fee can't be less."), m);
        } else if (st == WT_ERR_NOT_FOUND) {
            ui_msg(dlg, MB_ICONWARNING, TR("That customer no longer exists."));
        } else {
            ui_error(dlg, TR("Saving the contract failed"), st);
        }
        return false;
    }
    if (!app_commit(&db))
        return false;
    WT_SET(cx->number, k.number);
    cx->changed = true;
    return true;
}

static wt_status write_contract_page(const void *arg, const char *path)
{
    const wt_contract *k = wt_db_contract(&g_app.snap, arg);
    return k ? wt_contract_write(&g_app.snap, k, path) : WT_ERR_NOT_FOUND;
}

static void cancel_payment(HWND dlg, contract_ctx *cx)
{
    HWND lv = GetDlgItem(dlg, IDC_K_PAYMENTS);
    int sel = ui_lv_selected(lv);
    if (sel < 0) {
        ui_msg(dlg, MB_ICONINFORMATION, TR("Select the payment in the list first."));
        return;
    }
    uint32_t id = (uint32_t)ui_lv_tag(lv, sel);
    const wt_contract_payment *p = wt_db_contract_payment(&g_app.snap, id);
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
    wt_status st = wt_db_cancel_contract_payment(&db, id);
    if (st != WT_OK) {
        app_abort(&db);
        ui_error(dlg, TR("Cancelling the payment failed"), st);
        return;
    }
    if (app_commit(&db))
        cx->changed = true;
    refresh_state(dlg, cx);
}

static void cancel_contract(HWND dlg, contract_ctx *cx)
{
    if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2,
               TR("Cancel contract %s from today?\n\nRepairs booked in from today on no longer get "
               "its discounts, nothing more is owed on it, and it can't be changed again."),
               cx->number) != IDYES)
        return;
    wt_db db;
    if (!app_begin(&db))
        return;
    wt_status st = wt_db_cancel_contract(&db, cx->number, wt_date_today());
    if (st != WT_OK) {
        app_abort(&db);
        ui_error(dlg, TR("Cancelling the contract failed"), st);
        return;
    }
    if (app_commit(&db))
        cx->changed = true;
    refresh_state(dlg, cx);
}

static INT_PTR CALLBACK contract_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    contract_ctx *cx = (contract_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        cx = (contract_ctx *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)cx);
        static const wchar_t *const cols[] = {L"No.", L"Date", L"Amount", L"Paid by", L""};
        static const int widths[] = {-40, 80, -70, 100, 70};
        ui_lv_setup(GetDlgItem(dlg, IDC_K_PAYMENTS), cols, widths, 5);
        SendDlgItemMessageW(dlg, IDC_K_DESC, EM_LIMITTEXT, 60, 0);
        load(dlg, cx);
        SetFocus(GetDlgItem(dlg, IDC_K_DESC));
        return FALSE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_K_CHOOSE: {
            uint32_t no;
            if (dlg_pick_customer(dlg, &no)) {
                cx->customer = no;
                show_customer(dlg, cx);
            }
            break;
        }
        case IDC_K_PAY:
            /* a new or changed contract is saved first */
            if (save(dlg, cx)) {
                if (dlg_contract_payment(dlg, cx->number))
                    cx->changed = true;
                refresh_state(dlg, cx);
            }
            break;
        case IDC_K_UNPAY: cancel_payment(dlg, cx); break;
        case IDC_K_PRINT: {
            const wt_contract *k = cx->number[0] ? wt_db_contract(&g_app.snap, cx->number) : NULL;
            if (!(k && k->cancelled) && !save(dlg, cx))
                break;
            refresh_state(dlg, cx);
            char name[48];
            snprintf(name, sizeof name, "contract-%s.html", cx->number);
            ui_make_page(dlg, "contracts", name, write_contract_page, cx->number);
            break;
        }
        case IDC_K_CANCEL: cancel_contract(dlg, cx); break;
        case IDOK:
            if (save(dlg, cx))
                EndDialog(dlg, IDOK);
            break;
        case IDCANCEL: EndDialog(dlg, IDCANCEL); break;
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_contract(HWND owner, const char *number, uint32_t customer)
{
    contract_ctx cx = {0};
    if (number) {
        const wt_contract *k = wt_db_contract(&g_app.snap, number);
        if (!k)
            return false;
        WT_SET(cx.number, k->number);
    } else {
        cx.customer = customer;
        if (!cx.customer && !dlg_pick_customer(owner, &cx.customer))
            return false;
    }
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_CONTRACT), owner, contract_proc,
                    (LPARAM)&cx);
    return cx.changed;
}
