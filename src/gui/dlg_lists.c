/* Bookr GUI - list windows for customers, stock and quotations. They
 * replace the tabs of the main window: each opens from the toolbar, the home
 * screen or the menus, with a search box and the buttons for its records. */
#include "gui.h"

#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    LIST_CUSTOMERS,
    LIST_STOCK,
    LIST_QUOTES,
    LIST_SUPPLIERS,
    LIST_ORDERS,
    LIST_CONTRACTS,
    LIST_LAYBYS
} list_kind;

/* lay-by filter entries */
enum { L_OPEN, L_ALL };

/* contract filter entries */
enum { K_CURRENT, K_OWING, K_ALL };

/* order filter entries */
enum { O_OUTSTANDING, O_ALL };

/* quotation filter entries */
enum { Q_OPEN, Q_ALL, Q_EXPIRED, Q_DECLINED, Q_CONVERTED };

typedef struct {
    list_kind kind;
    int initial_filter;
    HWND list;
    int sort_col;
    bool sort_desc;
    bool changed;
    bool pick;         /* suppliers: choose one (for a new order) */
    uint32_t picked;
    uint32_t supplier; /* orders: only this supplier's, or 0 */
} lists_ctx;

/* ------------------------------------------------------------------ rows */

static int fill_customers(lists_ctx *cx, const char *q)
{
    const wt_db *db = &g_app.snap;
    int n = 0;
    for (size_t i = 0; i < db->ncustomers; i++) {
        const wt_customer *c = &db->customers[i];
        if (*q && !wt_customer_matches(c, q))
            continue;
        int open = 0;
        for (size_t k = 0; k < db->ntickets; k++)
            open += db->tickets[k].customer_no == c->number && !db->tickets[k].closed;
        char num[16], op[16];
        snprintf(num, sizeof num, "%u", (unsigned)c->number);
        snprintf(op, sizeof op, "%d", open);
        const char *cells[] = {num, c->name, c->phone[0] ? c->phone : c->mobile, c->email, op};
        ui_lv_add(cx->list, (LPARAM)i, cells, 5);
        n++;
    }
    return n;
}

static int fill_stock(lists_ctx *cx, const char *q, bool low_only)
{
    const wt_db *db = &g_app.snap;
    int n = 0;
    for (size_t i = 0; i < db->nstock; i++) {
        const wt_stock_item *s = &db->stock[i];
        if ((*q && !wt_stock_matches(s, q)) || (low_only && s->quantity > s->reorder_level))
            continue;
        char qty[24], price[24] = "flexible", reorder[24];
        snprintf(qty, sizeof qty, "%lld", (long long)s->quantity);
        snprintf(reorder, sizeof reorder, "%lld", (long long)s->reorder_level);
        if (s->price != WT_PRICE_FLEXIBLE)
            wt_format_fixed2(s->price, price);
        const char *cells[] = {s->number, s->description, s->category, qty, s->unit, price,
                               reorder};
        ui_lv_add(cx->list, (LPARAM)i, cells, 7);
        n++;
    }
    return n;
}

static bool quote_wanted(const wt_quote *q, int filter, wt_date today)
{
    wt_quote_state s = wt_quote_state_of(q, today);
    switch (filter) {
    case Q_OPEN: return s == WT_QUOTE_OPEN || s == WT_QUOTE_EXPIRED;
    case Q_EXPIRED: return s == WT_QUOTE_EXPIRED;
    case Q_DECLINED: return s == WT_QUOTE_DECLINED;
    case Q_CONVERTED: return s == WT_QUOTE_CONVERTED;
    default: return true;
    }
}

