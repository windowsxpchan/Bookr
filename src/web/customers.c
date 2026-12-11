/* Bookr web - customers. */
#include "web.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    web_req *r;
    size_t shown;
} cust_ctx;

static void customer_row(const wt_customer *c, void *vctx)
{
    cust_ctx *cx = vctx;
    out(cx->r, "<tr><td><a href=\"/customer?n=%u\">%u</a></td><td><a href=\"/customer?n=%u\">"
               "%s</a></td><td>%s</td><td>%s</td></tr>",
        (unsigned)c->number, (unsigned)c->number, (unsigned)c->number, E(c->name),
        E(c->phone[0] ? c->phone : c->mobile), E(c->email));
    cx->shown++;
}

void route_customers(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    const char *q = PV(r, "q", "");
    page_begin(r, &db, "Customers");
    out(r, "<h1>Customers</h1><form class=\"bar\" method=\"get\" action=\"/customers\">"
           "<input name=\"q\" value=\"%s\" size=\"30\" placeholder=\"Name, number, phone or "
           "email\" autofocus> <button type=\"submit\">Find</button> <a class=\"btn\" "
           "href=\"/customer?new=1\">New customer</a></form>",
        E(q));
    out(r, "<table class=\"list\"><tr><th>No.</th><th>Name</th><th>Contact number</th>"
           "<th>Email</th></tr>");
    cust_ctx cx = {r, 0};
    if (q[0])
        wt_db_find_customers(&db, q, customer_row, &cx);
    else
        for (size_t i = 0; i < db.ncustomers; i++)
            customer_row(&db.customers[i], &cx);
    out(r, "</table><p class=\"muted\">%zu customer%s</p>", cx.shown, cx.shown == 1 ? "" : "s");
    page_end(r);
    wt_db_close(&db);
}

static void customer_form(web_req *r, const wt_db *db, const wt_customer *c)
{
    (void)db;
    form_begin(r, c->number ? F("/customer?n=%u", (unsigned)c->number) : "/customer");
    f_hidden(r, "do", "save");
    f_text(r, "Name", "name", c->name, 60, "required");
    f_text(r, "Contact number", "phone", c->phone[0] ? c->phone : c->mobile, 24, NULL);
    f_text(r, "Email", "email", c->email, 80, "type=\"email\"");
    form_end(r, c->number ? "Save" : "Add customer");
}

static void customer_page(web_req *r, const wt_db *db, const wt_customer *c)
{
    if (!c->number) {
        page_begin(r, db, "New customer");
        out(r, "<h1>New customer</h1>");
        customer_form(r, db, c);
        page_end(r);
        return;
    }
    page_begin(r, db, c->name);
    out(r, "<h1>%s <span class=\"muted\">(customer %u)</span></h1><div class=\"bar\">"
           "<a class=\"btn\" href=\"/ticket/new?customer=%u\">New ticket</a> "
           "<a class=\"btn plain\" href=\"/quote?new=1&customer=%u\">New quotation</a> ",
        E(c->name), (unsigned)c->number, (unsigned)c->number, (unsigned)c->number);
    button_form(r, F("/customer?n=%u&do=remove", (unsigned)c->number), "Remove customer",
                "Remove this customer?", "danger");
    out(r, "</div>");
    customer_form(r, db, c);
    if (c->address1[0] || c->postcode[0])
        out(r, "<p class=\"muted small\">Address kept from before: %s %s %s %s</p>",
            E(c->address1), E(c->address2), E(c->address3), E(c->postcode));
    wt_account a = {WT_ACCOUNT_CUSTOMER, c->number};
    wt_cents bal = wt_db_account_balance(db, a);
    if (bal)
        out(r, "<p>Owes %s on account. <a href=\"/payment?a=c%u\">Take a payment</a></p>",
            MC(r, bal, db), (unsigned)c->number);
    out(r, "<h2>Tickets</h2><table class=\"list\"><tr><th>Ticket</th><th>Received</th>"
           "<th>Description</th><th>Status</th><th class=\"n\">Total</th></tr>");
    size_t n = 0;
    for (size_t i = db->ntickets; i-- > 0;) {
        const wt_ticket *t = &db->tickets[i];
        if (t->customer_no != c->number)
            continue;
        n++;
        out(r, "<tr class=\"%s\"><td><a href=\"/ticket?n=%s\">%s</a></td><td>%s</td><td>%s</td>"
               "<td>%s</td><td class=\"n\">%s</td></tr>",
            t->closed ? "" : t->completed ? "done" : "pending", U(t->number), E(t->number),
            D(t->received), E(t->description), E(t->closed ? "Closed" : t->status),
            M(wt_ticket_totals(t, db->settings.tax_rate_bp).total));
    }
    if (!n)
        out(r, "<tr><td colspan=\"5\" class=\"muted\">No tickets.</td></tr>");
    out(r, "</table>");
    page_end(r);
}

void route_customer(web_req *r)
{
    wt_db db;
    uint32_t no = 0;
    parse_uint(P(r, "n"), &no);
    if (!r->post) {
        if (!db_read(r, &db))
            return;
        wt_customer blank = {0};
        const wt_customer *c = no ? wt_db_customer(&db, no) : &blank;
        if (!c) {
            wt_db_close(&db);
            web_error_page(r, 404, "There is no customer %u.", (unsigned)no);
            return;
        }
        customer_page(r, &db, c);
        wt_db_close(&db);
        return;
    }
    if (!db_write(r, &db))
        return;
    const char *what = PV(r, "do", "save");
    wt_customer *cur = no ? wt_db_customer(&db, no) : NULL;
    if (no && !cur) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no customer %u.", (unsigned)no);
        return;
    }
    if (strcmp(what, "remove") == 0) {
        if (!need_setup(r, &db, WT_AREA_REMOVE))
            return;
        wt_status st = wt_db_remove_customer(&db, no);
        if (st != WT_OK) {
            wt_db_close(&db);
            web_error_page(r, 400, "The customer can't be removed: %s",
                           st == WT_ERR_CONFLICT
                               ? "they have tickets, quotations, contracts, lay-bys or money "
                                 "owing."
                               : status_text(st));
            return;
        }
        if (db_commit(r, &db))
            redirect(r, "/customers?msg=%s", U("Removed the customer."));
        return;
    }
    wt_customer c = cur ? *cur : (wt_customer){0};
    bool ok = SETF(r, "The name", c.name, PV(r, "name", "")) &&
              SETF(r, "The contact number", c.phone, PV(r, "phone", "")) &&
              SETF(r, "The email", c.email, PV(r, "email", ""));
    if (ok && cur && !c.phone[0])
        c.mobile[0] = '\0';
    if (ok && !c.name[0]) {
        r->err = "The name is needed.";
        ok = false;
    }
    wt_status st = WT_OK;
    if (ok) {
        st = cur ? wt_db_update_customer(&db, &c) : wt_db_add_customer(&db, &c);
        if (st != WT_OK) {
            r->err = F("The customer couldn't be saved: %s.", status_text(st));
            ok = false;
        }
    }
    if (!ok) {
        wt_db_close(&db);
        if (!db_read(r, &db))
            return;
        wt_customer blank = {0};
        const wt_customer *show = no ? wt_db_customer(&db, no) : &blank;
        customer_page(r, &db, show ? show : &blank);
        wt_db_close(&db);
        return;
    }
    if (db_commit(r, &db))
        redirect(r, "/customer?n=%u&msg=%s", (unsigned)c.number, U(cur ? "Saved." : "Added."));
}
