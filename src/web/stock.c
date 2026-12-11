/* Bookr web - stock, counter sales and lay-bys. */
#include "web.h"

#include "invoice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *price_text(wt_cents p)
{
    return p == WT_PRICE_FLEXIBLE ? "at sale" : M(p);
}

/* ---------------------------------------------------------------- stock */

typedef struct {
    web_req *r;
    bool low;
    size_t shown;
} stock_ctx;

static void stock_row(const wt_stock_item *s, void *vctx)
{
    stock_ctx *cx = vctx;
    if (cx->low && s->quantity > s->reorder_level)
        return;
    bool is_low = s->quantity <= s->reorder_level;
    out(cx->r, "<tr%s><td><a href=\"/stock/item?n=%s\">%s</a></td><td>%s</td><td>%s</td>"
               "<td class=\"n\">%lld%s</td><td class=\"n\">%s</td><td class=\"n\">%s</td></tr>",
        is_low ? " class=\"pending\"" : "", U(s->number), E(s->number), E(s->description),
        E(s->category), (long long)s->quantity, is_low ? " (low)" : "", M(s->cost),
        price_text(s->price));
    cx->shown++;
}

void route_stock(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    if (!need_setup(r, &db, WT_AREA_STOCK))
        return;
    const char *q = PV(r, "q", "");
    bool low = PB(r, "low");
    page_begin(r, &db, "Stock");
    out(r, "<h1>Stock</h1><form class=\"bar\" method=\"get\" action=\"/stock\">"
           "<input name=\"q\" value=\"%s\" size=\"30\" placeholder=\"Number, description or "
           "category\" autofocus> <label class=\"chk\"><input type=\"checkbox\" name=\"low\" "
           "value=\"1\"%s> Low stock only</label> <button type=\"submit\">Find</button> "
           "<a class=\"btn\" href=\"/stock/item?new=1\">New stock item</a></form>",
        E(q), low ? " checked" : "");
    out(r, "<table class=\"list\"><tr><th>Number</th><th>Description</th><th>Category</th>"
           "<th class=\"n\">In stock</th><th class=\"n\">Cost</th><th class=\"n\">Price</th></tr>");
    stock_ctx cx = {r, low, 0};
    if (q[0])
        wt_db_find_stock(&db, q, stock_row, &cx);
    else
        for (size_t i = 0; i < db.nstock; i++)
            stock_row(&db.stock[i], &cx);
    out(r, "</table><p class=\"muted\">%zu item%s</p>", cx.shown, cx.shown == 1 ? "" : "s");
    page_end(r);
    wt_db_close(&db);
}

static void item_page(web_req *r, const wt_db *db, const wt_stock_item *s, bool is_new)
{
    page_begin(r, db, is_new ? "New stock item" : s->description);
    if (is_new)
        out(r, "<h1>New stock item</h1>");
    else
        out(r, "<h1>%s <span class=\"muted\">(%s)</span></h1>", E(s->description),
            E(s->number));
    form_begin(r, is_new ? "/stock/item" : F("/stock/item?n=%s", U(s->number)));
    f_hidden(r, "do", "save");
    if (is_new)
        f_text(r, "Stock number (blank = the next one)", "number", "", WT_STOCK_NO_LEN, NULL);
    f_text(r, "Description", "desc", s->description, 30, "required");
    f_text(r, "Category", "category", s->category, 20, NULL);
    f_text(r, "Unit (e.g. set)", "unit", s->unit, 16, NULL);
    out(r, "<br>");
    f_text(r, "Cost price", "cost", M(s->cost), 12, NULL);
    f_text(r, "Sales price (blank = set at sale)", "price",
           s->price == WT_PRICE_FLEXIBLE ? "" : M(s->price), 12, NULL);
    f_text(r, "In stock", "qty", F("%lld", (long long)s->quantity), 8, NULL);
    f_text(r, "Reorder level", "reorder", F("%lld", (long long)s->reorder_level), 8, NULL);
    f_text(r, "Order quantity", "orderqty", F("%lld", (long long)s->order_qty), 8, NULL);
    out(r, "<br>");
    f_check(r, "Taxable", "taxable", s->taxable);
    f_check(r, "Listed on the WebLink stock pages", "web", s->web);
    form_end(r, is_new ? "Add stock item" : "Save");
    if (!is_new) {
        out(r, "<h2>Receive stock</h2>");
        form_begin(r, F("/stock/item?n=%s", U(s->number)));
        f_hidden(r, "do", "receive");
        f_text(r, "Quantity received", "recvqty", "", 8, "required");
        f_text(r, "New cost (optional)", "recvcost", "", 12, NULL);
        form_end(r, "Receive");
        out(r, "<div class=\"bar\">");
        button_form(r, F("/stock/item?n=%s&do=remove", U(s->number)), "Remove stock item",
                    "Remove this stock item?", "danger");
        out(r, "</div>");
    }
    page_end(r);
}

