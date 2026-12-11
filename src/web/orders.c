/* Bookr web - suppliers and stock orders. */
#include "web.h"

#include "invoice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------- a supplier's or account holder's details */

void person_fields(web_req *r, const wt_customer *c)
{
    f_text(r, "Name", "name", c->name, 60, "required");
    f_text(r, "Contact", "contact", c->contact, 40, NULL);
    out(r, "<br>");
    f_text(r, "Address", "addr1", c->address1, 60, NULL);
    f_text(r, "", "addr2", c->address2, 60, NULL);
    f_text(r, "", "addr3", c->address3, 60, NULL);
    f_text(r, "Postcode", "postcode", c->postcode, 16, NULL);
    out(r, "<br>");
    f_text(r, "Phone", "phone", c->phone, 24, NULL);
    f_text(r, "Email", "email", c->email, 80, "type=\"email\"");
}

bool read_person(web_req *r, wt_customer *c)
{
    if (!SETF(r, "The name", c->name, PV(r, "name", "")) ||
        !SETF(r, "The contact", c->contact, PV(r, "contact", "")) ||
        !SETF(r, "The address", c->address1, PV(r, "addr1", "")) ||
        !SETF(r, "The address", c->address2, PV(r, "addr2", "")) ||
        !SETF(r, "The address", c->address3, PV(r, "addr3", "")) ||
        !SETF(r, "The postcode", c->postcode, PV(r, "postcode", "")) ||
        !SETF(r, "The phone number", c->phone, PV(r, "phone", "")) ||
        !SETF(r, "The email", c->email, PV(r, "email", "")))
        return false;
    if (!c->name[0]) {
        r->err = "The name is needed.";
        return false;
    }
    return true;
}

/* ------------------------------------------------------------ suppliers */

static const char *supplier_name(const wt_db *db, uint32_t no)
{
    for (size_t i = 0; i < db->nsuppliers; i++)
        if (db->suppliers[i].number == no)
            return db->suppliers[i].name;
    return "?";
}

void route_suppliers(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    if (!need_setup(r, &db, WT_AREA_ORDERS))
        return;
    page_begin(r, &db, "Suppliers");
    out(r, "<h1>Suppliers</h1><div class=\"bar\"><a class=\"btn\" href=\"/supplier?new=1\">New "
           "supplier</a> <a class=\"btn plain\" href=\"/orders\">Stock orders</a></div>"
           "<table class=\"list\"><tr><th>No.</th><th>Name</th><th>Contact</th><th>Phone</th>"
           "<th>Email</th></tr>");
    for (size_t i = 0; i < db.nsuppliers; i++) {
        const wt_supplier *s = &db.suppliers[i];
        out(r, "<tr><td>%u</td><td><a href=\"/supplier?n=%u\">%s</a></td><td>%s</td><td>%s</td>"
               "<td>%s</td></tr>",
            (unsigned)s->number, (unsigned)s->number, E(s->name), E(s->contact), E(s->phone),
            E(s->email));
    }
    if (!db.nsuppliers)
        out(r, "<tr><td colspan=\"5\" class=\"muted\">No suppliers yet.</td></tr>");
    out(r, "</table>");
    page_end(r);
    wt_db_close(&db);
}

static void supplier_page(web_req *r, const wt_db *db, const wt_supplier *s)
{
    page_begin(r, db, s->number ? s->name : "New supplier");
    out(r, "<h1>%s</h1>", s->number ? E(s->name) : "New supplier");
    form_begin(r, s->number ? F("/supplier?n=%u", (unsigned)s->number) : "/supplier");
    f_hidden(r, "do", "save");
    person_fields(r, s);
    form_end(r, s->number ? "Save" : "Add supplier");
    if (s->number) {
        out(r, "<div class=\"bar\"><a class=\"btn\" href=\"/order?new=1&supplier=%u\">New order "
               "to this supplier</a> ",
            (unsigned)s->number);
        button_form(r, F("/supplier?n=%u&do=remove", (unsigned)s->number), "Remove supplier",
                    "Remove this supplier?", "danger");
        out(r, "</div>");
    }
    page_end(r);
}