static int fill_quotes(lists_ctx *cx, const char *q, int filter)
{
    const wt_db *db = &g_app.snap;
    wt_date today = wt_date_today();
    int n = 0;
    for (size_t i = 0; i < db->nquotes; i++) {
        const wt_quote *qt = &db->quotes[i];
        if (!quote_wanted(qt, filter, today))
            continue;
        const wt_customer *c = NULL;
        for (size_t k = 0; k < db->ncustomers && !c; k++)
            if (db->customers[k].number == qt->t.customer_no)
                c = &db->customers[k];
        if (*q) {
            char norm[WT_TICKET_NO_LEN + 1];
            bool hit = (wt_quote_normalize_no(q, norm) == WT_OK &&
                        strcmp(norm, qt->t.number) == 0) ||
                       wt_icontains(qt->t.description, q) || wt_icontains(qt->t.manufacturer, q) ||
                       wt_icontains(qt->t.model, q) || (c && wt_icontains(c->name, q));
            if (!hit)
                continue;
        }
        char date[11], total[24], state[32];
        wt_date_format(qt->t.received, date);
        wt_format_fixed2(wt_ticket_totals(&qt->t, db->settings.tax_rate_bp).total, total);
        wt_quote_state st = wt_quote_state_of(qt, today);
        if (st == WT_QUOTE_CONVERTED)
            snprintf(state, sizeof state, TR("Ticket %s"), qt->ticket_no);
        else
            WT_SET(state, wt_quote_state_name(st));
        const char *cells[] = {qt->t.number, date, c ? c->name : "?", qt->t.description, total,
                               state};
        ui_lv_add(cx->list, (LPARAM)i, cells, 6);
        n++;
    }
    return n;
}

static int fill_suppliers(lists_ctx *cx, const char *q)
{
    const wt_db *db = &g_app.snap;
    int n = 0;
    for (size_t i = 0; i < db->nsuppliers; i++) {
        const wt_supplier *s = &db->suppliers[i];
        if (*q && !wt_customer_matches(s, q))
            continue;
        int orders = 0;
        for (size_t k = 0; k < db->norders; k++)
            orders += db->orders[k].supplier_no == s->number;
        char num[16], no[16];
        snprintf(num, sizeof num, "%u", (unsigned)s->number);
        snprintf(no, sizeof no, "%d", orders);
        const char *cells[] = {num, s->name, s->phone[0] ? s->phone : s->mobile, s->email, no};
        ui_lv_add(cx->list, (LPARAM)i, cells, 5);
        n++;
    }
    return n;
}

typedef struct {
    const wt_db *db;
    const wt_order **hits;
    size_t n;
} order_hits;

static void collect_order(const wt_order *o, void *ctx)
{
    order_hits *h = ctx;
    h->hits[h->n++] = o;
}

static int fill_orders(lists_ctx *cx, const char *q, int filter)
{
    const wt_db *db = &g_app.snap;
    order_hits h = {db, calloc(db->norders + 1, sizeof *h.hits), 0};
    if (!h.hits)
        return 0;
    if (*q)
        wt_db_find_orders(db, q, collect_order, &h);
    else
        for (size_t i = 0; i < db->norders; i++)
            h.hits[h.n++] = &db->orders[i];
    int n = 0;
    for (size_t k = 0; k < h.n; k++) {
        const wt_order *o = h.hits[k];
        wt_order_state st = wt_order_state_of(o);
        if (filter == O_OUTSTANDING && st == WT_ORDER_COMPLETE)
            continue;
        if (cx->supplier && o->supplier_no != cx->supplier)
            continue;
        const wt_supplier *s = NULL;
        for (size_t j = 0; j < db->nsuppliers; j++)
            if (db->suppliers[j].number == o->supplier_no)
                s = &db->suppliers[j];
        char date[11], items[16], total[24];
        wt_date_format(o->created, date);
        snprintf(items, sizeof items, "%zu", o->nlines);
        wt_format_fixed2(wt_order_total(o), total);
        const char *cells[] = {o->number, date, s ? s->name : "?", items, total,
                               wt_order_state_name(st)};
        ui_lv_add(cx->list, (LPARAM)(o - db->orders), cells, 6);
        n++;
    }
    free(h.hits);
    return n;
}

static int fill_contracts(lists_ctx *cx, const char *q, int filter)
{
    const wt_db *db = &g_app.snap;
    wt_date today = wt_date_today();
    int n = 0;
    for (size_t i = 0; i < db->ncontracts; i++) {
        const wt_contract *k = &db->contracts[i];
        wt_contract_state s = wt_contract_state_on(k, today);
        wt_cents due = wt_db_contract_due(db, k);
        if ((filter == K_CURRENT && s != WT_CONTRACT_ACTIVE && s != WT_CONTRACT_FUTURE) ||
            (filter == K_OWING && due <= 0))
            continue;
        const wt_customer *c = NULL;
        for (size_t j = 0; j < db->ncustomers && !c; j++)
            if (db->customers[j].number == k->customer_no)
                c = &db->customers[j];
        if (*q) {
            char norm[WT_CONTRACT_NO_LEN + 1];
            bool hit = (wt_contract_normalize_no(q, norm) == WT_OK &&
                        strcmp(norm, k->number) == 0) ||
                       wt_icontains(k->description, q) || (c && wt_icontains(c->name, q));
            if (!hit)
                continue;
        }
        char from[11], to[11], due_s[24];
        wt_date_format(k->start, from);
        wt_date_format(k->end, to);
        wt_format_fixed2(due, due_s);
        const char *cells[] = {k->number, c ? c->name : "?", k->description, from, to, due_s,
                               wt_contract_state_name(s)};
        ui_lv_add(cx->list, (LPARAM)i, cells, 7);
        n++;
    }
    return n;
}