void route_stock_item(web_req *r)
{
    wt_db db;
    const char *n = PV(r, "n", "");
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    if (!need_setup(r, &db, WT_AREA_STOCK))
        return;
    wt_stock_item *cur = n[0] ? wt_db_stock(&db, n) : NULL;
    if (n[0] && !cur) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no stock item %s.", n);
        return;
    }
    if (!r->post) {
        wt_stock_item blank;
        wt_stock_init(&blank);
        item_page(r, &db, cur ? cur : &blank, !cur);
        wt_db_close(&db);
        return;
    }
    const char *what = PV(r, "do", "save");
    char num[WT_STOCK_NO_LEN + 1] = "";
    const char *msg = "Saved.";
    bool ok = true;
    wt_status st;
    if (strcmp(what, "remove") == 0) {
        WT_SET(num, cur ? cur->number : "");
        st = cur ? wt_db_remove_stock(&db, num) : WT_ERR_NOT_FOUND;
        if (st != WT_OK) {
            wt_db_close(&db);
            web_error_page(r, 400, "The item can't be removed: %s.", status_text(st));
            return;
        }
        if (db_commit(r, &db))
            redirect(r, "/stock?msg=%s", U(F("Removed stock item %s.", num)));
        return;
    }
    if (strcmp(what, "receive") == 0 && cur) {
        int64_t qty;
        wt_stock_item copy = *cur;
        if (!parse_int(r, "The quantity", P(r, "recvqty"), &qty, 1, 1000000) ||
            (P(r, "recvcost") && *P(r, "recvcost") &&
             !parse_money(r, "The cost", P(r, "recvcost"), &copy.cost, true))) {
            ok = false;
        } else {
            copy.quantity += qty;
            st = wt_db_update_stock(&db, &copy);
            if (st != WT_OK) {
                r->err = F("Receiving failed: %s.", status_text(st));
                ok = false;
            }
            msg = F("Received %lld: %lld now in stock.", (long long)qty,
                    (long long)copy.quantity);
        }
        WT_SET(num, copy.number);
    } else {
        wt_stock_item s;
        if (cur) {
            s = *cur;
        } else {
            wt_stock_init(&s);
            const char *pn = PV(r, "number", "");
            if (pn[0] && !wt_stock_number_valid(pn)) {
                r->err = "A stock number is 1-14 letters or digits without spaces.";
                ok = false;
            } else {
                WT_SET(s.number, pn);
            }
        }
        const char *price = PV(r, "price", "");
        if (ok && (!SETF(r, "The description", s.description, PV(r, "desc", "")) ||
                   !SETF(r, "The category", s.category, PV(r, "category", "")) ||
                   !SETF(r, "The unit", s.unit, PV(r, "unit", "")) ||
                   !parse_money(r, "The cost", P(r, "cost"), &s.cost, false) ||
                   (price[0] && !parse_money(r, "The price", price, &s.price, true)) ||
                   !parse_int(r, "In stock", PV(r, "qty", "0"), &s.quantity, -1000000, 1000000) ||
                   !parse_int(r, "The reorder level", PV(r, "reorder", "0"), &s.reorder_level, 0,
                              1000000) ||
                   !parse_int(r, "The order quantity", PV(r, "orderqty", "0"), &s.order_qty, 0,
                              1000000)))
            ok = false;
        if (ok) {
            if (!price[0])
                s.price = WT_PRICE_FLEXIBLE;
            s.taxable = PB(r, "taxable");
            s.web = PB(r, "web");
            if (!s.description[0]) {
                r->err = "The description is needed.";
                ok = false;
            }
        }
        if (ok) {
            st = cur ? wt_db_update_stock(&db, &s) : wt_db_add_stock(&db, &s);
            if (st != WT_OK) {
                r->err = F("The item couldn't be saved: %s.", status_text(st));
                ok = false;
            }
            msg = cur ? "Saved." : F("Added stock item %s.", s.number);
        }
        WT_SET(num, s.number);
    }
    if (!ok) {
        wt_db_close(&db);
        if (!db_read(r, &db))
            return;
        wt_stock_item blank;
        wt_stock_init(&blank);
        cur = n[0] ? wt_db_stock(&db, n) : NULL;
        item_page(r, &db, cur ? cur : &blank, !cur);
        wt_db_close(&db);
        return;
    }
    if (db_commit(r, &db))
        redirect(r, "/stock/item?n=%s&msg=%s", U(num), U(msg));
}

