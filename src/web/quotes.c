/* Bookr web - quotations. */
#include "web.h"

#include "invoice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *cust_name(const wt_db *db, uint32_t no)
{
    for (size_t i = 0; i < db->ncustomers; i++)
        if (db->customers[i].number == no)
            return db->customers[i].name;
    return "?";
}

typedef struct {
    web_req *r;
    const wt_db *db;
    bool all;
    size_t shown;
} quote_ctx;

static void quote_row(const wt_quote *q, void *vctx)
{
    quote_ctx *cx = vctx;
    wt_quote_state s = wt_quote_state_of(q, wt_date_today());
    if (!cx->all && s != WT_QUOTE_OPEN)
        return;
    out(cx->r, "<tr%s><td><a href=\"/quote?n=%s\">%s</a></td><td>%s</td><td>%s</td><td>%s</td>"
               "<td>%s</td><td>%s</td><td class=\"n\">%s</td></tr>",
        s == WT_QUOTE_OPEN ? " class=\"pending\"" : "", U(q->t.number), E(q->t.number),
        D(q->t.received), E(cust_name(cx->db, q->t.customer_no)), E(q->t.description),
        D(q->valid_until),
        s == WT_QUOTE_CONVERTED ? F("Ticket %s", E(q->ticket_no)) : wt_quote_state_name(s),
        M(wt_ticket_totals(&q->t, cx->db->settings.tax_rate_bp).total));
    cx->shown++;
}

void route_quotes(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    const char *q = PV(r, "q", "");
    bool all = PB(r, "all") || q[0];
    page_begin(r, &db, "Quotations");
    out(r, "<h1>Quotations</h1><form class=\"bar\" method=\"get\" action=\"/quotes\">"
           "<input name=\"q\" value=\"%s\" size=\"30\" placeholder=\"Number, description or "
           "customer\"> <label class=\"chk\"><input type=\"checkbox\" name=\"all\" value=\"1\"%s>"
           " Show all, not only open ones</label> <button type=\"submit\">Find</button> "
           "<a class=\"btn\" href=\"/quote?new=1\">New quotation</a></form>",
        E(q), all ? " checked" : "");
    out(r, "<table class=\"list\"><tr><th>Quotation</th><th>Date</th><th>Customer</th>"
           "<th>For</th><th>Valid until</th><th>State</th><th class=\"n\">Total</th></tr>");
    quote_ctx cx = {r, &db, all, 0};
    if (q[0])
        wt_db_find_quotes(&db, q, quote_row, &cx);
    else
        for (size_t i = db.nquotes; i-- > 0;)
            quote_row(&db.quotes[i], &cx);
    out(r, "</table><p class=\"muted\">%zu quotation%s</p>", cx.shown, cx.shown == 1 ? "" : "s");
    page_end(r);
    wt_db_close(&db);
}

static void quote_fields(web_req *r, const wt_quote *q)
{
    f_text(r, "What it is for", "desc", q->t.description, 40, "required");
    f_text(r, "Manufacturer", "make", q->t.manufacturer, 30, NULL);
    f_text(r, "Model", "model", q->t.model, 30, NULL);
    f_text(r, "Serial number", "serial", q->t.serial, 20, NULL);
    f_text(r, "Valid until", "valid", D(q->valid_until), 10, "type=\"date\"");
    f_area(r, "Work required", "work", q->t.work_required, WT_LONG_TEXT - 1);
    f_area(r, "Notes", "notes", q->t.notes, WT_LONG_TEXT - 1);
    f_text(r, "Discount", "discount", q->t.discount ? M(q->t.discount) : "", 12, NULL);
}

static bool read_quote_fields(web_req *r, wt_quote *q)
{
    if (!SETF(r, "The description", q->t.description, PV(r, "desc", "")) ||
        !SETF(r, "The manufacturer", q->t.manufacturer, PV(r, "make", "")) ||
        !SETF(r, "The model", q->t.model, PV(r, "model", "")) ||
        !SETF(r, "The serial number", q->t.serial, PV(r, "serial", "")) ||
        !SETF(r, "The work required", q->t.work_required, PV(r, "work", "")) ||
        !SETF(r, "The notes", q->t.notes, PV(r, "notes", "")) ||
        !parse_date(r, "Valid until", P(r, "valid"), &q->valid_until, false) ||
        !parse_money(r, "The discount", P(r, "discount"), &q->t.discount, false))
        return false;
    if (!q->t.description[0]) {
        r->err = "Say what the quotation is for.";
        return false;
    }
    return true;
}