static int fill_laybys(lists_ctx *cx, const char *q, int filter)
{
    const wt_db *db = &g_app.snap;
    int n = 0;
    for (size_t i = 0; i < db->nlaybys; i++) {
        const wt_layby *l = &db->laybys[i];
        wt_layby_state s = wt_layby_state_of(l);
        if (filter == L_OPEN && s != WT_LAYBY_OPEN)
            continue;
        const wt_customer *c = NULL;
        for (size_t j = 0; j < db->ncustomers && !c; j++)
            if (db->customers[j].number == l->customer_no)
                c = &db->customers[j];
        if (*q) {
            char norm[WT_LAYBY_NO_LEN + 1];
            bool hit = (wt_layby_normalize_no(q, norm) == WT_OK && strcmp(norm, l->number) == 0) ||
                       wt_icontains(l->description, q) || wt_icontains(l->stock_no, q) ||
                       (c && wt_icontains(c->name, q));
            if (!hit)
                continue;
        }
        char date[11], price[24], due[24];
        wt_date_format(l->created, date);
        wt_format_fixed2(l->price, price);
        wt_format_fixed2(wt_db_layby_due(db, l), due);
        const char *cells[] = {l->number, date, c ? c->name : "?", l->description, price, due,
                               wt_layby_state_name(s)};
        ui_lv_add(cx->list, (LPARAM)i, cells, 7);
        n++;
    }
    return n;
}

static void fill(HWND dlg, lists_ctx *cx)
{
    wchar_t key[64] = L"";
    int sel = ui_lv_selected(cx->list);
    if (sel >= 0)
        ListView_GetItemText(cx->list, sel, 0, key, 64);
    char q[128];
    if (!ui_get_text(dlg, IDC_LS_SEARCH, q, sizeof q, "Search"))
        q[0] = 0;
    wt_trim(q);
    int filter = (int)SendDlgItemMessageW(dlg, IDC_LS_FILTER, CB_GETCURSEL, 0, 0);

    SendMessageW(cx->list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(cx->list);
    int n = cx->kind == LIST_CUSTOMERS ? fill_customers(cx, q)
            : cx->kind == LIST_STOCK     ? fill_stock(cx, q, filter == 1)
            : cx->kind == LIST_SUPPLIERS ? fill_suppliers(cx, q)
            : cx->kind == LIST_ORDERS    ? fill_orders(cx, q, filter)
            : cx->kind == LIST_CONTRACTS ? fill_contracts(cx, q, filter)
            : cx->kind == LIST_LAYBYS    ? fill_laybys(cx, q, filter)
                                         : fill_quotes(cx, q, filter);
    if (cx->sort_col >= 0)
        ui_lv_sort(cx->list, cx->sort_col, cx->sort_desc);
    int pick = 0;
    for (int i = 0; key[0] && i < n; i++) {
        wchar_t k[64];
        ListView_GetItemText(cx->list, i, 0, k, 64);
        if (wcscmp(k, key) == 0) {
            pick = i;
            break;
        }
    }
    ui_lv_select(cx->list, pick);
    SendMessageW(cx->list, WM_SETREDRAW, TRUE, 0);

    static const char *const nouns[][2] = {
        {TR_NOOP("%d customer"), TR_NOOP("%d customers")},   {TR_NOOP("%d stock item"), TR_NOOP("%d stock items")},
        {TR_NOOP("%d quotation"), TR_NOOP("%d quotations")}, {TR_NOOP("%d supplier"), TR_NOOP("%d suppliers")},
        {TR_NOOP("%d order"), TR_NOOP("%d orders")},         {TR_NOOP("%d contract"), TR_NOOP("%d contracts")},
        {TR_NOOP("%d lay-by"), TR_NOOP("%d lay-bys")}};
    char text[64];
    snprintf(text, sizeof text, TR(nouns[cx->kind][n != 1]), n);
    ui_set_text(dlg, IDC_LS_COUNT, text);
    int ids[] = {IDOK, IDC_LS_B2, IDC_LS_B3};
    for (size_t i = 0; i < WT_ARRAY_LEN(ids); i++)
        ui_enable(dlg, ids[i], n > 0);
}

/* ------------------------------------------------------------ the record */

/* Index into the snapshot array of the selected row, or -1 (with a note). */
static long selected(HWND dlg, lists_ctx *cx)
{
    int i = ui_lv_selected(cx->list);
    if (i < 0) {
        ui_msg(dlg, MB_ICONINFORMATION, TR("Select one in the list first."));
        return -1;
    }
    return (long)ui_lv_tag(cx->list, i);
}

static void remove_customer(HWND dlg, const wt_customer *c)
{
    if (!ui_unlock(dlg, WT_AREA_REMOVE))
        return;
    uint32_t n = c->number;
    if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2, TR("Remove customer %u, %s?"), n,
               c->name) != IDYES)
        return;
    wt_db db;
    if (!app_begin(&db))
        return;
    wt_status st = wt_db_remove_customer(&db, n);
    if (st != WT_OK) {
        app_abort(&db);
        if (st == WT_ERR_CONFLICT)
            ui_msg(dlg, MB_ICONWARNING, TR("This customer still has open tickets, quotations or "
                                        "service contracts, or owes money on account."));
        else
            ui_error(dlg, TR("Removing the customer failed"), st);
        return;
    }
    if (app_commit(&db))
        ui_msg(dlg, MB_ICONINFORMATION, TR("Customer %u removed."), n);
}

