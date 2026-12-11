/* Bookr web - accounts, invoices, statements, service contracts and
 * reports. */
#include "web.h"

#include "invoice.h"
#include "report.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void person_fields(web_req *r, const wt_customer *c);
bool read_person(web_req *r, wt_customer *c);

/* "c12" = customer 12, "h3" = account holder 3 */
static bool parse_acct(const char *s, wt_account *a)
{
    if (!s || (s[0] != 'c' && s[0] != 'h'))
        return false;
    a->kind = s[0] == 'c' ? WT_ACCOUNT_CUSTOMER : WT_ACCOUNT_HOLDER;
    return parse_uint(s + 1, &a->number) && a->number;
}

static const char *acct_key(wt_account a)
{
    return F("%c%u", a.kind == WT_ACCOUNT_CUSTOMER ? 'c' : 'h', (unsigned)a.number);
}

static const char *acct_name(const wt_db *db, wt_account a)
{
    const wt_customer *c = wt_db_account_record(db, a);
    return c ? F("%s%s", c->name, a.kind == WT_ACCOUNT_HOLDER ? " (account holder)" : "")
             : "?";
}

/* ------------------------------------------------------------- accounts */

void route_accounts(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    if (!need_setup(r, &db, WT_AREA_ACCOUNTS))
        return;
    page_begin(r, &db, "Accounts");
    out(r, "<h1>Accounts</h1><div class=\"bar\"><a class=\"btn plain\" href=\"/holder\">Account "
           "holders</a></div><p>Tickets closed with &ldquo;Post to account&rdquo; are owed on the "
           "customer's account, or on an account holder's.</p>");
    out(r, "<table class=\"list\"><tr><th>Account</th><th class=\"n\">Owes</th><th></th></tr>");
    size_t n = 0;
    for (int pass = 0; pass < 2; pass++) {
        size_t count = pass == 0 ? db.ncustomers : db.nholders;
        for (size_t i = 0; i < count; i++) {
            wt_account a = pass == 0 ? (wt_account){WT_ACCOUNT_CUSTOMER, db.customers[i].number}
                                     : (wt_account){WT_ACCOUNT_HOLDER, db.holders[i].number};
            wt_cents bal = wt_db_account_balance(&db, a);
            if (!bal)
                continue;
            n++;
            const char *k = acct_key(a);
            out(r, "<tr><td>%s</td><td class=\"n\">%s</td><td><a class=\"btn\" "
                   "href=\"/payment?a=%s\">Payments</a> <a class=\"btn plain\" "
                   "href=\"/invoice?a=%s\">Invoice</a> <a class=\"btn plain\" "
                   "href=\"/statement?a=%s\">Statement</a></td></tr>",
                E(acct_name(&db, a)), MC(r, bal, &db), k, k, k);
        }
    }
    if (!n)
        out(r, "<tr><td colspan=\"3\" class=\"muted\">No account owes anything.</td></tr>");
    out(r, "</table>");
    page_end(r);
    wt_db_close(&db);
}

static void holder_page(web_req *r, const wt_db *db, const wt_account_holder *h)
{
    page_begin(r, db, h->number ? h->name : "New account holder");
    out(r, "<h1>%s</h1>", h->number ? E(h->name) : "New account holder");
    form_begin(r, h->number ? F("/holder?n=%u", (unsigned)h->number) : "/holder?new=1");
    f_hidden(r, "do", "save");
    person_fields(r, h);
    form_end(r, h->number ? "Save" : "Add account holder");
    if (h->number) {
        wt_account a = {WT_ACCOUNT_HOLDER, h->number};
        out(r, "<p>Owes %s. <a href=\"/payment?a=h%u\">Payments</a> &middot; <a "
               "href=\"/statement?a=h%u\">Statement</a></p><div class=\"bar\">",
            MC(r, wt_db_account_balance(db, a), db), (unsigned)h->number, (unsigned)h->number);
        button_form(r, F("/holder?n=%u&do=remove", (unsigned)h->number),
                    "Remove account holder", "Remove this account holder?", "danger");
        out(r, "</div>");
    }
    page_end(r);
}

