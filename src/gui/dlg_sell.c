/* Bookr GUI - selling stock over the counter. */
#include "gui.h"

#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SELL_MAX_ITEMS 100

typedef struct {
    uint32_t customer_no; /* WT_WALK_IN = walk-in */
    wt_stock_pick items[SELL_MAX_ITEMS];
    size_t nitems;
    bool changed;
} sell_ctx;

/* A preview ticket priced from the snapshot, for the list and totals. */
static void build_preview(const sell_ctx *cx, wt_ticket *t)
{
    wt_ticket_init(t);
    t->sale = true;
    for (size_t i = 0; i < cx->nitems; i++) {
        const wt_stock_pick *p = &cx->items[i];
        const wt_stock_item *s = wt_db_stock(&g_app.snap, p->stock_no);
        wt_charge c = {0};
        c.kind = WT_CHARGE_STOCK;
        c.inventory = true;
        WT_SET(c.stock_no, p->stock_no);
        WT_SET(c.description, s ? s->description : p->stock_no);
        c.quantity = p->qty;
        c.unit = p->price >= 0 ? p->price : (s ? s->price : 0);
        c.discount_bp = p->discount_bp;
        c.taxable = s ? s->taxable : true;
        wt_ticket_add_charge(t, &c);
    }
}

static void refresh(HWND dlg, sell_ctx *cx)
{
    HWND lv = GetDlgItem(dlg, IDC_SL_ITEMS);
    ListView_DeleteAllItems(lv);
    wt_ticket t;
    build_preview(cx, &t);
    for (size_t i = 0; i < t.ncharges; i++) {
        const wt_charge *c = &t.charges[i];
        char qty[24], each[24], disc[24] = "", amount[24];
        snprintf(qty, sizeof qty, "%lld", (long long)c->quantity);
        wt_format_fixed2(c->unit, each);
        if (c->discount_bp) {
            wt_format_fixed2(c->discount_bp, disc);
            strcat(disc, "%");
        }
        wt_format_fixed2(wt_charge_amount(c), amount);
        const char *cells[] = {c->stock_no, c->description, qty, each, disc, amount};
        ui_lv_add(lv, (LPARAM)i, cells, 6);
    }

    wt_cents discount = 0;
    char dbuf[64];
    ui_get_text(dlg, IDC_SL_DISCOUNT, dbuf, sizeof dbuf, "Discount");
    if (dbuf[0] && wt_parse_fixed2(dbuf, &discount) != WT_OK)
        discount = 0;
    t.discount = discount;
    wt_totals tot = wt_ticket_totals(&t, g_app.snap.settings.tax_rate_bp);
    char sub[24], tax[24], total[24], text[160];
    wt_format_fixed2(tot.subtotal, sub);
    wt_format_fixed2(tot.tax, tax);
    wt_format_fixed2(tot.total, total);
    snprintf(text, sizeof text, TR("Subtotal\t%s\nTax\t%s\nTotal\t%s%s"), sub, tax,
             g_app.snap.settings.currency, total);
    ui_set_text(dlg, IDC_SL_TOTAL, text);
    wt_ticket_free(&t);

    const wt_customer *c = cx->customer_no ? wt_db_customer(&g_app.snap, cx->customer_no) : NULL;
    ui_set_text(dlg, IDC_SL_CUSTOMER, c ? c->name : "");
    ui_set_check(dlg, IDC_SL_WALKIN, cx->customer_no == WT_WALK_IN);
    ui_set_check(dlg, IDC_SL_EXISTING, cx->customer_no != WT_WALK_IN);
    ui_enable(dlg, IDOK, cx->nitems > 0);
}