static void remove_stock(HWND dlg, const wt_stock_item *s)
{
    char num[WT_STOCK_NO_LEN + 1];
    WT_SET(num, s->number);
    if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2,
               TR("Remove stock item %s, %s?\n\nTickets that used it keep their own copy of the "
               "description and price."),
               num, s->description) != IDYES)
        return;
    wt_db db;
    if (!app_begin(&db))
        return;
    wt_status st = wt_db_remove_stock(&db, num);
    if (st != WT_OK) {
        app_abort(&db);
        ui_error(dlg, TR("Removing the stock item failed"), st);
        return;
    }
    app_commit(&db);
}

static void remove_quote(HWND dlg, const wt_quote *q)
{
    char num[WT_TICKET_NO_LEN + 1];
    WT_SET(num, q->t.number);
    if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2, TR("Remove quotation %s, %s?%s"),
               num, q->t.description,
               q->ticket_no[0] ? TR("\n\nThe work ticket made from it is kept.") : "") != IDYES)
        return;
    wt_db db;
    if (!app_begin(&db))
        return;
    wt_status st = wt_db_remove_quote(&db, num);
    if (st != WT_OK) {
        app_abort(&db);
        ui_error(dlg, TR("Removing the quotation failed"), st);
        return;
    }
    app_commit(&db);
}

static void remove_supplier(HWND dlg, const wt_supplier *s)
{
    uint32_t n = s->number;
    if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2, TR("Remove supplier %u, %s?"), n,
               s->name) != IDYES)
        return;
    wt_db db;
    if (!app_begin(&db))
        return;
    wt_status st = wt_db_remove_supplier(&db, n);
    if (st != WT_OK) {
        app_abort(&db);
        if (st == WT_ERR_CONFLICT)
            ui_msg(dlg, MB_ICONWARNING, TR("This supplier still has stock orders. Delete those "
                                        "first, or keep the supplier."));
        else
            ui_error(dlg, TR("Removing the supplier failed"), st);
        return;
    }
    app_commit(&db);
}

static void remove_contract(HWND dlg, const char *num)
{
    if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2, TR("Remove service contract %s?"),
               num) != IDYES)
        return;
    wt_db db;
    if (!app_begin(&db))
        return;
    wt_status st = wt_db_remove_contract(&db, num);
    if (st != WT_OK) {
        app_abort(&db);
        if (st == WT_ERR_CONFLICT)
            ui_msg(dlg, MB_ICONWARNING, TR("Payments have been taken on this contract, so it is "
                                        "kept as a record. Open it to cancel it instead."));
        else
            ui_error(dlg, TR("Removing the contract failed"), st);
        return;
    }
    app_commit(&db);
}