void route_holder(web_req *r)
{
    wt_db db;
    uint32_t no = 0;
    parse_uint(P(r, "n"), &no);
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    if (!need_setup(r, &db, WT_AREA_ACCOUNTS))
        return;
    wt_account_holder *cur = no ? wt_db_holder(&db, no) : NULL;
    if (no && !cur) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no account holder %u.", (unsigned)no);
        return;
    }
    if (!r->post) {
        if (cur || PB(r, "new")) {
            wt_account_holder blank = {0};
            holder_page(r, &db, cur ? cur : &blank);
        } else {
            page_begin(r, &db, "Account holders");
            out(r, "<h1>Account holders</h1><p>Companies and others who pay for repairs, such "
                   "as a manufacturer paying for warranty work.</p><div class=\"bar\"><a "
                   "class=\"btn\" href=\"/holder?new=1\">New account holder</a></div>"
                   "<table class=\"list\"><tr><th>No.</th><th>Name</th><th>Phone</th>"
                   "<th class=\"n\">Owes</th></tr>");
            for (size_t i = 0; i < db.nholders; i++) {
                const wt_account_holder *h = &db.holders[i];
                wt_account a = {WT_ACCOUNT_HOLDER, h->number};
                out(r, "<tr><td>%u</td><td><a href=\"/holder?n=%u\">%s</a></td><td>%s</td>"
                       "<td class=\"n\">%s</td></tr>",
                    (unsigned)h->number, (unsigned)h->number, E(h->name), E(h->phone),
                    M(wt_db_account_balance(&db, a)));
            }
            if (!db.nholders)
                out(r, "<tr><td colspan=\"4\" class=\"muted\">None yet.</td></tr>");
            out(r, "</table>");
            page_end(r);
        }
        wt_db_close(&db);
        return;
    }
    wt_status st;
    if (strcmp(PV(r, "do", ""), "remove") == 0) {
        if ((st = wt_db_remove_holder(&db, no)) != WT_OK) {
            wt_db_close(&db);
            web_error_page(r, 400, "The account holder can't be removed: %s",
                           st == WT_ERR_CONFLICT ? "money is owed on the account, or tickets are "
                                                   "billed to it."
                                                 : status_text(st));
            return;
        }
        if (db_commit(r, &db))
            redirect(r, "/holder?msg=%s", U("Removed the account holder."));
        return;
    }
    wt_account_holder h = cur ? *cur : (wt_account_holder){0};
    bool ok = read_person(r, &h);
    if (ok && (st = cur ? wt_db_update_holder(&db, &h) : wt_db_add_holder(&db, &h)) != WT_OK) {
        r->err = F("It couldn't be saved: %s.", status_text(st));
        ok = false;
    }
    if (!ok) {
        wt_db_close(&db);
        if (db_read(r, &db)) {
            wt_account_holder blank = {0};
            cur = no ? wt_db_holder(&db, no) : NULL;
            holder_page(r, &db, cur ? cur : &blank);
            wt_db_close(&db);
        }
        return;
    }
    if (db_commit(r, &db))
        redirect(r, "/holder?n=%u&msg=%s", (unsigned)h.number, U("Saved."));
}

/* ------------------------------------------------------------- payments */

static void payment_page(web_req *r, const wt_db *db, wt_account a)
{
    const char *k = acct_key(a);
    page_begin(r, db, "Account payments");
    out(r, "<h1>%s</h1><p>Owes <b>%s</b>. <a href=\"/invoice?a=%s\">Invoice</a> &middot; "
           "<a href=\"/statement?a=%s\">Statement</a></p>",
        E(acct_name(db, a)), MC(r, wt_db_account_balance(db, a), db), k, k);
    out(r, "<h2>Accept a payment</h2>");
    form_begin(r, F("/payment?a=%s", k));
    f_hidden(r, "do", "pay");
    out(r, "<table class=\"list\"><tr><th>Pay</th><th>Ticket</th><th>Closed</th>"
           "<th>Description</th><th class=\"n\">Due</th><th class=\"n\">Amount paid</th></tr>");
    size_t n = 0;
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (!wt_ticket_on_account(t) || !wt_account_eq(wt_ticket_account(t), a))
            continue;
        wt_cents due = wt_db_ticket_due(db, t);
        if (due <= 0)
            continue;
        n++;
        out(r, "<tr><td><input type=\"checkbox\" name=\"t\" value=\"%s\"></td><td><a "
               "href=\"/ticket?n=%s\">%s</a></td><td>%s</td><td>%s</td><td class=\"n\">%s</td>"
               "<td class=\"n\"><input name=\"amt_%s\" size=\"8\" value=\"%s\"></td></tr>",
            E(t->number), U(t->number), E(t->number), D(t->closed_on), E(t->description),
            M(due), E(t->number), M(due));
    }
    if (!n)
        out(r, "<tr><td colspan=\"6\" class=\"muted\">Nothing is due.</td></tr>");
    out(r, "</table>");
    if (n) {
        method_select(r, "method", "Cash", false);
        f_text(r, "Date", "date", D(wt_date_today()), 10, "type=\"date\"");
        form_end(r, "Accept payment");
    } else {
        form_end(r, NULL);
    }

    out(r, "<h2>Payments received</h2><table class=\"list\"><tr><th>No.</th><th>Date</th>"
           "<th>Ticket</th><th>Method</th><th class=\"n\">Amount</th><th></th></tr>");
    n = 0;
    for (size_t i = db->npayments; i-- > 0;) {
        const wt_payment *p = &db->payments[i];
        if (!wt_account_eq(p->account, a))
            continue;
        n++;
        out(r, "<tr%s><td>%u</td><td>%s</td><td>%s</td><td>%s%s</td><td class=\"n\">%s</td><td>",
            p->cancelled ? " class=\"grey\"" : "", (unsigned)p->id, D(p->date), E(p->ticket),
            E(p->method), p->cancelled ? " (cancelled)" : "", M(p->amount));
        if (!p->cancelled)
            button_form(r, F("/payment?a=%s&do=cancel&id=%u", k, (unsigned)p->id), "Cancel",
                        "Cancel this payment? The amount is owed again.", "plain");
        out(r, "</td></tr>");
    }
    if (!n)
        out(r, "<tr><td colspan=\"6\" class=\"muted\">None.</td></tr>");
    out(r, "</table>");
    page_end(r);
}