static bool complete_sale(HWND dlg, sell_ctx *cx)
{
    char method[21];
    wt_cents discount;
    if (!ui_get_text(dlg, IDC_SL_METHOD, method, sizeof method, "Payment method") ||
        !ui_get_money(dlg, IDC_SL_DISCOUNT, 0, &discount, "Discount"))
        return false;
    if (!method[0]) {
        ui_msg(dlg, MB_ICONWARNING, TR("Choose the payment method."));
        return false;
    }
    if (wt_is_account_method(wt_trim(method)) && cx->customer_no == WT_WALK_IN) {
        ui_msg(dlg, MB_ICONWARNING,
               TR("A walk-in sale can't be posted to an account: choose the customer first."));
        return false;
    }

    wt_db db;
    if (!app_begin(&db))
        return false;
    wt_ticket t;
    wt_ticket_init(&t);
    t.sale = true;
    t.customer_no = cx->customer_no;
    t.received = wt_date_today();
    t.collect_date = t.received;
    t.collected = true;
    t.closed = true;
    t.discount = discount;
    WT_SET(t.payment_method, method);
    WT_SET(t.description, "Merchandise sale");

    wt_status st = WT_OK;
    const char *missing = NULL;
    for (size_t i = 0; i < cx->nitems && st == WT_OK; i++) {
        const wt_stock_pick *p = &cx->items[i];
        st = wt_db_charge_stock(&db, &t, p->stock_no, p->qty, p->price, p->discount_bp);
        if (st == WT_ERR_NOT_FOUND)
            missing = p->stock_no;
    }
    if (st == WT_OK)
        st = wt_db_add_ticket(&db, &t);
    if (st != WT_OK) {
        wt_ticket_free(&t);
        app_abort(&db); /* nothing saved: stock counts untouched */
        if (missing)
            ui_msg(dlg, MB_ICONERROR, TR("Stock item %s no longer exists."), missing);
        else
            ui_error(dlg, TR("Recording the sale failed"), st);
        return false;
    }
    char number[WT_TICKET_NO_LEN + 1];
    WT_SET(number, t.number);
    wt_totals tot = wt_ticket_totals(wt_db_ticket(&db, number), db.settings.tax_rate_bp);
    if (!app_commit(&db))
        return false;
    cx->changed = true;
    char total[24];
    wt_format_fixed2(tot.total, total);
    ui_msg(dlg, MB_ICONINFORMATION, TR("Sale %s recorded: %s%s paid by %s."), number,
           g_app.snap.settings.currency, total, method);
    return true;
}

static INT_PTR CALLBACK sell_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    sell_ctx *cx = (sell_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        cx = (sell_ctx *)lp;
        static const wchar_t *const cols[] = {L"Stock no.", L"Description", L"Qty", L"Each",
                                              L"Disc.", L"Amount"};
        static const int widths[] = {90, 170, -40, -60, -45, -70};
        ui_lv_setup(GetDlgItem(dlg, IDC_SL_ITEMS), cols, widths, 6);
        ui_combo_fill_payment(dlg, IDC_SL_METHOD);
        SendDlgItemMessageW(dlg, IDC_SL_METHOD, CB_SETCURSEL, 0, 0);
        refresh(dlg, cx);
        PostMessageW(dlg, WM_COMMAND, IDC_SL_ADD, 0); /* straight to the first item */
        return TRUE;
    }
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom == IDC_SL_ITEMS && nm->code == LVN_KEYDOWN &&
            ((NMLVKEYDOWN *)lp)->wVKey == VK_DELETE)
            PostMessageW(dlg, WM_COMMAND, IDC_SL_REMOVE, 0);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_SL_WALKIN:
            cx->customer_no = WT_WALK_IN;
            refresh(dlg, cx);
            break;
        case IDC_SL_EXISTING:
        case IDC_SL_CHOOSE: {
            uint32_t n;
            if (dlg_pick_customer(dlg, &n))
                cx->customer_no = n;
            refresh(dlg, cx);
            break;
        }
        case IDC_SL_ADD: {
            if (cx->nitems == SELL_MAX_ITEMS) {
                ui_msg(dlg, MB_ICONWARNING, TR("That is as many lines as one sale can hold."));
                break;
            }
            wt_stock_pick p;
            if (!dlg_pick_stock(dlg, false, &p))
                break;
            const wt_stock_item *s = wt_db_stock(&g_app.snap, p.stock_no);
            if (s && s->quantity - p.qty < 0 &&
                ui_msg(dlg, MB_YESNO | MB_ICONWARNING,
                       TR("Only %lld of %s in stock. Sell %lld anyway?"), (long long)s->quantity,
                       s->description, (long long)p.qty) != IDYES)
                break;
            cx->items[cx->nitems++] = p;
            refresh(dlg, cx);
            break;
        }
        case IDC_SL_REMOVE: {
            HWND lv = GetDlgItem(dlg, IDC_SL_ITEMS);
            int sel = ui_lv_selected(lv);
            if (sel >= 0) {
                size_t i = (size_t)ui_lv_tag(lv, sel);
                memmove(&cx->items[i], &cx->items[i + 1],
                        (cx->nitems - i - 1) * sizeof cx->items[0]);
                cx->nitems--;
                refresh(dlg, cx);
            }
            break;
        }
        case IDC_SL_DISCOUNT:
            if (HIWORD(wp) == EN_CHANGE)
                refresh(dlg, cx);
            break;
        case IDOK:
            if (complete_sale(dlg, cx))
                EndDialog(dlg, IDOK);
            break;
        case IDCANCEL:
            if (cx->nitems == 0 ||
                ui_msg(dlg, MB_YESNO | MB_ICONQUESTION, TR("Cancel this sale?")) == IDYES)
                EndDialog(dlg, IDCANCEL);
            break;
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_sell(HWND owner)
{
    sell_ctx *cx = calloc(1, sizeof *cx);
    if (!cx)
        return false;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_SELL), owner, sell_proc, (LPARAM)cx);
    bool changed = cx->changed;
    free(cx);
    return changed;
}