static void remove_order(HWND dlg, const wt_order *o)
{
    char num[WT_ORDER_NO_LEN + 1];
    WT_SET(num, o->number);
    if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2, TR("Delete stock order %s?"),
               num) != IDYES)
        return;
    wt_db db;
    if (!app_begin(&db))
        return;
    wt_status st = wt_db_remove_order(&db, num);
    if (st != WT_OK) {
        app_abort(&db);
        if (st == WT_ERR_CONFLICT)
            ui_msg(dlg, MB_ICONWARNING, TR("Stock has already been received on this order, so it "
                                        "is kept as a record."));
        else
            ui_error(dlg, TR("Deleting the order failed"), st);
        return;
    }
    app_commit(&db);
}

/* Button b (0 = open, 1-3 = IDC_LS_B1..B3) on the selected record. Every
 * action saves through its own transaction and reloads the snapshot. */
static void act(HWND dlg, lists_ctx *cx, int b)
{
    bool changed = false;
    const wt_db *db = &g_app.snap;
    if (b == 1) { /* new */
        uint32_t made = 0;
        changed = cx->kind == LIST_CUSTOMERS   ? dlg_customer_new(dlg, &made)
                  : cx->kind == LIST_STOCK     ? dlg_stock(dlg, NULL)
                  : cx->kind == LIST_SUPPLIERS ? dlg_supplier(dlg, 0, &made)
                  : cx->kind == LIST_ORDERS    ? dlg_new_order(dlg, cx->supplier)
                  : cx->kind == LIST_CONTRACTS ? dlg_contract(dlg, NULL, 0)
                  : cx->kind == LIST_LAYBYS    ? dlg_new_layby(dlg)
                                               : dlg_new_quote(dlg);
        if (cx->pick && changed && made) { /* a new supplier for the new order */
            cx->changed = true;
            cx->picked = made;
            EndDialog(dlg, IDOK);
            return;
        }
    } else {
        long i = selected(dlg, cx);
        if (i < 0)
            return;
        if (cx->kind == LIST_CUSTOMERS && (size_t)i < db->ncustomers) {
            const wt_customer *c = &db->customers[i];
            if (b == 0)
                changed = dlg_customer(dlg, c->number);
            else if (b == 2) {
                remove_customer(dlg, c);
                changed = true;
            }
        } else if (cx->kind == LIST_STOCK && (size_t)i < db->nstock) {
            char num[WT_STOCK_NO_LEN + 1];
            WT_SET(num, db->stock[i].number);
            if (b == 0)
                changed = dlg_stock(dlg, num);
            else if (b == 2)
                changed = dlg_receive_stock(dlg, num);
            else if (b == 3) {
                remove_stock(dlg, &db->stock[i]);
                changed = true;
            }
        } else if (cx->kind == LIST_SUPPLIERS && (size_t)i < db->nsuppliers) {
            const wt_supplier *s = &db->suppliers[i];
            if (b == 0 && cx->pick) {
                cx->picked = s->number;
                EndDialog(dlg, IDOK);
                return;
            }
            if (b == 0)
                changed = dlg_supplier(dlg, s->number, NULL);
            else if (b == 2) {
                remove_supplier(dlg, s);
                changed = true;
            } else if (b == 3) {
                changed = dlg_order_list(dlg, s->number);
            }
        } else if (cx->kind == LIST_ORDERS && (size_t)i < db->norders) {
            char num[WT_ORDER_NO_LEN + 1];
            WT_SET(num, db->orders[i].number);
            if (b == 0)
                changed = dlg_order(dlg, num);
            else if (b == 2) {
                remove_order(dlg, &db->orders[i]);
                changed = true;
            }
        } else if (cx->kind == LIST_CONTRACTS && (size_t)i < db->ncontracts) {
            char num[WT_CONTRACT_NO_LEN + 1];
            WT_SET(num, db->contracts[i].number);
            if (b == 0)
                changed = dlg_contract(dlg, num, 0);
            else if (b == 2)
                changed = dlg_contract_payment(dlg, num);
            else if (b == 3) {
                remove_contract(dlg, num);
                changed = true;
            }
        } else if (cx->kind == LIST_LAYBYS && (size_t)i < db->nlaybys) {
            char num[WT_LAYBY_NO_LEN + 1];
            WT_SET(num, db->laybys[i].number);
            if (b == 0)
                changed = dlg_layby(dlg, num);
            else if (b == 2)
                changed = dlg_layby_payment(dlg, num);
        } else if (cx->kind == LIST_QUOTES && (size_t)i < db->nquotes) {
            char num[WT_TICKET_NO_LEN + 1];
            WT_SET(num, db->quotes[i].t.number);
            if (b == 0)
                changed = dlg_quote(dlg, num);
            else if (b == 2)
                changed = ui_convert_quote(dlg, num);
            else if (b == 3) {
                remove_quote(dlg, &db->quotes[i]);
                changed = true;
            }
        }
    }
    if (changed)
        cx->changed = true;
    fill(dlg, cx); /* the snapshot may have been reloaded: rows moved */
}