void route_payment(web_req *r)
{
    wt_db db;
    wt_account a;
    if (!parse_acct(P(r, "a"), &a)) {
        redirect(r, "/accounts");
        return;
    }
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    if (!need_setup(r, &db, WT_AREA_ACCOUNTS))
        return;
    if (!wt_db_account_record(&db, a)) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no such account.");
        return;
    }
    if (!r->post) {
        payment_page(r, &db, a);
        wt_db_close(&db);
        return;
    }
    bool ok = true;
    const char *msg = "Saved.";
    wt_status st;
    if (strcmp(PV(r, "do", ""), "cancel") == 0) {
        uint32_t id = 0;
        parse_uint(P(r, "id"), &id);
        if ((st = wt_db_cancel_payment(&db, id)) != WT_OK) {
            r->err = F("It couldn't be cancelled: %s.", status_text(st));
            ok = false;
        }
        msg = "Cancelled the payment.";
    } else {
        const char *list[256];
        size_t n = P_all(r, "t", list, 256);
        wt_date date;
        wt_cents total = 0;
        if (!n) {
            r->err = "Tick the tickets being paid.";
            ok = false;
        } else if (!parse_date(r, "The date", P(r, "date"), &date, true)) {
            ok = false;
        }
        for (size_t i = 0; ok && i < n; i++) {
            wt_ticket *t = wt_db_ticket(&db, list[i]);
            wt_payment p = {0};
            p.time = -1;
            p.date = date;
            if (!t || !wt_account_eq(wt_ticket_account(t), a)) {
                r->err = "A ticket isn't on this account.";
                ok = false;
                break;
            }
            if (!parse_money(r, F("The amount for ticket %s", t->number),
                             P(r, F("amt_%s", t->number)), &p.amount, true)) {
                ok = false;
                break;
            }
            p.account = a;
            WT_SET(p.ticket, t->number);
            WT_SET(p.method, PV(r, "method", "Cash"));
            if ((st = wt_db_add_payment(&db, &p)) != WT_OK) {
                r->err = st == WT_ERR_INVALID
                             ? F("Ticket %s has %s due: the amount must be from 0.01 to that.",
                                 t->number, M(wt_db_ticket_due(&db, t)))
                             : F("The payment couldn't be taken: %s.", status_text(st));
                ok = false;
                break;
            }
            total += p.amount;
        }
        msg = F("Took %s.", M(total));
    }
    if (!ok) {
        wt_db_close(&db);
        if (db_read(r, &db)) {
            payment_page(r, &db, a);
            wt_db_close(&db);
        }
        return;
    }
    if (db_commit(r, &db))
        redirect(r, "/payment?a=%s&msg=%s", acct_key(a), U(msg));
}

/* --------------------------------------------------- invoices, statements */