static void new_quote_page(web_req *r, const wt_db *db)
{
    page_begin(r, db, "New quotation");
    out(r, "<h1>New quotation</h1>");
    form_begin(r, "/quote?new=1");
    f_hidden(r, "do", "new");
    uint32_t pre = 0;
    parse_uint(P(r, "customer"), &pre);
    customer_select(r, db, "customer", pre, false, true);
    out(r, "<br><span class=\"muted small\">or a new customer:</span><br>");
    f_text(r, "Name", "c_name", "", 60, NULL);
    f_text(r, "Contact number", "c_phone", "", 24, NULL);
    f_text(r, "Email", "c_email", "", 80, "type=\"email\"");
    out(r, "<h2>The quotation</h2>");
    wt_quote blank;
    wt_quote_init(&blank);
    if (db->settings.quote_days > 0)
        blank.valid_until = wt_date_add_days(wt_date_today(), db->settings.quote_days);
    quote_fields(r, &blank);
    wt_quote_free(&blank);
    form_end(r, "Create quotation");
    page_end(r);
}

static void quote_page(web_req *r, const wt_db *db, const wt_quote *q)
{
    wt_quote_state s = wt_quote_state_of(q, wt_date_today());
    const char *act = F("/quote?n=%s", U(q->t.number));
    page_begin(r, db, F("Quotation %s", q->t.number));
    out(r, "<h1>Quotation %s <span class=\"muted\">(%s)</span></h1>", E(q->t.number),
        s == WT_QUOTE_CONVERTED ? F("made into ticket %s", E(q->ticket_no))
                                : wt_quote_state_name(s));
    out(r, "<div class=\"bar\"><a class=\"btn plain\" href=\"%s&print=1\" target=\"_blank\">"
           "Print quotation</a> ",
        act);
    if (s == WT_QUOTE_CONVERTED) {
        out(r, "<a class=\"btn\" href=\"/ticket?n=%s\">Open ticket %s</a> ", U(q->ticket_no),
            E(q->ticket_no));
    } else {
        button_form(r, F("%s&do=convert", act), "Convert to a ticket",
                    "Make this quotation into a work ticket? Quoted stock comes out of stock.",
                    NULL);
        if (q->declined)
            button_form(r, F("%s&do=reopen", act), "Reopen", NULL, "plain");
        else
            button_form(r, F("%s&do=decline", act), "Customer declined", NULL, "plain");
    }
    button_form(r, F("%s&do=remove", act), "Remove", "Remove this quotation?", "danger");
    out(r, "</div><p>Customer: <a href=\"/customer?n=%u\">%s</a> &middot; quoted %s</p>",
        (unsigned)q->t.customer_no, E(cust_name(db, q->t.customer_no)), D(q->t.received));
    bool editable = s != WT_QUOTE_CONVERTED;
    if (editable) {
        form_begin(r, act);
        f_hidden(r, "do", "save");
        quote_fields(r, q);
        form_end(r, "Save");
    }
    out(r, "<h2>Charges</h2>");
    charges_table(r, db, &q->t, act, editable);
    if (editable)
        charges_forms(r, db, act);
    page_end(r);
}