/* ---------------------------------------------------------------- window */

static LRESULT CALLBACK search_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id,
                                    DWORD_PTR ref)
{
    (void)id;
    lists_ctx *cx = (lists_ctx *)ref;
    if (msg == WM_KEYDOWN && wp == VK_DOWN) {
        SetFocus(cx->list);
        return 0;
    }
    if (msg == WM_GETDLGCODE && wp == VK_RETURN)
        return DLGC_WANTALLKEYS;
    if (msg == WM_KEYDOWN && wp == VK_RETURN) {
        if (ListView_GetItemCount(cx->list) > 0)
            act(GetParent(h), cx, 0);
        return 0;
    }
    if (msg == WM_CHAR && wp == L'\r')
        return 0;
    return DefSubclassProc(h, msg, wp, lp);
}

static void setup(HWND dlg, lists_ctx *cx)
{
    static const struct {
        const char *title, *hint, *open, *b1, *b2, *b3;
    } k[] = {
        {TR_NOOP("Customers"), TR_NOOP("Number, name, phone or email"), TR_NOOP("&Edit..."), TR_NOOP("&New customer..."), TR_NOOP("Re&move"),
         NULL},
        {TR_NOOP("Stock"), TR_NOOP("Stock number, description or category"), TR_NOOP("&Modify..."), TR_NOOP("&New item..."),
         TR_NOOP("&Receive..."), TR_NOOP("Re&move")},
        {TR_NOOP("Quotations"), TR_NOOP("Number, description, make or customer"), TR_NOOP("&Open"), TR_NOOP("&New quotation..."),
         TR_NOOP("Con&vert to ticket"), TR_NOOP("Re&move")},
        {TR_NOOP("Suppliers"), TR_NOOP("Number, name, phone or email"), TR_NOOP("&Edit..."), TR_NOOP("&New supplier..."), TR_NOOP("Re&move"),
         TR_NOOP("&Orders...")},
        {TR_NOOP("Stock orders"), TR_NOOP("Order number, supplier or item"), TR_NOOP("&Open"), TR_NOOP("&New order..."), TR_NOOP("&Delete"),
         NULL},
        {TR_NOOP("Service contracts"), TR_NOOP("Contract number, customer or description"), TR_NOOP("&Open"),
         TR_NOOP("&New contract..."), TR_NOOP("Take &payment..."), TR_NOOP("Re&move")},
        {TR_NOOP("Lay-bys"), TR_NOOP("Lay-by number, customer or item"), TR_NOOP("&Open"), TR_NOOP("&New lay-by..."),
         TR_NOOP("Take &payment..."), NULL},
    };
    const char *b[] = {TR(k[cx->kind].b1), TR(k[cx->kind].b2), TR(k[cx->kind].b3)};
    int ids[] = {IDC_LS_B1, IDC_LS_B2, IDC_LS_B3};
    for (int i = 0; i < 3; i++) {
        ui_show(dlg, ids[i], b[i] != NULL);
        if (b[i])
            ui_set_text(dlg, ids[i], b[i]);
    }
    ui_show(dlg, IDC_LS_B4, false);
    ui_set_text(dlg, IDOK, TR(k[cx->kind].open));
    ui_set_window_text(dlg, TR(k[cx->kind].title));
    if (cx->pick) {
        ui_set_text(dlg, IDOK, TR("&Choose"));
        ui_set_window_text(dlg, TR("Choose the supplier"));
    }
    if (cx->kind == LIST_ORDERS && cx->supplier) {
        const wt_supplier *s = wt_db_supplier(&g_app.snap, cx->supplier);
        char t[160];
        snprintf(t, sizeof t, TR("Stock orders: %s"), s ? s->name : "?");
        ui_set_window_text(dlg, t);
    }
    wchar_t *hint = ui_wide(TR(k[cx->kind].hint));
    SendDlgItemMessageW(dlg, IDC_LS_SEARCH, EM_SETCUEBANNER, TRUE, (LPARAM)hint);
    free(hint);
    SendDlgItemMessageW(dlg, IDC_LS_SEARCH, EM_LIMITTEXT, 100, 0);

    bool filter = cx->kind != LIST_CUSTOMERS && cx->kind != LIST_SUPPLIERS;
    ui_show(dlg, IDC_LS_FILTER, filter);
    ui_show(dlg, IDC_LS_FILTER_LBL, filter);
    if (cx->kind == LIST_STOCK) {
        ui_combo_add(dlg, IDC_LS_FILTER, TR("All items"));
        ui_combo_add(dlg, IDC_LS_FILTER, TR("Low stock only"));
    } else if (cx->kind == LIST_ORDERS) {
        ui_combo_add(dlg, IDC_LS_FILTER, TR("Outstanding"));
        ui_combo_add(dlg, IDC_LS_FILTER, TR("All orders"));
    } else if (cx->kind == LIST_CONTRACTS) {
        ui_combo_add(dlg, IDC_LS_FILTER, TR("Current"));
        ui_combo_add(dlg, IDC_LS_FILTER, TR("Money owing"));
        ui_combo_add(dlg, IDC_LS_FILTER, TR("All contracts"));
    } else if (cx->kind == LIST_LAYBYS) {
        ui_combo_add(dlg, IDC_LS_FILTER, TR("Open"));
        ui_combo_add(dlg, IDC_LS_FILTER, TR("All lay-bys"));
    } else if (cx->kind == LIST_QUOTES) {
        static const char *const f[] = {TR_NOOP("Open"), TR_NOOP("All quotations"), TR_NOOP("Expired"), TR_NOOP("Declined"),
                                        TR_NOOP("Converted")};
        for (size_t i = 0; i < WT_ARRAY_LEN(f); i++)
            ui_combo_add(dlg, IDC_LS_FILTER, f[i]);
    }
    SendDlgItemMessageW(dlg, IDC_LS_FILTER, CB_SETCURSEL, (WPARAM)cx->initial_filter, 0);

    if (cx->kind == LIST_CUSTOMERS) {
        static const wchar_t *const cols[] = {L"No.", L"Name", L"Contact number", L"Email",
                                              L"Open tickets"};
        static const int widths[] = {-60, 200, 130, 200, -90};
        ui_lv_setup(cx->list, cols, widths, 5);
    } else if (cx->kind == LIST_STOCK) {
        static const wchar_t *const cols[] = {L"Stock no.", L"Description", L"Category",
                                              L"In stock", L"Unit", L"Price", L"Reorder at"};
        static const int widths[] = {110, 220, 110, -65, 60, -75, -75};
        ui_lv_setup(cx->list, cols, widths, 7);
    } else if (cx->kind == LIST_SUPPLIERS) {
        static const wchar_t *const cols[] = {L"No.", L"Name", L"Contact number", L"Email",
                                              L"Orders"};
        static const int widths[] = {-60, 220, 130, 200, -70};
        ui_lv_setup(cx->list, cols, widths, 5);
    } else if (cx->kind == LIST_CONTRACTS) {
        static const wchar_t *const cols[] = {L"Contract", L"Customer", L"Description",
                                              L"From", L"To", L"Still to pay", L"State"};
        static const int widths[] = {80, 150, 160, 80, 80, -80, 80};
        ui_lv_setup(cx->list, cols, widths, 7);
    } else if (cx->kind == LIST_LAYBYS) {
        static const wchar_t *const cols[] = {L"Lay-by", L"Started", L"Customer", L"Item",
                                              L"Price", L"Still to pay", L"State"};
        static const int widths[] = {80, 80, 150, 180, -75, -80, 80};
        ui_lv_setup(cx->list, cols, widths, 7);
    } else if (cx->kind == LIST_ORDERS) {
        static const wchar_t *const cols[] = {L"Order", L"Date", L"Supplier", L"Items",
                                              L"Total", L"State"};
        static const int widths[] = {90, 85, 220, -60, -85, 110};
        ui_lv_setup(cx->list, cols, widths, 6);
    } else {
        static const wchar_t *const cols[] = {L"Number", L"Date", L"Customer", L"Description",
                                              L"Total", L"State"};
        static const int widths[] = {80, 80, 150, 190, -75, 100};
        ui_lv_setup(cx->list, cols, widths, 6);
    }
}