void route_invoice(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    if (!need_setup(r, &db, WT_AREA_ACCOUNTS))
        return;
    const char *list[256];
    size_t n = P_all(r, "t", list, 256);
    wt_account a;
    if (n) {
        char nos[256][WT_TICKET_NO_LEN + 1];
        const char *ptrs[256];
        for (size_t i = 0; i < n; i++) {
            const wt_ticket *t = wt_db_ticket(&db, list[i]);
            WT_SET(nos[i], t ? t->number : list[i]);
            ptrs[i] = nos[i];
        }
        char *path = data_file(&db, "invoices", F("invoice-%s%s.html", nos[0], n > 1 ? "-etc" : ""));
        wt_status st = path ? wt_invoice_write(&db, ptrs, n, wt_date_today(), path) : WT_ERR_NOMEM;
        if (st == WT_OK)
            serve_file(r, path, "text/html; charset=utf-8", NULL);
        else
            web_error_page(r, 400, "The invoice couldn't be made: %s",
                           st == WT_ERR_CONFLICT ? "the tickets are owed by different accounts."
                                                 : status_text(st));
        free(path);
        wt_db_close(&db);
        return;
    }
    if (!parse_acct(P(r, "a"), &a) || !wt_db_account_record(&db, a)) {
        wt_db_close(&db);
        redirect(r, "/accounts");
        return;
    }
    page_begin(r, &db, "Invoice");
    out(r, "<h1>Invoice: %s</h1><p>Tick the tickets to put on one invoice.</p>",
        E(acct_name(&db, a)));
    out(r, "<form class=\"f\" method=\"get\" action=\"/invoice\" target=\"_blank\">"
           "<table class=\"list\"><tr><th></th><th>Ticket</th><th>Date</th><th>Description</th>"
           "<th class=\"n\">Due</th></tr>");
    for (size_t i = 0; i < db.ntickets; i++) {
        const wt_ticket *t = &db.tickets[i];
        bool mine = t->closed ? (wt_ticket_on_account(t) && wt_account_eq(wt_ticket_account(t), a))
                              : (a.kind == WT_ACCOUNT_CUSTOMER && t->customer_no == a.number);
        if (!mine)
            continue;
        wt_cents due = t->closed ? wt_db_ticket_due(&db, t)
                                 : wt_ticket_totals(t, db.settings.tax_rate_bp).balance;
        out(r, "<tr><td><input type=\"checkbox\" name=\"t\" value=\"%s\"%s></td><td>%s</td>"
               "<td>%s</td><td>%s</td><td class=\"n\">%s</td></tr>",
            E(t->number), due > 0 && t->closed ? " checked" : "", E(t->number),
            D(t->closed ? t->closed_on : t->received), E(t->description), M(due));
    }
    out(r, "</table><button type=\"submit\">Make the invoice</button></form>");
    page_end(r);
    wt_db_close(&db);
}

void route_statement(web_req *r)
{
    wt_db db;
    wt_account a;
    if (!db_read(r, &db))
        return;
    if (!need_setup(r, &db, WT_AREA_ACCOUNTS))
        return;
    if (!parse_acct(P(r, "a"), &a) || !wt_db_account_record(&db, a)) {
        wt_db_close(&db);
        redirect(r, "/accounts");
        return;
    }
    const char *month = PV(r, "month", "");
    int y = 0, m = 0;
    if (month[0] && sscanf(month, "%d-%d", &y, &m) == 2 && y > 1900 && m >= 1 && m <= 12) {
        char *path = data_file(&db, "statements",
                               F("statement-%s-%04d-%02d.html", acct_key(a), y, m));
        wt_status st = path ? wt_statement_write(&db, a, y, m, wt_date_today(), path)
                            : WT_ERR_NOMEM;
        if (st == WT_OK)
            serve_file(r, path, "text/html; charset=utf-8", NULL);
        else
            web_error_page(r, 500, "The statement couldn't be made: %s.", status_text(st));
        free(path);
        wt_db_close(&db);
        return;
    }
    wt_date t = wt_date_today();
    int ly = t.month == 1 ? t.year - 1 : t.year, lm = t.month == 1 ? 12 : t.month - 1;
    page_begin(r, &db, "Statement");
    out(r, "<h1>Statement: %s</h1><form class=\"f\" method=\"get\" action=\"/statement\" "
           "target=\"_blank\"><input type=\"hidden\" name=\"a\" value=\"%s\"><div class=\"fld\">"
           "<label>Month</label><input type=\"month\" name=\"month\" value=\"%04d-%02d\"></div>"
           "<div><button type=\"submit\">Make the statement</button></div></form>",
        E(acct_name(&db, a)), acct_key(a), ly, lm);
    page_end(r);
    wt_db_close(&db);
}

/* ------------------------------------------------------ service contracts */

static const char *cust_name(const wt_db *db, uint32_t no)
{
    for (size_t i = 0; i < db->ncustomers; i++)
        if (db->customers[i].number == no)
            return db->customers[i].name;
    return "?";
}