void route_quote(web_req *r)
{
    wt_db db;
    const char *n = PV(r, "n", "");
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    wt_quote *q = n[0] ? wt_db_quote(&db, n) : NULL;
    if (n[0] && !q) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no quotation %s.", n);
        return;
    }
    if (!r->post) {
        if (!q) {
            new_quote_page(r, &db);
        } else if (PB(r, "print")) {
            char *path = data_file(&db, "quotes", F("quote-%s.html", q->t.number));
            wt_status st = path ? wt_quote_write(&db, q, path) : WT_ERR_NOMEM;
            if (st == WT_OK)
                serve_file(r, path, "text/html; charset=utf-8", NULL);
            else
                web_error_page(r, 500, "The quotation couldn't be made: %s.", status_text(st));
            free(path);
        } else {
            quote_page(r, &db, q);
        }
        wt_db_close(&db);
        return;
    }

    const char *what = PV(r, "do", "");
    char num[WT_TICKET_NO_LEN + 1] = "";
    const char *msg = "Saved.";
    bool ok = true;
    wt_status st;
    if (strcmp(what, "new") == 0) {
        wt_quote nq;
        wt_quote_init(&nq);
        nq.t.received = wt_date_today();
        const char *cust = PV(r, "customer", "new");
        ok = read_quote_fields(r, &nq);
        if (ok && strcmp(cust, "new") == 0) {
            wt_customer c = {0};
            ok = SETF(r, "The name", c.name, PV(r, "c_name", "")) &&
                 SETF(r, "The contact number", c.phone, PV(r, "c_phone", "")) &&
                 SETF(r, "The email", c.email, PV(r, "c_email", ""));
            if (ok && !c.name[0]) {
                r->err = "Choose a customer, or give the new customer's name.";
                ok = false;
            }
            if (ok && (st = wt_db_add_customer(&db, &c)) != WT_OK) {
                r->err = F("The customer couldn't be added: %s.", status_text(st));
                ok = false;
            }
            nq.t.customer_no = c.number;
        } else if (ok && (!parse_uint(cust, &nq.t.customer_no) ||
                          !wt_db_customer(&db, nq.t.customer_no))) {
            r->err = "Choose a customer.";
            ok = false;
        }
        if (ok && (st = wt_db_add_quote(&db, &nq)) != WT_OK) {
            r->err = F("The quotation couldn't be created: %s.", status_text(st));
            ok = false;
        }
        if (!ok) {
            wt_quote_free(&nq);
            wt_db_close(&db);
            if (db_read(r, &db)) {
                new_quote_page(r, &db);
                wt_db_close(&db);
            }
            return;
        }
        WT_SET(num, nq.t.number);
        msg = F("Created quotation %s.", num);
    } else if (!q) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no quotation %s.", n);
        return;
    } else {
        WT_SET(num, q->t.number);
        if (strcmp(what, "remove") == 0) {
            wt_db_remove_quote(&db, num);
            if (db_commit(r, &db))
                redirect(r, "/quotes?msg=%s", U(F("Removed quotation %s.", num)));
            return;
        }
        if (q->ticket_no[0]) {
            r->err = "This quotation was made into a ticket and can't be changed.";
            ok = false;
        } else if (strcmp(what, "save") == 0) {
            wt_quote copy = *q; /* the charges stay with q */
            if (!read_quote_fields(r, &copy) || wt_quote_validate(&copy) != WT_OK) {
                if (!r->err)
                    r->err = "A value isn't valid.";
                ok = false;
            } else {
                *q = copy;
            }
        } else if (strcmp(what, "charge") == 0) {
            ok = charges_apply(r, &db, &q->t, q);
            msg = "Added.";
        } else if (strcmp(what, "uncharge") == 0) {
            int64_t line;
            if (!parse_int(r, "The line", P(r, "line"), &line, 0, 100000) ||
                wt_ticket_remove_charge(&q->t, (size_t)line) != WT_OK) {
                r->err = "That line couldn't be removed.";
                ok = false;
            }
            msg = "Removed the line.";
        } else if (strcmp(what, "decline") == 0 || strcmp(what, "reopen") == 0) {
            q->declined = strcmp(what, "decline") == 0;
            msg = q->declined ? "Marked as declined." : "Reopened.";
        } else if (strcmp(what, "convert") == 0) {
            char tno[WT_TICKET_NO_LEN + 1];
            if ((st = wt_db_convert_quote(&db, q, wt_date_today(), tno)) != WT_OK) {
                r->err = F("It couldn't be converted: %s.", status_text(st));
                ok = false;
            } else {
                if (db_commit(r, &db))
                    redirect(r, "/ticket?n=%s&msg=%s", U(tno),
                             U(F("Quotation %s is now ticket %s.", num, tno)));
                return;
            }
        }
    }
    if (!ok) {
        wt_db_close(&db);
        if (db_read(r, &db)) {
            q = wt_db_quote(&db, num);
            if (q)
                quote_page(r, &db, q);
            wt_db_close(&db);
        }
        return;
    }
    if (db_commit(r, &db))
        redirect(r, "/quote?n=%s&msg=%s", U(num), U(msg));
}