static INT_PTR CALLBACK lists_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    lists_ctx *cx = (lists_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        cx = (lists_ctx *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)cx);
        cx->list = GetDlgItem(dlg, IDC_LS_LIST);
        cx->sort_col = -1;
        setup(dlg, cx);
        SetWindowSubclass(GetDlgItem(dlg, IDC_LS_SEARCH), search_proc, 1, (DWORD_PTR)cx);
        fill(dlg, cx);
        SetFocus(GetDlgItem(dlg, IDC_LS_SEARCH));
        return FALSE;
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom != IDC_LS_LIST)
            break;
        if (nm->code == NM_DBLCLK) {
            if (ui_lv_selected(cx->list) >= 0)
                act(dlg, cx, 0);
            return TRUE;
        }
        if (nm->code == LVN_KEYDOWN && ((NMLVKEYDOWN *)lp)->wVKey == VK_DELETE) {
            act(dlg, cx, cx->kind == LIST_CUSTOMERS || cx->kind == LIST_SUPPLIERS || cx->kind == LIST_ORDERS ? 2 : 3);
            return TRUE;
        }
        if (nm->code == LVN_COLUMNCLICK) {
            int col = ((NMLISTVIEW *)nm)->iSubItem;
            cx->sort_desc = cx->sort_col == col ? !cx->sort_desc : false;
            cx->sort_col = col;
            ui_lv_sort(cx->list, cx->sort_col, cx->sort_desc);
            return TRUE;
        }
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if ((id == IDC_LS_SEARCH && code == EN_CHANGE) ||
            (id == IDC_LS_FILTER && code == CBN_SELCHANGE))
            fill(dlg, cx);
        else if (id == IDOK)
            act(dlg, cx, 0);
        else if (id == IDC_LS_B1)
            act(dlg, cx, 1);
        else if (id == IDC_LS_B2)
            act(dlg, cx, 2);
        else if (id == IDC_LS_B3)
            act(dlg, cx, 3);
        else if (id == IDCANCEL)
            EndDialog(dlg, IDCANCEL);
        return TRUE;
    }
    case WM_DESTROY:
        RemoveWindowSubclass(GetDlgItem(dlg, IDC_LS_SEARCH), search_proc, 1);
        break;
    }
    return FALSE;
}