void route_supplier(web_req *r)
{
    wt_db db;
    uint32_t no = 0;
    parse_uint(P(r, "n"), &no);
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    if (!need_setup(r, &db, WT_AREA_ORDERS))
        return;
    wt_supplier *cur = no ? wt_db_supplier(&db, no) : NULL;
    if (no && !cur) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no supplier %u.", (unsigned)no);
        return;
    }
    if (!r->post) {
        wt_supplier blank = {0};
        supplier_page(r, &db, cur ? cur : &blank);
        wt_db_close(&db);
        return;
    }
    wt_status st;
    if (strcmp(PV(r, "do", ""), "remove") == 0) {
        if ((st = wt_db_remove_supplier(&db, no)) != WT_OK) {
            wt_db_close(&db);
            web_error_page(r, 400, "The supplier can't be removed: %s",
                           st == WT_ERR_CONFLICT ? "there are orders to them." : status_text(st));
            return;
        }
        if (db_commit(r, &db))
            redirect(r, "/suppliers?msg=%s", U("Removed the supplier."));
        return;
    }
    wt_supplier s = cur ? *cur : (wt_supplier){0};
    bool ok = read_person(r, &s);
    if (ok && (st = cur ? wt_db_update_supplier(&db, &s) : wt_db_add_supplier(&db, &s)) != WT_OK) {
        r->err = F("The supplier couldn't be saved: %s.", status_text(st));
        ok = false;
    }
    if (!ok) {
        wt_db_close(&db);
        if (db_read(r, &db)) {
            wt_supplier blank = {0};
            cur = no ? wt_db_supplier(&db, no) : NULL;
            supplier_page(r, &db, cur ? cur : &blank);
            wt_db_close(&db);
        }
        return;
    }
    if (db_commit(r, &db))
        redirect(r, "/supplier?n=%u&msg=%s", (unsigned)s.number, U("Saved."));
}

/* --------------------------------------------------------------- orders */

typedef struct {
    web_req *r;
    const wt_db *db;
    bool all;
    size_t shown;
} order_ctx;

static void order_row(const wt_order *o, void *vctx)
{
    order_ctx *cx = vctx;
    wt_order_state s = wt_order_state_of(o);
    if (!cx->all && s == WT_ORDER_COMPLETE)
        return;
    out(cx->r, "<tr%s><td><a href=\"/order?n=%s\">%s</a></td><td>%s</td><td>%s</td>"
               "<td class=\"n\">%zu</td><td>%s</td><td class=\"n\">%s</td></tr>",
        s == WT_ORDER_COMPLETE ? "" : " class=\"pending\"", U(o->number), E(o->number),
        D(o->created), E(supplier_name(cx->db, o->supplier_no)), o->nlines,
        wt_order_state_name(s), M(wt_order_total(o)));
    cx->shown++;
}

void route_orders(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    if (!need_setup(r, &db, WT_AREA_ORDERS))
        return;
    const char *q = PV(r, "q", "");
    bool all = PB(r, "all") || q[0];
    page_begin(r, &db, "Stock orders");
    out(r, "<h1>Stock orders</h1><form class=\"bar\" method=\"get\" action=\"/orders\">"
           "<input name=\"q\" value=\"%s\" size=\"28\" placeholder=\"Order, supplier or item\"> "
           "<label class=\"chk\"><input type=\"checkbox\" name=\"all\" value=\"1\"%s> Show "
           "received orders too</label> <button type=\"submit\">Find</button> "
           "<a class=\"btn\" href=\"/order?new=1\">New order</a> "
           "<a class=\"btn plain\" href=\"/suppliers\">Suppliers</a></form>",
        E(q), all ? " checked" : "");
    out(r, "<table class=\"list\"><tr><th>Order</th><th>Date</th><th>Supplier</th>"
           "<th class=\"n\">Lines</th><th>State</th><th class=\"n\">Total</th></tr>");
    order_ctx cx = {r, &db, all, 0};
    if (q[0])
        wt_db_find_orders(&db, q, order_row, &cx);
    else
        for (size_t i = db.norders; i-- > 0;)
            order_row(&db.orders[i], &cx);
    out(r, "</table><p class=\"muted\">%zu order%s</p>", cx.shown, cx.shown == 1 ? "" : "s");
    page_end(r);
    wt_db_close(&db);
}

static void new_order_page(web_req *r, const wt_db *db)
{
    page_begin(r, db, "New stock order");
    out(r, "<h1>New stock order</h1>");
    if (!db->nsuppliers) {
        out(r, "<p>Add a supplier first. <a class=\"btn\" href=\"/supplier?new=1\">New supplier"
               "</a></p>");
        page_end(r);
        return;
    }
    uint32_t pre = 0;
    parse_uint(P(r, "supplier"), &pre);
    form_begin(r, "/order?new=1");
    f_hidden(r, "do", "new");
    f_select_begin(r, "Supplier", "supplier");
    for (size_t i = 0; i < db->nsuppliers; i++)
        f_option(r, F("%u", (unsigned)db->suppliers[i].number), db->suppliers[i].name,
                 db->suppliers[i].number == pre);
    f_select_end(r);
    f_text(r, "Notes", "notes", "", 120, NULL);
    form_end(r, "Create the order");
    page_end(r);
}