/* ----------------------------------------------------------------- sell */

#define SELL_LINES 8

static int cmp_stock_desc(const void *a, const void *b)
{
    const wt_stock_item *x = *(const wt_stock_item *const *)a,
                        *y = *(const wt_stock_item *const *)b;
    return wt_strcasecmp(x->description, y->description);
}

static void sell_page(web_req *r, const wt_db *db)
{
    page_begin(r, db, "Sell stock");
    out(r, "<h1>Sell stock</h1>");
    form_begin(r, "/sell");
    customer_select(r, db, "customer", 0, true, false);
    out(r, "<table class=\"list\"><tr><th>Item</th><th>Quantity</th><th>Price each (blank = "
           "its price)</th></tr>");
    const wt_stock_item **list = malloc((db->nstock + 1) * sizeof *list);
    for (size_t i = 0; list && i < db->nstock; i++)
        list[i] = &db->stock[i];
    if (list)
        qsort(list, db->nstock, sizeof *list, cmp_stock_desc);
    for (int l = 0; l < SELL_LINES; l++) {
        char name[16];
        snprintf(name, sizeof name, "item%d", l);
        const char *posted = (r->err || r->post) ? PV(r, name, "") : "";
        out(r, "<tr><td><select name=\"%s\"><option value=\"\">(none)</option>", name);
        for (size_t i = 0; list && i < db->nstock; i++)
            out(r, "<option value=\"%s\"%s>%s (%s) - %s, %lld in stock</option>",
                E(list[i]->number), strcmp(posted, list[i]->number) == 0 ? " selected" : "",
                E(list[i]->description), E(list[i]->number), price_text(list[i]->price),
                (long long)list[i]->quantity);
        out(r, "</select></td><td><input name=\"qty%d\" size=\"5\" value=\"%s\"></td>"
               "<td><input name=\"price%d\" size=\"8\" value=\"%s\"></td></tr>",
            l, E(FV(r, F("qty%d", l), "1")), l, E(FV(r, F("price%d", l), "")));
    }
    free(list);
    out(r, "</table>");
    method_select(r, "method", "Cash", true);
    f_select_begin(r, "Account holder (posted to account)", "holder");
    f_option(r, "0", "The customer's own account", true);
    for (size_t i = 0; i < db->nholders; i++)
        f_option(r, F("%u", (unsigned)db->holders[i].number), db->holders[i].name, false);
    f_select_end(r);
    f_text(r, "Discount", "discount", "", 12, NULL);
    form_end(r, "Complete the sale");
    page_end(r);
}