static bool run(HWND owner, list_kind kind, int filter)
{
    lists_ctx cx = {0};
    cx.kind = kind;
    cx.initial_filter = filter;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_LIST), owner, lists_proc, (LPARAM)&cx);
    return cx.changed;
}

bool dlg_customer_list(HWND owner)
{
    return run(owner, LIST_CUSTOMERS, 0);
}

bool dlg_stock_list(HWND owner, bool low_only)
{
    return run(owner, LIST_STOCK, low_only ? 1 : 0);
}

bool dlg_quote_list(HWND owner)
{
    return run(owner, LIST_QUOTES, Q_OPEN);
}

bool dlg_supplier_list(HWND owner)
{
    return run(owner, LIST_SUPPLIERS, 0);
}

bool dlg_pick_supplier(HWND owner, uint32_t *out)
{
    lists_ctx cx = {0};
    cx.kind = LIST_SUPPLIERS;
    cx.pick = true;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_LIST), owner, lists_proc, (LPARAM)&cx);
    *out = cx.picked;
    return cx.picked != 0;
}

bool dlg_order_list(HWND owner, uint32_t supplier)
{
    lists_ctx cx = {0};
    cx.kind = LIST_ORDERS;
    cx.initial_filter = supplier ? O_ALL : O_OUTSTANDING;
    cx.supplier = supplier;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_LIST), owner, lists_proc, (LPARAM)&cx);
    return cx.changed;
}

bool dlg_contract_list(HWND owner, bool owing_only)
{
    return run(owner, LIST_CONTRACTS, owing_only ? K_OWING : K_CURRENT);
}

bool dlg_layby_list(HWND owner)
{
    return run(owner, LIST_LAYBYS, L_OPEN);
}