void route_contracts(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    if (!need_setup(r, &db, WT_AREA_CONTRACTS))
        return;
    bool all = PB(r, "all");
    wt_date today = wt_date_today();
    page_begin(r, &db, "Service contracts");
    out(r, "<h1>Service contracts</h1><div class=\"bar\"><a class=\"btn\" href=\"/contract?new=1\">"
           "New contract</a> <a class=\"btn plain\" href=\"/contracts%s\">%s</a></div>",
        all ? "" : "?all=1", all ? "Current ones only" : "Show all");
    out(r, "<table class=\"list\"><tr><th>Contract</th><th>Customer</th><th>Description</th>"
           "<th>From</th><th>To</th><th>State</th><th class=\"n\">Fee</th><th class=\"n\">Due</th>"
           "</tr>");
    size_t n = 0;
    for (size_t i = db.ncontracts; i-- > 0;) {
        const wt_contract *c = &db.contracts[i];
        wt_contract_state s = wt_contract_state_on(c, today);
        if (!all && s != WT_CONTRACT_ACTIVE && s != WT_CONTRACT_FUTURE)
            continue;
        n++;
        out(r, "<tr%s><td><a href=\"/contract?n=%s\">%s</a></td><td>%s</td><td>%s</td><td>%s</td>"
               "<td>%s</td><td>%s</td><td class=\"n\">%s</td><td class=\"n\">%s</td></tr>",
            s == WT_CONTRACT_ACTIVE ? " class=\"done\"" : "", U(c->number), E(c->number),
            E(cust_name(&db, c->customer_no)), E(c->description), D(c->start), D(c->end),
            wt_contract_state_name(s), M(c->fee), M(wt_db_contract_due(&db, c)));
    }
    if (!n)
        out(r, "<tr><td colspan=\"8\" class=\"muted\">No service contracts.</td></tr>");
    out(r, "</table>");
    page_end(r);
    wt_db_close(&db);
}

static void contract_page(web_req *r, const wt_db *db, const wt_contract *c)
{
    bool is_new = !c->number[0];
    const char *act = is_new ? "/contract?new=1" : F("/contract?n=%s", U(c->number));
    page_begin(r, db, is_new ? "New service contract" : F("Contract %s", c->number));
    if (is_new) {
        out(r, "<h1>New service contract</h1>");
    } else {
        wt_contract_state s = wt_contract_state_on(c, wt_date_today());
        out(r, "<h1>Contract %s <span class=\"muted\">(%s)</span></h1><div class=\"bar\">"
               "<a class=\"btn plain\" href=\"%s&print=1\" target=\"_blank\">Print contract</a> ",
            E(c->number), wt_contract_state_name(s), act);
        button_form(r, F("%s&do=remove", act), "Remove", "Remove this contract?", "danger");
        out(r, "</div><p>Fee %s &middot; paid %s &middot; <b>due %s</b> &middot; repairs covered "
               "so far would have cost %s more</p>",
            MC(r, c->fee, db), MC(r, wt_db_contract_paid(db, c), db),
            MC(r, wt_db_contract_due(db, c), db), MC(r, wt_db_contract_cost(db, c), db));
    }
    if (!c->cancelled) {
        form_begin(r, act);
        f_hidden(r, "do", is_new ? "new" : "save");
        customer_select(r, db, "customer", c->customer_no, false, false);
        f_text(r, "Description", "desc", c->description, 60, "required");
        out(r, "<br>");
        f_text(r, "Starts", "start", D(c->start), 10, "type=\"date\"");
        f_text(r, "Ends (blank = a year)", "end", D(c->end), 10, "type=\"date\"");
        f_text(r, "Fee", "fee", M(c->fee), 12, NULL);
        f_text(r, "Labour discount %", "labour", M(c->labour_bp), 8, NULL);
        f_text(r, "Parts discount %", "parts", M(c->parts_bp), 8, NULL);
        f_area(r, "Notes", "notes", c->notes, 240);
        form_end(r, is_new ? "Add contract" : "Save");
    } else {
        out(r, "<p>Cancelled from %s.</p>", D(c->cancelled_on));
    }
    if (is_new) {
        page_end(r);
        return;
    }
    out(r, "<h2>Payments</h2><table class=\"list\"><tr><th>No.</th><th>Date</th><th>Method</th>"
           "<th class=\"n\">Amount</th><th></th></tr>");
    for (size_t i = 0; i < db->ncontract_payments; i++) {
        const wt_contract_payment *p = &db->contract_payments[i];
        if (strcmp(p->contract, c->number) != 0)
            continue;
        out(r, "<tr%s><td>%u</td><td>%s</td><td>%s%s</td><td class=\"n\">%s</td><td>",
            p->cancelled ? " class=\"grey\"" : "", (unsigned)p->id, D(p->date), E(p->method),
            p->cancelled ? " (cancelled)" : "", M(p->amount));
        if (!p->cancelled)
            button_form(r, F("%s&do=unpay&id=%u", act, (unsigned)p->id), "Cancel", NULL, "plain");
        out(r, "</td></tr>");
    }
    out(r, "</table>");
    wt_cents due = wt_db_contract_due(db, c);
    if (!c->cancelled && due > 0) {
        form_begin(r, act);
        f_hidden(r, "do", "pay");
        f_text(r, "Amount", "amount", M(due), 12, NULL);
        method_select(r, "method", "Cash", false);
        f_text(r, "Date", "date", D(wt_date_today()), 10, "type=\"date\"");
        form_end(r, "Take payment");
    }
    if (!c->cancelled) {
        out(r, "<h2>Cancel the contract</h2>");
        form_begin(r, act);
        f_hidden(r, "do", "cancel");
        f_text(r, "Cancelled from", "date", D(wt_date_today()), 10, "type=\"date\"");
        form_end(r, "Cancel contract");
    }
    page_end(r);
}