static void price_rule_fields(web_req *r, bool allow_set)
{
    f_select_begin(r, "Sales price", "rule");
    f_option(r, "keep", "Leave the price as it is", true);
    f_option(r, "markup", "Cost plus a markup", false);
    if (allow_set)
        f_option(r, "set", "Set a new price", false);
    f_select_end(r);
    f_text(r, "Markup %", "markup", "", 8, NULL);
    if (allow_set)
        f_text(r, "New price", "newprice", "", 12, NULL);
}

static bool read_price_rule(web_req *r, const wt_db *db, wt_price_rule *rule)
{
    const char *k = PV(r, "rule", "keep");
    *rule = (wt_price_rule){WT_PRICE_KEEP, 0};
    if (strcmp(k, "markup") == 0) {
        rule->kind = WT_PRICE_MARKUP;
        const char *m = PV(r, "markup", "");
        if (!m[0]) {
            rule->value = db->settings.markup_bp;
            return true;
        }
        return parse_money(r, "The markup", m, &rule->value, true);
    }
    if (strcmp(k, "set") == 0) {
        rule->kind = WT_PRICE_SET;
        return parse_money(r, "The new price", P(r, "newprice"), &rule->value, true);
    }
    return true;
}

static int cmp_stock_desc(const void *a, const void *b)
{
    const wt_stock_item *x = *(const wt_stock_item *const *)a,
                        *y = *(const wt_stock_item *const *)b;
    return wt_strcasecmp(x->description, y->description);
}

static void order_page(web_req *r, const wt_db *db, const wt_order *o)
{
    wt_order_state s = wt_order_state_of(o);
    const char *act = F("/order?n=%s", U(o->number));
    page_begin(r, db, F("Order %s", o->number));
    out(r, "<h1>Order %s <span class=\"muted\">(%s)</span></h1>", E(o->number),
        wt_order_state_name(s));
    out(r, "<div class=\"bar\"><a class=\"btn plain\" href=\"%s&print=1\" target=\"_blank\">"
           "Print order</a> ",
        act);
    button_form(r, F("%s&do=remove", act), "Remove order", "Remove this order?", "danger");
    out(r, "</div><p>Supplier: <a href=\"/supplier?n=%u\">%s</a> &middot; created %s</p>",
        (unsigned)o->supplier_no, E(supplier_name(db, o->supplier_no)), D(o->created));
    form_begin(r, act);
    f_hidden(r, "do", "notes");
    f_text(r, "Notes", "notes", o->notes, 120, NULL);
    form_end(r, "Save notes");

    out(r, "<h2>Items</h2><table class=\"list\"><tr><th>#</th><th>Item</th><th>Their code</th>"
           "<th class=\"n\">Ordered</th><th class=\"n\">Received</th><th class=\"n\">Cost</th>"
           "<th>Change</th><th>Receive</th><th></th></tr>");
    for (size_t i = 0; i < o->nlines; i++) {
        const wt_order_line *l = &o->lines[i];
        bool open = l->received < l->qty;
        out(r, "<tr%s><td>%zu</td><td>%s <span class=\"muted small\">%s</span></td><td>%s</td>"
               "<td class=\"n\">%lld</td><td class=\"n\">%lld%s</td><td class=\"n\">%s</td><td>",
            open ? " class=\"pending\"" : "", i + 1, E(l->description), E(l->stock_no),
            E(l->supplier_code), (long long)l->qty, (long long)l->received,
            wt_date_is_set(l->received_on) ? F(" <span class=\"muted small\">%s</span>",
                                               D(l->received_on))
                                           : "",
            M(l->cost));
        out(r, "<form class=\"inline\" method=\"post\" action=\"%s&do=set&line=%zu\">"
               "<input name=\"qty\" size=\"3\" value=\"%lld\"> x <input name=\"cost\" size=\"6\" "
               "value=\"%s\"> <input name=\"code\" size=\"8\" value=\"%s\" placeholder=\"code\">"
               " <button class=\"plain\">Set</button></form></td><td>",
            act, i, (long long)l->qty, M(l->cost), E(l->supplier_code));
        if (open)
            out(r, "<form class=\"inline\" method=\"post\" action=\"%s&do=receive&line=%zu\">"
                   "<input name=\"qty\" size=\"3\" value=\"%lld\"> <button>Receive</button>"
                   "</form>",
                act, i, (long long)(l->qty - l->received));
        out(r, "</td><td>");
        if (!l->received)
            button_form(r, F("%s&do=unline&line=%zu", act, i), "Remove", NULL, "plain");
        out(r, "</td></tr>");
    }
    if (!o->nlines)
        out(r, "<tr><td colspan=\"9\" class=\"muted\">Nothing on the order yet.</td></tr>");
    out(r, "<tr class=\"tot\"><td colspan=\"5\" class=\"n\">Total</td><td class=\"n\">%s</td>"
           "<td colspan=\"3\"></td></tr></table>",
        MC(r, wt_order_total(o), db));

    if (s == WT_ORDER_OPEN || s == WT_ORDER_PART) {
        form_begin(r, act);
        f_hidden(r, "do", "receiveall");
        out(r, "<b>Receive everything outstanding</b><br>");
        price_rule_fields(r, false);
        form_end(r, "Receive all");
    }

    if (db->nstock) {
        form_begin(r, act);
        f_hidden(r, "do", "add");
        out(r, "<b>Add an item</b><br>");
        const wt_stock_item **list = malloc((db->nstock + 1) * sizeof *list);
        for (size_t i = 0; list && i < db->nstock; i++)
            list[i] = &db->stock[i];
        if (list)
            qsort(list, db->nstock, sizeof *list, cmp_stock_desc);
        f_select_begin(r, "Stock item", "stock_no");
        for (size_t i = 0; list && i < db->nstock; i++)
            f_option(r, list[i]->number,
                     F("%s (%s) - %lld in stock, reorder at %lld", list[i]->description,
                       list[i]->number, (long long)list[i]->quantity,
                       (long long)list[i]->reorder_level),
                     false);
        f_select_end(r);
        free(list);
        f_text(r, "Quantity (blank = its order quantity)", "qty", "", 6, NULL);
        f_text(r, "Cost each (blank = its cost)", "cost", "", 10, NULL);
        f_text(r, "Their code", "code", "", 20, NULL);
        form_end(r, "Add to the order");
    }
    page_end(r);
}