void route_sell(web_req *r)
{
    wt_db db;
    if (!r->post) {
        if (!db_read(r, &db))
            return;
        sell_page(r, &db);
        wt_db_close(&db);
        return;
    }
    if (!db_write(r, &db))
        return;
    wt_ticket t;
    wt_ticket_init(&t);
    t.sale = true;
    t.received = wt_date_today();
    t.collected = true;
    t.collect_date = t.received;
    t.closed = true;
    WT_SET(t.description, "Merchandise sale");
    const char *method = PV(r, "method", "Cash");
    bool ok = SETF(r, "The payment method", t.payment_method, method) &&
              parse_money(r, "The discount", P(r, "discount"), &t.discount, false);
    if (ok && (!parse_uint(PV(r, "customer", "0"), &t.customer_no) ||
               (t.customer_no && !wt_db_customer(&db, t.customer_no)))) {
        r->err = "Choose the customer.";
        ok = false;
    }
    if (ok && wt_is_account_method(method)) {
        parse_uint(PV(r, "holder", "0"), &t.account_holder);
        if (!t.account_holder && t.customer_no == WT_WALK_IN) {
            r->err = "A walk-in sale can only be posted to an account holder.";
            ok = false;
        }
    }
    size_t lines = 0;
    for (int l = 0; ok && l < SELL_LINES; l++) {
        const char *no = PV(r, F("item%d", l), "");
        if (!no[0])
            continue;
        wt_stock_item *s = wt_db_stock(&db, no);
        int64_t qty;
        wt_cents price = -1;
        const char *ps = PV(r, F("price%d", l), "");
        if (!s) {
            r->err = "A stock item has been removed.";
            ok = false;
        } else if (!parse_int(r, "The quantity", PV(r, F("qty%d", l), "1"), &qty, 1, 100000) ||
                   (ps[0] && !parse_money(r, "The price", ps, &price, true))) {
            ok = false;
        } else if (price < 0 && s->price == WT_PRICE_FLEXIBLE) {
            r->err = F("%s has no set price: give its price.", s->description);
            ok = false;
        } else {
            wt_status st = wt_db_charge_stock(&db, &t, s->number, qty, price, 0);
            if (st != WT_OK) {
                r->err = F("Adding %s failed: %s.", s->description, status_text(st));
                ok = false;
            }
            lines++;
        }
    }
    if (ok && !lines) {
        r->err = "Choose at least one item.";
        ok = false;
    }
    wt_status st;
    if (ok && (st = wt_db_add_ticket(&db, &t)) != WT_OK) {
        r->err = F("The sale couldn't be recorded: %s.", status_text(st));
        ok = false;
    }
    if (!ok) {
        wt_ticket_free(&t);
        wt_db_close(&db); /* nothing saved: stock untouched */
        if (!db_read(r, &db))
            return;
        sell_page(r, &db);
        wt_db_close(&db);
        return;
    }
    char no[WT_TICKET_NO_LEN + 1];
    WT_SET(no, t.number);
    const wt_ticket *saved = wt_db_ticket(&db, no);
    const char *msg = F("Sale %s: %s %s.", no,
                        MC(r, saved ? wt_ticket_totals(saved, db.settings.tax_rate_bp).total : 0,
                           &db),
                        wt_is_account_method(method) ? "posted to account"
                                                     : F("paid by %s", method));
    if (db_commit(r, &db))
        redirect(r, "/ticket?n=%s&msg=%s", U(no), U(msg));
}

/* --------------------------------------------------------------- lay-bys */