static bool read_contract(web_req *r, wt_contract *c)
{
    const char *end = PV(r, "end", "");
    if (!parse_uint(P(r, "customer"), &c->customer_no) || !c->customer_no) {
        r->err = "Choose the customer.";
        return false;
    }
    if (!SETF(r, "The description", c->description, PV(r, "desc", "")) ||
        !SETF(r, "The notes", c->notes, PV(r, "notes", "")) ||
        !parse_date(r, "The start", P(r, "start"), &c->start, true) ||
        !parse_date(r, "The end", end, &c->end, false) ||
        !parse_money(r, "The fee", P(r, "fee"), &c->fee, false) ||
        !parse_money(r, "The labour discount", P(r, "labour"), &c->labour_bp, false) ||
        !parse_money(r, "The parts discount", P(r, "parts"), &c->parts_bp, false))
        return false;
    if (!c->description[0]) {
        r->err = "The description is needed.";
        return false;
    }
    if (!end[0]) {
        wt_date next = {c->start.year + 1, c->start.month, c->start.day};
        if (!wt_date_valid(next))
            next.day--;
        c->end = wt_date_add_days(next, -1);
    }
    return true;
}

void route_contract(web_req *r)
{
    wt_db db;
    const char *n = PV(r, "n", "");
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    if (!need_setup(r, &db, WT_AREA_CONTRACTS))
        return;
    wt_contract *c = n[0] ? wt_db_contract(&db, n) : NULL;
    if (n[0] && !c) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no contract %s.", n);
        return;
    }
    if (!r->post) {
        if (c && PB(r, "print")) {
            char *path = data_file(&db, "contracts", F("contract-%s.html", c->number));
            wt_status st = path ? wt_contract_write(&db, c, path) : WT_ERR_NOMEM;
            if (st == WT_OK)
                serve_file(r, path, "text/html; charset=utf-8", NULL);
            else
                web_error_page(r, 500, "The contract couldn't be made: %s.", status_text(st));
            free(path);
        } else {
            wt_contract blank = {0};
            blank.start = wt_date_today();
            contract_page(r, &db, c ? c : &blank);
        }
        wt_db_close(&db);
        return;
    }
    const char *what = PV(r, "do", "");
    char num[WT_CONTRACT_NO_LEN + 1] = "";
    const char *msg = "Saved.";
    bool ok = true;
    wt_status st;
    if (strcmp(what, "new") == 0) {
        wt_contract nc = {0};
        if (!read_contract(r, &nc)) {
            ok = false;
        } else if ((st = wt_db_add_contract(&db, &nc)) != WT_OK) {
            r->err = st == WT_ERR_INVALID ? "Check the dates: the end must be on or after the start."
                                          : F("It couldn't be added: %s.", status_text(st));
            ok = false;
        }
        WT_SET(num, nc.number);
        msg = F("Added contract %s.", nc.number);
    } else if (!c) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no contract %s.", n);
        return;
    } else {
        WT_SET(num, c->number);
        wt_date today = wt_date_today();
        if (strcmp(what, "save") == 0) {
            wt_contract copy = *c;
            if (!read_contract(r, &copy)) {
                ok = false;
            } else if ((st = wt_db_update_contract(&db, &copy)) != WT_OK) {
                r->err = st == WT_ERR_INVALID
                             ? "Check the dates, and that the fee isn't below what has been paid."
                             : F("It couldn't be saved: %s.", status_text(st));
                ok = false;
            }
        } else if (strcmp(what, "pay") == 0) {
            wt_contract_payment p = {0};
            WT_SET(p.contract, num);
            WT_SET(p.method, PV(r, "method", "Cash"));
            if (!parse_money(r, "The amount", P(r, "amount"), &p.amount, true) ||
                !parse_date(r, "The date", P(r, "date"), &p.date, true)) {
                ok = false;
            } else if ((st = wt_db_add_contract_payment(&db, &p)) != WT_OK) {
                r->err = st == WT_ERR_INVALID ? "The amount must be from 0.01 up to what is due."
                                              : F("It couldn't be taken: %s.", status_text(st));
                ok = false;
            }
            msg = "Took the payment.";
        } else if (strcmp(what, "unpay") == 0) {
            uint32_t id = 0;
            parse_uint(P(r, "id"), &id);
            if ((st = wt_db_cancel_contract_payment(&db, id)) != WT_OK) {
                r->err = F("It couldn't be cancelled: %s.", status_text(st));
                ok = false;
            }
            msg = "Cancelled the payment.";
        } else if (strcmp(what, "cancel") == 0) {
            wt_date d = today;
            if (!parse_date(r, "The date", P(r, "date"), &d, true) ||
                (st = wt_db_cancel_contract(&db, num, d)) != WT_OK) {
                if (!r->err)
                    r->err = "It couldn't be cancelled.";
                ok = false;
            }
            msg = "Cancelled the contract.";
        } else if (strcmp(what, "remove") == 0) {
            if ((st = wt_db_remove_contract(&db, num)) != WT_OK) {
                r->err = st == WT_ERR_CONFLICT ? "Payments have been taken on it: cancel it instead."
                                               : F("It couldn't be removed: %s.", status_text(st));
                ok = false;
            } else {
                if (db_commit(r, &db))
                    redirect(r, "/contracts?msg=%s", U(F("Removed contract %s.", num)));
                return;
            }
        }
    }
    if (!ok) {
        wt_db_close(&db);
        if (db_read(r, &db)) {
            wt_contract blank = {0};
            blank.start = wt_date_today();
            c = num[0] ? wt_db_contract(&db, num) : NULL;
            contract_page(r, &db, c ? c : &blank);
            wt_db_close(&db);
        }
        return;
    }
    if (db_commit(r, &db))
        redirect(r, "/contract?n=%s&msg=%s", U(num), U(msg));
}