void route_order(web_req *r)
{
    wt_db db;
    const char *n = PV(r, "n", "");
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    if (!need_setup(r, &db, WT_AREA_ORDERS))
        return;
    wt_order *o = n[0] ? wt_db_order(&db, n) : NULL;
    if (n[0] && !o) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no order %s.", n);
        return;
    }
    if (!r->post) {
        if (!o) {
            new_order_page(r, &db);
        } else if (PB(r, "print")) {
            char *path = data_file(&db, "orders", F("order-%s.html", o->number));
            wt_status st = path ? wt_order_write(&db, o, path) : WT_ERR_NOMEM;
            if (st == WT_OK)
                serve_file(r, path, "text/html; charset=utf-8", NULL);
            else
                web_error_page(r, 500, "The order couldn't be made: %s.", status_text(st));
            free(path);
        } else {
            order_page(r, &db, o);
        }
        wt_db_close(&db);
        return;
    }
    const char *what = PV(r, "do", "");
    char num[WT_ORDER_NO_LEN + 1] = "";
    const char *msg = "Saved.";
    bool ok = true;
    wt_status st = WT_OK;
    wt_date today = wt_date_today();
    if (strcmp(what, "new") == 0) {
        wt_order no;
        wt_order_init(&no);
        if (!parse_uint(P(r, "supplier"), &no.supplier_no) ||
            !SETF(r, "The notes", no.notes, PV(r, "notes", ""))) {
            if (!r->err)
                r->err = "Choose the supplier.";
            ok = false;
        } else if ((st = wt_db_add_order(&db, &no)) != WT_OK) {
            r->err = F("The order couldn't be created: %s.", status_text(st));
            ok = false;
        }
        WT_SET(num, no.number);
        wt_order_free(&no);
        if (!ok) {
            wt_db_close(&db);
            if (db_read(r, &db)) {
                new_order_page(r, &db);
                wt_db_close(&db);
            }
            return;
        }
        msg = F("Created order %s: now add the items.", num);
    } else if (!o) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no order %s.", n);
        return;
    } else {
        WT_SET(num, o->number);
        int64_t line = -1;
        if (P(r, "line") && !parse_int(r, "The line", P(r, "line"), &line, 0,
                                       (int64_t)o->nlines - 1))
            ok = false;
        if (!ok) {
        } else if (strcmp(what, "remove") == 0) {
            if ((st = wt_db_remove_order(&db, num)) != WT_OK) {
                r->err = st == WT_ERR_CONFLICT ? "Items on this order have been received."
                                               : F("It couldn't be removed: %s.", status_text(st));
                ok = false;
            } else {
                if (db_commit(r, &db))
                    redirect(r, "/orders?msg=%s", U(F("Removed order %s.", num)));
                return;
            }
        } else if (strcmp(what, "notes") == 0) {
            ok = SETF(r, "The notes", o->notes, PV(r, "notes", ""));
        } else if (strcmp(what, "add") == 0) {
            wt_stock_item *s = wt_db_stock(&db, PV(r, "stock_no", ""));
            int64_t qty = 0;
            wt_cents cost = -1;
            const char *qs = PV(r, "qty", ""), *cs = PV(r, "cost", ""), *code = PV(r, "code", "");
            if (!s) {
                r->err = "Choose a stock item.";
                ok = false;
            } else if ((qs[0] && !parse_int(r, "The quantity", qs, &qty, 1, 1000000)) ||
                       (cs[0] && !parse_money(r, "The cost", cs, &cost, true))) {
                ok = false;
            } else if ((st = wt_db_order_add_item(&db, o, s->number, qty, cost,
                                                  code[0] ? code : NULL)) != WT_OK) {
                r->err = st == WT_ERR_DUPLICATE
                             ? "That item is already on the order: change its line instead."
                             : F("It couldn't be added: %s.", status_text(st));
                ok = false;
            }
            msg = "Added.";
        } else if (strcmp(what, "set") == 0 && line >= 0) {
            int64_t qty;
            wt_cents cost;
            const char *code = PV(r, "code", "");
            if (!parse_int(r, "The quantity", P(r, "qty"), &qty, 1, 1000000) ||
                !parse_money(r, "The cost", P(r, "cost"), &cost, true)) {
                ok = false;
            } else if ((st = wt_db_order_set_line(&db, o, (size_t)line, qty, cost, code)) !=
                       WT_OK) {
                r->err = st == WT_ERR_INVALID
                             ? "The quantity can't be below what has been received."
                             : F("It couldn't be changed: %s.", status_text(st));
                ok = false;
            }
        } else if (strcmp(what, "unline") == 0 && line >= 0) {
            if ((st = wt_db_order_remove_line(&db, o, (size_t)line)) != WT_OK) {
                r->err = "Some of that line has been received.";
                ok = false;
            }
            msg = "Removed the line.";
        } else if (strcmp(what, "receive") == 0 && line >= 0) {
            int64_t qty;
            wt_price_rule rule = {WT_PRICE_KEEP, 0};
            if (!parse_int(r, "The quantity", P(r, "qty"), &qty, 1, 1000000)) {
                ok = false;
            } else if ((st = wt_db_order_receive(&db, o, (size_t)line, qty, -1, rule, today)) !=
                       WT_OK) {
                r->err = st == WT_ERR_INVALID ? "That is more than is outstanding."
                         : st == WT_ERR_NOT_FOUND ? "That stock item has been removed."
                                                  : F("It couldn't be received: %s.",
                                                      status_text(st));
                ok = false;
            }
            msg = "Received: the stock count is updated.";
        } else if (strcmp(what, "receiveall") == 0) {
            wt_price_rule rule;
            size_t count = 0;
            if (!read_price_rule(r, &db, &rule)) {
                ok = false;
            } else if ((st = wt_db_order_receive_all(&db, o, rule, today, &count)) != WT_OK) {
                r->err = F("Receiving failed: %s.", status_text(st));
                ok = false;
            }
            msg = F("Received %zu line%s.", count, count == 1 ? "" : "s");
        } else {
            r->err = "Unknown action.";
            ok = false;
        }
    }
    if (!ok) {
        wt_db_close(&db);
        if (db_read(r, &db)) {
            o = wt_db_order(&db, num);
            if (o)
                order_page(r, &db, o);
            wt_db_close(&db);
        }
        return;
    }
    if (db_commit(r, &db))
        redirect(r, "/order?n=%s&msg=%s", U(num), U(msg));
}