static const char *cust_name(const wt_db *db, uint32_t no)
{
    for (size_t i = 0; i < db->ncustomers; i++)
        if (db->customers[i].number == no)
            return db->customers[i].name;
    return "?";
}

void route_laybys(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    bool all = PB(r, "all");
    page_begin(r, &db, "Lay-bys");
    out(r, "<h1>Lay-bys</h1><div class=\"bar\"><a class=\"btn\" href=\"/layby?new=1\">New "
           "lay-by</a> <a class=\"btn plain\" href=\"/laybys%s\">%s</a></div>",
        all ? "" : "?all=1", all ? "Open lay-bys only" : "Show all");
    out(r, "<table class=\"list\"><tr><th>Lay-by</th><th>Started</th><th>Customer</th>"
           "<th>Item</th><th class=\"n\">Price</th><th class=\"n\">Paid</th><th class=\"n\">Due"
           "</th><th>State</th></tr>");
    size_t n = 0;
    for (size_t i = db.nlaybys; i-- > 0;) {
        const wt_layby *l = &db.laybys[i];
        wt_layby_state s = wt_layby_state_of(l);
        if (!all && s != WT_LAYBY_OPEN)
            continue;
        n++;
        out(r, "<tr><td><a href=\"/layby?n=%s\">%s</a></td><td>%s</td><td>%s</td><td>%s</td>"
               "<td class=\"n\">%s</td><td class=\"n\">%s</td><td class=\"n\">%s</td><td>%s</td>"
               "</tr>",
            U(l->number), E(l->number), D(l->created), E(cust_name(&db, l->customer_no)),
            E(l->description), M(l->price), M(wt_db_layby_paid(&db, l)),
            M(wt_db_layby_due(&db, l)), wt_layby_state_name(s));
    }
    if (!n)
        out(r, "<tr><td colspan=\"8\" class=\"muted\">No lay-bys.</td></tr>");
    out(r, "</table>");
    page_end(r);
    wt_db_close(&db);
}

static void layby_new_page(web_req *r, const wt_db *db)
{
    page_begin(r, db, "New lay-by");
    out(r, "<h1>New lay-by</h1>");
    form_begin(r, "/layby?new=1");
    f_hidden(r, "do", "new");
    customer_select(r, db, "customer", 0, false, false);
    out(r, "<br>");
    f_select_begin(r, "Stock item set aside", "stock");
    f_option(r, "", "(not a stock item: describe it below)", true);
    const wt_stock_item **list = malloc((db->nstock + 1) * sizeof *list);
    for (size_t i = 0; list && i < db->nstock; i++)
        list[i] = &db->stock[i];
    if (list)
        qsort(list, db->nstock, sizeof *list, cmp_stock_desc);
    for (size_t i = 0; list && i < db->nstock; i++)
        f_option(r, list[i]->number,
                 F("%s (%s) - %s", list[i]->description, list[i]->number,
                   price_text(list[i]->price)),
                 false);
    free(list);
    f_select_end(r);
    f_text(r, "Description", "desc", "", 60, NULL);
    f_text(r, "Serial number", "serial", "", 30, NULL);
    out(r, "<br>");
    f_text(r, "Price (blank = the item's price)", "price", "", 12, NULL);
    f_text(r, "First payment", "pay", "", 12, NULL);
    method_select(r, "method", "Cash", false);
    form_end(r, "Start the lay-by");
    page_end(r);
}