/* --------------------------------------------------------------- reports */

void route_reports(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    if (!need_setup(r, &db, WT_AREA_REPORTS))
        return;
    size_t nrep;
    const wt_report_def *defs = wt_reports(&nrep);
    const wt_report_def *d = wt_report_find(PV(r, "id", ""));
    page_begin(r, &db, d ? d->name : "Reports");
    if (!d) {
        out(r, "<h1>Reports</h1>");
        const char *group = "";
        for (size_t i = 0; i < nrep; i++) {
            if (strcmp(group, defs[i].group) != 0) {
                if (group[0])
                    out(r, "</ul>");
                group = defs[i].group;
                out(r, "<h2>%s</h2><ul>", E(group));
            }
            out(r, "<li><a href=\"/reports?id=%s\">%s</a> <span class=\"muted small\">%s</span>"
                   "</li>",
                U(defs[i].id), E(defs[i].name), E(defs[i].about));
        }
        out(r, "</ul>");
        page_end(r);
        wt_db_close(&db);
        return;
    }

    /* the options form */
    wt_date today = wt_date_today();
    wt_date first = {today.year, today.month, 1};
    out(r, "<h1>%s</h1><p class=\"muted\">%s &middot; <a href=\"/reports\">All reports</a></p>",
        E(d->name), E(d->about));
    out(r, "<form class=\"f\" method=\"get\" action=\"/reports\"><input type=\"hidden\" "
           "name=\"id\" value=\"%s\"><input type=\"hidden\" name=\"run\" value=\"1\">",
        E(d->id));
    if (d->params & WT_RP_PERIOD)
        out(r, "<div class=\"fld\"><label>From</label><input type=\"date\" name=\"from\" "
               "value=\"%s\"></div><div class=\"fld\"><label>To</label><input type=\"date\" "
               "name=\"to\" value=\"%s\"></div>",
            E(PV(r, "from", D(first))), E(PV(r, "to", D(today))));
    if (d->params & WT_RP_CUSTOMER) {
        uint32_t pre = 0;
        parse_uint(P(r, "customer"), &pre);
        out(r, "<div class=\"fld\"><label>Customer</label><select name=\"customer\">");
        for (size_t i = 0; i < db.ncustomers; i++)
            out(r, "<option value=\"%u\"%s>%s (%u)</option>", (unsigned)db.customers[i].number,
                db.customers[i].number == pre ? " selected" : "", E(db.customers[i].name),
                (unsigned)db.customers[i].number);
        out(r, "</select></div>");
    }
    if (d->params & WT_RP_EMPLOYEE) {
        uint32_t pre = 0;
        parse_uint(P(r, "employee"), &pre);
        out(r, "<div class=\"fld\"><label>Employee</label><select name=\"employee\"><option "
               "value=\"0\">Everyone</option>");
        for (size_t i = 0; i < db.nemployees; i++)
            out(r, "<option value=\"%u\"%s>%s</option>", (unsigned)db.employees[i].number,
                db.employees[i].number == pre ? " selected" : "", E(db.employees[i].name));
        out(r, "</select></div>");
    }
    if (d->params & WT_RP_OPTION) {
        int sel = atoi(PV(r, "option", "0"));
        out(r, "<div class=\"fld\"><label>Show</label><select name=\"option\">");
        char label[80];
        for (int i = 0; wt_report_option(d, i, label, sizeof label); i++)
            out(r, "<option value=\"%d\"%s>%s</option>", i, i == sel ? " selected" : "",
                E(label));
        out(r, "</select></div>");
    }
    if (d->params & (WT_RP_SEARCH | WT_RP_TICKET))
        out(r, "<div class=\"fld\"><label>%s</label><input name=\"search\" value=\"%s\" "
               "maxlength=\"40\"></div>",
            (d->params & WT_RP_TICKET) ? "Ticket number" : "Search for",
            E(PV(r, "search", "")));
    out(r, "<div><button type=\"submit\">Show the report</button> <button type=\"submit\" "
           "name=\"as\" value=\"html\" formtarget=\"_blank\" class=\"plain\">Printable page"
           "</button> <button type=\"submit\" name=\"as\" value=\"csv\" class=\"plain\">"
           "Spreadsheet (.csv)</button></div></form>");

    if (PB(r, "run")) {
        wt_report_args a = {0};
        bool ok = parse_date(r, "From", P(r, "from"), &a.from, false) &&
                  parse_date(r, "To", P(r, "to"), &a.to, false);
        parse_uint(P(r, "customer"), &a.customer);
        parse_uint(P(r, "employee"), &a.employee);
        a.option = atoi(PV(r, "option", "0"));
        WT_SET(a.search, PV(r, "search", ""));
        wt_report rep;
        memset(&rep, 0, sizeof rep);
        wt_status st = ok ? wt_report_run(&db, d, &a, &rep) : WT_ERR_INVALID;
        const char *as = PV(r, "as", "");
        if (st != WT_OK) {
            out(r, "<div class=\"msg err\">%s</div>",
                E(r->err ? r->err
                         : "The report needs the details above (a customer, a search or a "
                           "period that doesn't end before it starts)."));
        } else if (strcmp(as, "html") == 0 || strcmp(as, "csv") == 0) {
            bool csv = as[0] == 'c';
            char *path = data_file(&db, "reports", F("%s.%s", d->id, csv ? "csv" : "html"));
            st = !path ? WT_ERR_NOMEM
                 : csv ? wt_report_write_csv(&rep, path)
                       : wt_report_write_html(&db, &rep, path);
            if (st == WT_OK) {
                r->body.len = 0;
                serve_file(r, path, csv ? "text/csv; charset=utf-8" : "text/html; charset=utf-8",
                           csv ? F("%s.csv", d->id) : NULL);
            } else {
                out(r, "<div class=\"msg err\">The file couldn't be written.</div>");
            }
            free(path);
            wt_report_free(&rep);
            wt_db_close(&db);
            if (st == WT_OK)
                return;
            page_end(r);
            return;
        } else {
            out(r, "<h2>%s</h2><p class=\"muted\">%s</p><table class=\"list\"><tr>",
                E(rep.title), E(rep.subtitle));
            for (size_t c = 0; c < rep.ncols; c++)
                out(r, "<th%s>%s</th>", rep.col_kind[c] == WT_COL_NUMBER ? " class=\"n\"" : "",
                    E(rep.col_name[c]));
            out(r, "</tr>");
            for (size_t row = 0; row < rep.nrows; row++) {
                out(r, "<tr>");
                for (size_t c = 0; c < rep.ncols; c++)
                    out(r, "<td%s>%s</td>",
                        rep.col_kind[c] == WT_COL_NUMBER ? " class=\"n\"" : "",
                        E(wt_report_cell(&rep, row, c)));
                out(r, "</tr>");
            }
            if (!rep.nrows)
                out(r, "<tr><td colspan=\"%zu\" class=\"muted\">Nothing to show.</td></tr>",
                    rep.ncols);
            if (rep.total) {
                out(r, "<tr class=\"tot\">");
                for (size_t c = 0; c < rep.ncols; c++)
                    out(r, "<td%s>%s</td>",
                        rep.col_kind[c] == WT_COL_NUMBER ? " class=\"n\"" : "",
                        E(rep.total[c] ? rep.total[c] : ""));
                out(r, "</tr>");
            }
            out(r, "</table>");
            if (rep.note[0])
                out(r, "<p>%s</p>", E(rep.note));
        }
        wt_report_free(&rep);
    }
    page_end(r);
    wt_db_close(&db);
}