static void layby_page(web_req *r, const wt_db *db, const wt_layby *l)
{
    wt_layby_state s = wt_layby_state_of(l);
    page_begin(r, db, F("Lay-by %s", l->number));
    out(r, "<h1>Lay-by %s <span class=\"muted\">(%s)</span></h1>", E(l->number),
        wt_layby_state_name(s));
    const char *act = F("/layby?n=%s", U(l->number));
    out(r, "<div class=\"bar\"><a class=\"btn plain\" href=\"%s&print=1\" target=\"_blank\">"
           "Print statement</a> ",
        act);
    if (s == WT_LAYBY_OPEN) {
        button_form(r, F("%s&do=release", act), "Release the item",
                    "Release the item to the customer?", NULL);
        button_form(r, F("%s&do=cancel", act), "Cancel the lay-by",
                    "Cancel this lay-by? A stock item goes back into stock.", "danger");
    }
    out(r, "</div><p>Customer: <a href=\"/customer?n=%u\">%s</a><br>Item: %s%s%s<br>"
           "Started %s &middot; Price %s &middot; Paid %s &middot; <b>Due %s</b></p>",
        (unsigned)l->customer_no, E(cust_name(db, l->customer_no)), E(l->description),
        l->stock_no[0] ? F(" (stock %s)", E(l->stock_no)) : "",
        l->serial[0] ? F(", serial %s", E(l->serial)) : "", D(l->created), MC(r, l->price, db),
        MC(r, wt_db_layby_paid(db, l), db), MC(r, wt_db_layby_due(db, l), db));
    out(r, "<h2>Payments</h2><table class=\"list\"><tr><th>No.</th><th>Date</th><th>Method</th>"
           "<th class=\"n\">Amount</th><th></th></tr>");
    for (size_t i = 0; i < db->nlayby_payments; i++) {
        const wt_layby_payment *p = &db->layby_payments[i];
        if (strcmp(p->layby, l->number) != 0)
            continue;
        out(r, "<tr%s><td>%u</td><td>%s</td><td>%s%s</td><td class=\"n\">%s</td><td>",
            p->cancelled ? " class=\"grey\"" : "", (unsigned)p->id, D(p->date), E(p->method),
            p->cancelled ? " (cancelled)" : "", M(p->amount));
        if (!p->cancelled && s == WT_LAYBY_OPEN)
            button_form(r, F("%s&do=unpay&id=%u", act, (unsigned)p->id), "Cancel payment",
                        "Cancel (refund) this payment?", "plain");
        out(r, "</td></tr>");
    }
    out(r, "</table>");
    if (s == WT_LAYBY_OPEN) {
        form_begin(r, act);
        f_hidden(r, "do", "pay");
        f_text(r, "Amount", "amount", M(wt_db_layby_due(db, l)), 12, NULL);
        method_select(r, "method", "Cash", false);
        form_end(r, "Take payment");
    }
    page_end(r);
}

void route_layby(web_req *r)
{
    wt_db db;
    const char *n = PV(r, "n", "");
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    wt_layby *l = n[0] ? wt_db_layby(&db, n) : NULL;
    if (!r->post) {
        if (!n[0]) {
            layby_new_page(r, &db);
        } else if (!l) {
            web_error_page(r, 404, "There is no lay-by %s.", n);
        } else if (PB(r, "print")) {
            char *path = data_file(&db, "statements", F("layby-%s.html", l->number));
            wt_status st = path ? wt_layby_write(&db, l, path) : WT_ERR_NOMEM;
            if (st == WT_OK)
                serve_file(r, path, "text/html; charset=utf-8", NULL);
            else
                web_error_page(r, 500, "The statement couldn't be made: %s.", status_text(st));
            free(path);
        } else {
            layby_page(r, &db, l);
        }
        wt_db_close(&db);
        return;
    }
    const char *what = PV(r, "do", "");
    char num[WT_LAYBY_NO_LEN + 1] = "";
    const char *msg = "Saved.";
    bool ok = true;
    wt_status st = WT_OK;
    if (strcmp(what, "new") == 0) {
        wt_layby nl = {0};
        int64_t first = 0;
        const char *stock = PV(r, "stock", ""), *price = PV(r, "price", "");
        if (!parse_uint(PV(r, "customer", ""), &nl.customer_no) ||
            !wt_db_customer(&db, nl.customer_no)) {
            r->err = "Choose the customer.";
            ok = false;
        } else if (!SETF(r, "The description", nl.description, PV(r, "desc", "")) ||
                   !SETF(r, "The serial number", nl.serial, PV(r, "serial", "")) ||
                   (price[0] && !parse_money(r, "The price", price, &nl.price, true)) ||
                   !parse_money(r, "The first payment", P(r, "pay"), &first, false)) {
            ok = false;
        } else if (stock[0]) {
            wt_stock_item *s = wt_db_stock(&db, stock);
            if (!s) {
                r->err = "That stock item has been removed.";
                ok = false;
            } else {
                WT_SET(nl.stock_no, s->number);
                if (!price[0]) {
                    if (s->price == WT_PRICE_FLEXIBLE) {
                        r->err = "That item has no set price: give the price.";
                        ok = false;
                    }
                    nl.price = s->price;
                }
            }
        } else if (!nl.description[0] || !price[0]) {
            r->err = "Choose a stock item, or describe the item and give its price.";
            ok = false;
        }
        if (ok) {
            st = wt_db_add_layby(&db, &nl, first, first ? PV(r, "method", "Cash") : NULL);
            if (st != WT_OK) {
                r->err = st == WT_ERR_INVALID ? "The first payment must be no more than the price."
                                              : F("The lay-by couldn't be started: %s.",
                                                  status_text(st));
                ok = false;
            }
            WT_SET(num, nl.number);
            msg = F("Started lay-by %s.", nl.number);
        }
        if (!ok) {
            wt_db_close(&db);
            if (db_read(r, &db)) {
                layby_new_page(r, &db);
                wt_db_close(&db);
            }
            return;
        }
    } else if (!l) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no lay-by %s.", n);
        return;
    } else {
        WT_SET(num, l->number);
        if (strcmp(what, "pay") == 0) {
            wt_layby_payment p = {0};
            WT_SET(p.layby, l->number);
            WT_SET(p.method, PV(r, "method", "Cash"));
            if (!parse_money(r, "The amount", P(r, "amount"), &p.amount, true)) {
                ok = false;
            } else if ((st = wt_db_add_layby_payment(&db, &p)) != WT_OK) {
                r->err = st == WT_ERR_INVALID
                             ? "The amount must be more than 0 and no more than is due."
                             : F("The payment couldn't be taken: %s.", status_text(st));
                ok = false;
            }
            msg = F("Took %s.", M(p.amount));
        } else if (strcmp(what, "unpay") == 0) {
            uint32_t id = 0;
            parse_uint(P(r, "id"), &id);
            if ((st = wt_db_cancel_layby_payment(&db, id)) != WT_OK) {
                r->err = st == WT_ERR_CONFLICT ? "The item has been released: its payments stand."
                                               : F("Couldn't cancel it: %s.", status_text(st));
                ok = false;
            }
            msg = "Cancelled the payment.";
        } else if (strcmp(what, "release") == 0) {
            if ((st = wt_db_release_layby(&db, num)) != WT_OK) {
                r->err = st == WT_ERR_CONFLICT ? "It isn't paid in full yet."
                                               : F("Couldn't release it: %s.", status_text(st));
                ok = false;
            }
            msg = "Released the item.";
        } else if (strcmp(what, "cancel") == 0) {
            if ((st = wt_db_cancel_layby(&db, num)) != WT_OK) {
                r->err = st == WT_ERR_CONFLICT
                             ? "Payments stand on it: cancel (refund) them first."
                             : F("Couldn't cancel it: %s.", status_text(st));
                ok = false;
            }
            msg = "Cancelled the lay-by.";
        }
        if (!ok) {
            wt_db_close(&db);
            if (db_read(r, &db)) {
                l = wt_db_layby(&db, num);
                if (l)
                    layby_page(r, &db, l);
                wt_db_close(&db);
            }
            return;
        }
    }
    if (db_commit(r, &db))
        redirect(r, "/layby?n=%s&msg=%s", U(num), U(msg));
}
