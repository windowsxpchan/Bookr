#include "invoice.h"

#include "fsutil.h"
#include "strutil.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------- helpers */

typedef struct {
    FILE *fp;
    bool failed;
    wt_date_order order; /* day/month or month/day, from the settings */
} out;

static void put(out *o, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (vfprintf(o->fp, fmt, ap) < 0)
        o->failed = true;
    va_end(ap);
}

/* Text with HTML special characters escaped; newlines become <br>. */
static void esc(out *o, const char *s)
{
    for (; *s; s++) {
        const char *e = NULL;
        switch (*s) {
        case '&': e = "&amp;"; break;
        case '<': e = "&lt;"; break;
        case '>': e = "&gt;"; break;
        case '"': e = "&quot;"; break;
        case '\'': e = "&#39;"; break;
        case '\n': e = "<br>"; break;
        case '\r': e = ""; break;
        default: break;
        }
        if (e ? fputs(e, o->fp) < 0 : fputc(*s, o->fp) == EOF)
            o->failed = true;
    }
}

static void money(out *o, const wt_db *db, wt_cents v)
{
    char m[24];
    wt_format_fixed2(v < 0 ? -v : v, m);
    if (v < 0)
        put(o, "-");
    esc(o, db->settings.currency);
    put(o, "%s", m);
}

static int date_key(wt_date d)
{
    return d.year * 10000 + d.month * 100 + d.day;
}

static void date_text(out *o, wt_date d)
{
    if (!wt_date_is_set(d))
        return;
    if (o->order == WT_DATE_MDY)
        put(o, "%02d/%02d/%04d", d.month, d.day, d.year);
    else
        put(o, "%02d/%02d/%04d", d.day, d.month, d.year);
}

static const wt_ticket *find_ticket(const wt_db *db, const char *number)
{
    char norm[WT_TICKET_NO_LEN + 1];
    if (wt_ticket_normalize_no(number, norm) != WT_OK)
        return NULL;
    for (size_t i = 0; i < db->ntickets; i++)
        if (strcmp(db->tickets[i].number, norm) == 0)
            return &db->tickets[i];
    return NULL;
}

static const char *const k_months[] = {"January", "February", "March",     "April",
                                       "May",     "June",     "July",      "August",
                                       "September", "October", "November", "December"};

static void page_start(out *o, const wt_db *db, const char *title)
{
    put(o, "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">\n<title>");
    esc(o, title);
    put(o, " - ");
    esc(o, db->settings.shop_name);
    put(o,
        "</title>\n<style>\n"
        "body{font:11pt/1.4 Arial,Helvetica,sans-serif;color:#111;margin:2em auto;max-width:"
        "48em;padding:0 1em}\n"
        "header{display:flex;justify-content:space-between;align-items:flex-start;"
        "border-bottom:2px solid #333;padding-bottom:.6em;margin-bottom:1.2em}\n"
        "h1{font-size:20pt;margin:0}h2{font-size:12pt;margin:1.4em 0 .3em}\n"
        ".doc{font-size:18pt;font-weight:bold;letter-spacing:.08em;text-align:right}\n"
        ".muted{color:#555}.to{margin-bottom:1em}\n"
        "table{width:100%%;border-collapse:collapse;margin:.4em 0}\n"
        "th,td{text-align:left;padding:.25em .4em;border-bottom:1px solid #ddd;"
        "vertical-align:top}\n"
        "th{border-bottom:1px solid #333;font-weight:bold}\n"
        ".n{text-align:right;white-space:nowrap}\n"
        ".totals{width:auto;margin-left:auto}.totals td{border:none;padding:.1em .4em}\n"
        ".grand td{border-top:2px solid #333;font-weight:bold;font-size:12pt}\n"
        "footer{margin-top:2em;font-size:9pt;color:#555}\n"
        "@media print{body{margin:0}}\n"
        "</style></head><body>\n<header><div><h1>");
    esc(o, db->settings.shop_name);
    put(o, "</h1><div class=\"muted\">");
    const wt_settings *s = &db->settings;
    if (s->shop_address[0]) {
        esc(o, s->shop_address);
        put(o, "<br>");
    }
    if (s->shop_phone[0]) {
        put(o, "Tel. ");
        esc(o, s->shop_phone);
        put(o, "<br>");
    }
    if (s->shop_email[0]) {
        esc(o, s->shop_email);
        put(o, "<br>");
    }
    if (s->tax_number[0]) {
        put(o, "Tax no. ");
        esc(o, s->tax_number);
    }
    put(o, "</div></div><div class=\"doc\">");
    esc(o, title);
    put(o, "</div></header>\n");
}

static void page_end(out *o)
{
    put(o, "</body></html>\n");
}

static void address_block(out *o, const wt_customer *c, const char *label)
{
    put(o, "<div class=\"to\"><span class=\"muted\">%s</span><br><strong>", label);
    esc(o, c ? c->name : "(account removed)");
    put(o, "</strong>");
    if (c) {
        const char *lines[] = {c->contact, c->address1, c->address2, c->address3, c->postcode};
        for (size_t i = 0; i < WT_ARRAY_LEN(lines); i++) {
            if (lines[i][0]) {
                put(o, "<br>");
                if (i == 0)
                    put(o, "Attn. ");
                esc(o, lines[i]);
            }
        }
        const char *phone = c->phone[0] ? c->phone : c->mobile;
        if (phone[0]) {
            put(o, "<br>Tel. ");
            esc(o, phone);
        }
        if (c->email[0]) {
            put(o, "<br>");
            esc(o, c->email);
        }
    }
    put(o, "</div>\n");
}

/* The "detail" column of a charge line. */
static void charge_detail(out *o, const wt_db *db, const wt_charge *c)
{
    char a[24], b[24];
    switch (c->kind) {
    case WT_CHARGE_LABOUR_HOURLY:
        wt_format_fixed2(c->unit, a);
        put(o, "%lld:%02lld h at ", (long long)(c->quantity / 60), (long long)(c->quantity % 60));
        esc(o, db->settings.currency);
        put(o, "%s/h", a);
        break;
    case WT_CHARGE_LABOUR_FLAT:
        if (c->quantity != 1) {
            wt_format_fixed2(c->unit, a);
            put(o, "%lld &times; ", (long long)c->quantity);
            esc(o, db->settings.currency);
            put(o, "%s", a);
        }
        break;
    case WT_CHARGE_STOCK:
        wt_format_fixed2(c->unit, a);
        put(o, "%lld &times; ", (long long)c->quantity);
        esc(o, db->settings.currency);
        put(o, "%s", a);
        if (c->discount_bp) {
            wt_format_fixed2(c->discount_bp, b);
            put(o, ", less %s%%", b);
        }
        break;
    case WT_CHARGE_PERCENT:
        wt_format_fixed2(c->quantity, a);
        put(o, "%s%% of labour%s", a, c->percent_incl_stock ? " and parts" : "");
        break;
    }
}

static void totals_row(out *o, const wt_db *db, const char *label, wt_cents v, bool grand)
{
    put(o, "<tr%s><td>%s</td><td class=\"n\">", grand ? " class=\"grand\"" : "", label);
    money(o, db, v);
    put(o, "</td></tr>\n");
}

/* The lines of a ticket or quote; true if some are not taxed. */
static bool charge_table(out *o, const wt_db *db, const wt_ticket *t)
{
    bool untaxed = false;
    put(o, "<table><tr><th>Description</th><th>Detail</th><th class=\"n\">Amount</th></tr>\n");
    for (size_t i = 0; i < t->ncharges; i++) {
        const wt_charge *c = &t->charges[i];
        put(o, "<tr><td>");
        esc(o, c->description);
        put(o, "</td><td>");
        charge_detail(o, db, c);
        put(o, "</td><td class=\"n\">");
        money(o, db, wt_ticket_line_amount(t, i));
        if (!c->taxable && db->settings.tax_rate_bp) {
            put(o, " *");
            untaxed = true;
        }
        put(o, "</td></tr>\n");
    }
    if (t->ncharges == 0)
        put(o, "<tr><td colspan=\"3\" class=\"muted\">No charges</td></tr>\n");
    put(o, "</table>\n");
    return untaxed;
}

/* One ticket's section; returns what is still due on it. */
static wt_cents ticket_section(out *o, const wt_db *db, const wt_ticket *t, bool for_holder)
{
    put(o, "<h2>%s %s</h2>\n<div class=\"muted\">", t->sale ? "Sale" : "Ticket", t->number);
    put(o, "Received ");
    date_text(o, t->received);
    if (t->closed) {
        put(o, " &middot; completed ");
        date_text(o, t->closed_on);
    }
    if (for_holder) {
        const wt_customer *c = NULL;
        for (size_t i = 0; i < db->ncustomers; i++)
            if (db->customers[i].number == t->customer_no)
                c = &db->customers[i];
        put(o, " &middot; customer: ");
        esc(o, c ? c->name : "walk-in");
    }
    put(o, "<br>");
    esc(o, t->description);
    if (t->manufacturer[0] || t->model[0]) {
        put(o, " &middot; ");
        esc(o, t->manufacturer);
        put(o, " ");
        esc(o, t->model);
    }
    if (t->serial[0]) {
        put(o, " &middot; ");
        esc(o, db->settings.serial_label);
        put(o, ": ");
        esc(o, t->serial);
    }
    put(o, "</div>\n");

    bool untaxed = charge_table(o, db, t);

    wt_totals tot = wt_ticket_totals(t, db->settings.tax_rate_bp);
    wt_cents paid = wt_db_ticket_paid(db, t->number);
    put(o, "<table class=\"totals\">\n");
    totals_row(o, db, "Subtotal", tot.subtotal, false);
    if (db->settings.tax_rate_bp) {
        char rate[24], label[48];
        wt_format_fixed2(db->settings.tax_rate_bp, rate);
        snprintf(label, sizeof label, "Tax at %s%%", rate);
        totals_row(o, db, label, tot.tax, false);
    }
    if (tot.discount)
        totals_row(o, db, "Discount", -tot.discount, false);
    totals_row(o, db, "Total", tot.total, false);
    if (tot.deposit)
        totals_row(o, db, "Deposit paid", -tot.deposit, false);
    if (paid)
        totals_row(o, db, "Paid on account", -paid, false);

    wt_cents due;
    if (t->closed && !wt_ticket_on_account(t)) {
        put(o, "<tr><td colspan=\"2\" class=\"muted\">Paid in full");
        if (t->payment_method[0]) {
            put(o, " by ");
            esc(o, t->payment_method);
        }
        put(o, "</td></tr>\n");
        due = 0;
    } else {
        due = tot.balance - paid;
        totals_row(o, db, t->closed ? "Amount due" : "Amount due on completion", due, false);
    }
    put(o, "</table>\n");
    if (untaxed)
        put(o, "<div class=\"muted\">* not taxed</div>\n");
    return due;
}

static wt_status finish(out *o, wt_status st)
{
    if (fclose(o->fp) != 0)
        o->failed = true;
    return st != WT_OK ? st : o->failed ? WT_ERR_IO : WT_OK;
}

/* ------------------------------------------------------------- invoices */

wt_status wt_invoice_write(const wt_db *db, const char *const *ticket_nos, size_t n,
                           wt_date today, const char *path)
{
    if (n == 0)
        return WT_ERR_INVALID;
    const wt_ticket **list = calloc(n, sizeof *list);
    if (!list)
        return WT_ERR_NOMEM;
    wt_status st = WT_OK;
    for (size_t i = 0; i < n && st == WT_OK; i++) {
        list[i] = find_ticket(db, ticket_nos[i]);
        if (!list[i])
            st = WT_ERR_NOT_FOUND;
        else if (!wt_account_eq(wt_ticket_account(list[i]), wt_ticket_account(list[0])))
            st = WT_ERR_CONFLICT;
        else if (list[i]->customer_no == WT_WALK_IN && !list[i]->account_holder)
            st = WT_ERR_INVALID; /* nobody to address it to */
    }
    if (st != WT_OK) {
        free(list);
        return st;
    }
    wt_account acct = wt_ticket_account(list[0]);

    out o = {wt_fopen(path, "wb"), false, db->settings.date_order};
    if (!o.fp) {
        free(list);
        return WT_ERR_IO;
    }
    page_start(&o, db, "INVOICE");
    put(&o, "<table class=\"totals\" style=\"margin:0 0 1em 0\"><tr><td>Date</td><td>");
    date_text(&o, today);
    put(&o, "</td></tr><tr><td>Invoice no.</td><td>%s%s</td></tr>", list[0]->number,
        n > 1 ? " (combined)" : "");
    put(&o, "<tr><td>Account</td><td>%s %u</td></tr></table>\n",
        acct.kind == WT_ACCOUNT_HOLDER ? "Account holder" : "Customer", (unsigned)acct.number);
    address_block(&o, wt_db_account_record(db, acct), "Invoice to");

    wt_cents due = 0;
    for (size_t i = 0; i < n; i++)
        due += ticket_section(&o, db, list[i], acct.kind == WT_ACCOUNT_HOLDER);
    if (n > 1) {
        put(&o, "<table class=\"totals\">\n");
        totals_row(&o, db, "Total due, all tickets", due, true);
        put(&o, "</table>\n");
    }
    put(&o, "<footer>Please quote the invoice number with your payment. Thank you for your "
            "business.</footer>\n");
    page_end(&o);
    free(list);
    return finish(&o, WT_OK);
}

/* ------------------------------------------------------------ statements */

typedef struct {
    wt_date date;
    int order; /* postings before payments on the same day */
    const wt_ticket *ticket;
    const wt_payment *payment;
} entry;

static int entry_cmp(const void *a, const void *b)
{
    const entry *x = a, *y = b;
    int dx = date_key(x->date), dy = date_key(y->date);
    if (dx != dy)
        return dx < dy ? -1 : 1;
    return x->order - y->order;
}

static wt_cents posted_amount(const wt_db *db, const wt_ticket *t)
{
    return wt_ticket_totals(t, db->settings.tax_rate_bp).balance;
}

wt_statement_totals wt_statement_figures(const wt_db *db, wt_account a, int year, int month)
{
    int start = year * 10000 + month * 100, end = start + 99;
    wt_statement_totals r = {0, 0, 0, 0};
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (!wt_ticket_on_account(t) || !wt_account_eq(wt_ticket_account(t), a))
            continue;
        int k = date_key(t->closed_on);
        if (k < start)
            r.opening += posted_amount(db, t);
        else if (k <= end)
            r.posted += posted_amount(db, t);
    }
    for (size_t i = 0; i < db->npayments; i++) {
        const wt_payment *p = &db->payments[i];
        if (p->cancelled || !wt_account_eq(p->account, a))
            continue;
        int k = date_key(p->date);
        if (k < start)
            r.opening -= p->amount;
        else if (k <= end)
            r.received += p->amount;
    }
    r.closing = r.opening + r.posted - r.received;
    return r;
}

wt_status wt_statement_write(const wt_db *db, wt_account a, int year, int month,
                             wt_date today, const char *path)
{
    if (month < 1 || month > 12 || year < 1900 || year > 9999)
        return WT_ERR_INVALID;
    const wt_customer *who = wt_db_account_record(db, a);
    if (!who)
        return WT_ERR_NOT_FOUND;

    int start = year * 10000 + month * 100, end = start + 99;
    entry *e = calloc(db->ntickets + db->npayments + 1, sizeof *e);
    if (!e)
        return WT_ERR_NOMEM;
    size_t ne = 0;
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        int k = date_key(t->closed_on);
        if (wt_ticket_on_account(t) && wt_account_eq(wt_ticket_account(t), a) && k >= start &&
            k <= end)
            e[ne++] = (entry){t->closed_on, 0, t, NULL};
    }
    for (size_t i = 0; i < db->npayments; i++) {
        const wt_payment *p = &db->payments[i];
        int k = date_key(p->date);
        if (!p->cancelled && wt_account_eq(p->account, a) && k >= start && k <= end)
            e[ne++] = (entry){p->date, 1, NULL, p};
    }
    qsort(e, ne, sizeof *e, entry_cmp);
    wt_statement_totals fig = wt_statement_figures(db, a, year, month);

    out o = {wt_fopen(path, "wb"), false, db->settings.date_order};
    if (!o.fp) {
        free(e);
        return WT_ERR_IO;
    }
    page_start(&o, db, "STATEMENT");
    put(&o, "<table class=\"totals\" style=\"margin:0 0 1em 0\"><tr><td>Period</td><td>%s %d"
            "</td></tr><tr><td>Date</td><td>",
        k_months[month - 1], year);
    date_text(&o, today);
    put(&o, "</td></tr><tr><td>Account</td><td>%s %u</td></tr></table>\n",
        a.kind == WT_ACCOUNT_HOLDER ? "Account holder" : "Customer", (unsigned)a.number);
    address_block(&o, who, "Statement for");

    put(&o, "<table><tr><th>Date</th><th>Details</th><th class=\"n\">Charges</th>"
            "<th class=\"n\">Payments</th><th class=\"n\">Balance</th></tr>\n");
    put(&o, "<tr><td></td><td>Balance brought forward</td><td></td><td></td><td class=\"n\">");
    money(&o, db, fig.opening);
    put(&o, "</td></tr>\n");
    wt_cents run = fig.opening;
    for (size_t i = 0; i < ne; i++) {
        put(&o, "<tr><td>");
        date_text(&o, e[i].date);
        put(&o, "</td><td>");
        if (e[i].ticket) {
            const wt_ticket *t = e[i].ticket;
            wt_cents v = posted_amount(db, t);
            run += v;
            put(&o, "%s %s: ", t->sale ? "Sale" : "Ticket", t->number);
            esc(&o, t->description);
            put(&o, "</td><td class=\"n\">");
            money(&o, db, v);
            put(&o, "</td><td></td>");
        } else {
            const wt_payment *p = e[i].payment;
            run -= p->amount;
            put(&o, "Payment, ");
            esc(&o, p->method);
            put(&o, " (ticket %s)</td><td></td><td class=\"n\">", p->ticket);
            money(&o, db, p->amount);
            put(&o, "</td>");
        }
        put(&o, "<td class=\"n\">");
        money(&o, db, run);
        put(&o, "</td></tr>\n");
    }
    if (ne == 0)
        put(&o, "<tr><td></td><td class=\"muted\">No activity this month</td><td></td><td></td>"
                "<td></td></tr>\n");
    put(&o, "</table>\n<table class=\"totals\">\n");
    totals_row(&o, db, "Balance owed", fig.closing, true);
    put(&o, "</table>\n");

    /* what is unpaid now, ticket by ticket */
    bool any = false;
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (!wt_ticket_on_account(t) || !wt_account_eq(wt_ticket_account(t), a))
            continue;
        wt_cents due = wt_db_ticket_due(db, t);
        if (due == 0)
            continue;
        if (!any) {
            put(&o, "<h2>Unpaid tickets today</h2><table><tr><th>Ticket</th><th>Completed</th>"
                    "<th>Description</th><th class=\"n\">Due</th></tr>\n");
            any = true;
        }
        put(&o, "<tr><td>%s</td><td>", t->number);
        date_text(&o, t->closed_on);
        put(&o, "</td><td>");
        esc(&o, t->description);
        put(&o, "</td><td class=\"n\">");
        money(&o, db, due);
        put(&o, "</td></tr>\n");
    }
    if (any)
        put(&o, "</table>\n");
    put(&o, "<footer>Please quote your account number with your payment.</footer>\n");
    page_end(&o);
    free(e);
    return finish(&o, WT_OK);
}

/* ----------------------------------------------------------- quotations */

wt_status wt_quote_write(const wt_db *db, const wt_quote *q, const char *path)
{
    const wt_ticket *t = &q->t;
    const wt_customer *c = NULL;
    for (size_t i = 0; i < db->ncustomers; i++)
        if (db->customers[i].number == t->customer_no)
            c = &db->customers[i];
    out o = {wt_fopen(path, "wb"), false, db->settings.date_order};
    if (!o.fp)
        return WT_ERR_IO;
    page_start(&o, db, "QUOTATION");
    put(&o, "<table class=\"totals\" style=\"margin:0 0 1em 0\"><tr><td>Date</td><td>");
    date_text(&o, t->received);
    put(&o, "</td></tr><tr><td>Quotation no.</td><td>%s</td></tr>", t->number);
    if (wt_date_is_set(q->valid_until)) {
        put(&o, "<tr><td>Valid until</td><td>");
        date_text(&o, q->valid_until);
        put(&o, "</td></tr>");
    }
    put(&o, "</table>\n");
    address_block(&o, c, "Quotation for");

    put(&o, "<h2>");
    esc(&o, t->description);
    put(&o, "</h2>\n<div class=\"muted\">");
    bool any = false;
    if (t->manufacturer[0] || t->model[0]) {
        esc(&o, t->manufacturer);
        put(&o, " ");
        esc(&o, t->model);
        any = true;
    }
    if (t->serial[0]) {
        put(&o, any ? " &middot; " : "");
        esc(&o, db->settings.serial_label);
        put(&o, ": ");
        esc(&o, t->serial);
        any = true;
    }
    put(&o, "</div>\n");
    if (t->work_required[0]) {
        put(&o, "<p style=\"white-space:pre-line\">");
        esc(&o, t->work_required);
        put(&o, "</p>\n");
    }

    bool untaxed = charge_table(&o, db, t);
    wt_totals tot = wt_ticket_totals(t, db->settings.tax_rate_bp);
    put(&o, "<table class=\"totals\">\n");
    totals_row(&o, db, "Subtotal", tot.subtotal, false);
    if (db->settings.tax_rate_bp) {
        char rate[24], label[48];
        wt_format_fixed2(db->settings.tax_rate_bp, rate);
        snprintf(label, sizeof label, "Tax at %s%%", rate);
        totals_row(&o, db, label, tot.tax, false);
    }
    if (tot.discount)
        totals_row(&o, db, "Discount", -tot.discount, false);
    totals_row(&o, db, "Total", tot.total, true);
    put(&o, "</table>\n");
    if (untaxed)
        put(&o, "<div class=\"muted\">* not taxed</div>\n");

    put(&o, "<footer>");
    if (wt_date_is_set(q->valid_until)) {
        put(&o, "This quotation is valid until ");
        date_text(&o, q->valid_until);
        put(&o, ". ");
    }
    put(&o, "Please quote the number %s to accept it. Thank you for your enquiry.</footer>\n",
        t->number);
    page_end(&o);
    return finish(&o, WT_OK);
}

/* --------------------------------------------------------- stock orders */

wt_status wt_order_write(const wt_db *db, const wt_order *ord, const char *path)
{
    const wt_supplier *sup = NULL;
    for (size_t i = 0; i < db->nsuppliers; i++)
        if (db->suppliers[i].number == ord->supplier_no)
            sup = &db->suppliers[i];
    out o = {wt_fopen(path, "wb"), false, db->settings.date_order};
    if (!o.fp)
        return WT_ERR_IO;
    page_start(&o, db, "ORDER");
    put(&o, "<table class=\"totals\" style=\"margin:0 0 1em 0\"><tr><td>Date</td><td>");
    date_text(&o, ord->created);
    put(&o, "</td></tr><tr><td>Order no.</td><td>%s</td></tr></table>\n", ord->number);
    address_block(&o, sup, "To");

    put(&o, "<table>\n<tr><th>Your code</th><th>Description</th><th class=\"n\">Qty</th>"
            "<th class=\"n\">Unit cost</th><th class=\"n\">Amount</th></tr>\n");
    for (size_t i = 0; i < ord->nlines; i++) {
        const wt_order_line *l = &ord->lines[i];
        put(&o, "<tr><td>");
        esc(&o, l->supplier_code);
        put(&o, "</td><td>");
        esc(&o, l->description);
        put(&o, "</td><td class=\"n\">%lld</td><td class=\"n\">", (long long)l->qty);
        money(&o, db, l->cost);
        put(&o, "</td><td class=\"n\">");
        money(&o, db, l->qty * l->cost);
        put(&o, "</td></tr>\n");
    }
    put(&o, "</table>\n<table class=\"totals\">\n");
    totals_row(&o, db, "Total", wt_order_total(ord), true);
    put(&o, "</table>\n");
    if (ord->notes[0]) {
        put(&o, "<p style=\"white-space:pre-line\">");
        esc(&o, ord->notes);
        put(&o, "</p>\n");
    }
    put(&o, "<footer>Please quote order number %s on the delivery note and invoice.</footer>\n",
        ord->number);
    page_end(&o);
    return finish(&o, WT_OK);
}

/* ------------------------------------------------------------ worksheet */

typedef struct {
    int start, end;
    const wt_period *p; /* NULL: a break */
    const char *text;
} sheet_row;

static int sheet_cmp(const void *a, const void *b)
{
    const sheet_row *x = a, *y = b;
    return (x->start > y->start) - (x->start < y->start);
}

static void time_text(out *o, int m)
{
    if (m >= WT_DAY_MINUTES)
        put(o, "24:00");
    else
        put(o, "%02d:%02d", m / 60, m % 60);
}

wt_status wt_worksheet_write(const wt_db *db, uint32_t employee, wt_date date, bool details,
                             const char *path)
{
    const wt_employee *e = NULL;
    for (size_t i = 0; i < db->nemployees; i++)
        if (db->employees[i].number == employee)
            e = &db->employees[i];
    if (!e)
        return WT_ERR_NOT_FOUND;
    size_t cap = db->nperiods + db->nbreaks + 1, n = 0;
    sheet_row *rows = calloc(cap, sizeof *rows);
    if (!rows)
        return WT_ERR_NOMEM;
    for (size_t i = 0; i < db->nperiods; i++) {
        const wt_period *p = &db->periods[i];
        if (p->employee == employee && wt_date_compare(p->date, date) == 0)
            rows[n++] = (sheet_row){p->start, p->end, p, NULL};
    }
    for (size_t i = 0; i < db->nbreaks; i++) {
        const wt_break *b = &db->breaks[i];
        if ((b->employee == 0 || b->employee == employee) &&
            (!wt_date_is_set(b->date) || wt_date_compare(b->date, date) == 0))
            rows[n++] = (sheet_row){b->start, b->end, NULL,
                                    b->description[0] ? b->description : "Break"};
    }
    qsort(rows, n, sizeof *rows, sheet_cmp);

    out o = {wt_fopen(path, "wb"), false, db->settings.date_order};
    if (!o.fp) {
        free(rows);
        return WT_ERR_IO;
    }
    page_start(&o, db, "WORKSHEET");
    put(&o, "<table class=\"totals\" style=\"margin:0 0 1em 0\"><tr><td>Employee</td><td>");
    esc(&o, e->name);
    put(&o, "</td></tr><tr><td>Date</td><td>%s ", wt_weekday_name(wt_date_weekday(date)));
    date_text(&o, date);
    put(&o, "</td></tr></table>\n");
    char why[160];
    if (wt_db_unavailable(db, employee, date, 0, 1, UINT32_MAX, why) && !n) {
        put(&o, "<p>");
        esc(&o, why);
        put(&o, "</p>\n");
    }
    put(&o, "<table>\n<tr><th>Time</th><th>Ticket</th><th>Customer</th><th>Equipment</th>"
            "<th>Work</th><th>Done</th></tr>\n");
    for (size_t i = 0; i < n; i++) {
        put(&o, "<tr><td>");
        time_text(&o, rows[i].start);
        put(&o, "&ndash;");
        time_text(&o, rows[i].end);
        put(&o, "</td>");
        if (!rows[i].p) {
            put(&o, "<td colspan=\"5\"><i>");
            esc(&o, rows[i].text);
            put(&o, "</i></td></tr>\n");
            continue;
        }
        const wt_period *p = rows[i].p;
        const wt_ticket *t = p->ticket_no[0] ? find_ticket(db, p->ticket_no) : NULL;
        const wt_customer *c = NULL;
        for (size_t k = 0; t && k < db->ncustomers; k++)
            if (db->customers[k].number == t->customer_no)
                c = &db->customers[k];
        put(&o, "<td>");
        esc(&o, p->ticket_no);
        put(&o, "</td><td>");
        if (c) {
            esc(&o, c->name);
            if (c->phone[0] || c->mobile[0]) {
                put(&o, "<br>");
                esc(&o, c->phone[0] ? c->phone : c->mobile);
            }
        }
        put(&o, "</td><td>");
        if (t) {
            esc(&o, t->manufacturer);
            put(&o, " ");
            esc(&o, t->model);
            if (t->serial[0]) {
                put(&o, "<br>");
                esc(&o, t->serial);
            }
        }
        put(&o, "</td><td style=\"white-space:pre-line\">");
        if (t)
            esc(&o, t->description);
        if (p->notes[0]) {
            put(&o, t ? "<br>" : "");
            esc(&o, p->notes);
        }
        if (details && t) {
            if (t->work_required[0]) {
                put(&o, "<br><b>Work required:</b> ");
                esc(&o, t->work_required);
            }
            if (t->notes[0]) {
                put(&o, "<br><b>Notes:</b> ");
                esc(&o, t->notes);
            }
        }
        put(&o, "</td><td>&#9744;</td></tr>\n");
    }
    if (!n)
        put(&o, "<tr><td colspan=\"6\">No work booked.</td></tr>\n");
    put(&o, "</table>\n");
    page_end(&o);
    free(rows);
    return finish(&o, WT_OK);
}

/* ------------------------------------------------------- service contract */

wt_status wt_contract_write(const wt_db *db, const wt_contract *c, const char *path)
{
    const wt_customer *cu = NULL;
    for (size_t i = 0; i < db->ncustomers; i++)
        if (db->customers[i].number == c->customer_no)
            cu = &db->customers[i];
    out o = {wt_fopen(path, "wb"), false, db->settings.date_order};
    if (!o.fp)
        return WT_ERR_IO;
    page_start(&o, db, "SERVICE CONTRACT");
    put(&o, "<table class=\"totals\" style=\"margin:0 0 1em 0\"><tr><td>Contract no.</td>"
            "<td>%s</td></tr><tr><td>Date</td><td>",
        c->number);
    date_text(&o, wt_date_is_set(c->created) ? c->created : c->start);
    put(&o, "</td></tr></table>\n");
    address_block(&o, cu, "Customer");
    put(&o, "<table>\n<tr><th>Contract</th><th>From</th><th>To</th>"
            "<th class=\"n\">Labour discount</th><th class=\"n\">Parts discount</th></tr>\n<tr><td>");
    esc(&o, c->description);
    put(&o, "</td><td>");
    date_text(&o, c->start);
    put(&o, "</td><td>");
    date_text(&o, c->end);
    char lab[24], parts[24];
    wt_format_fixed2(c->labour_bp, lab);
    wt_format_fixed2(c->parts_bp, parts);
    put(&o, "</td><td class=\"n\">%s%%</td><td class=\"n\">%s%%</td></tr>\n</table>\n", lab, parts);
    put(&o, "<table class=\"totals\">\n");
    totals_row(&o, db, "Contract fee", c->fee, false);
    totals_row(&o, db, "Paid", wt_db_contract_paid(db, c), false);
    totals_row(&o, db, "Balance due", wt_db_contract_due(db, c), true);
    put(&o, "</table>\n");
    if (c->cancelled) {
        put(&o, "<p><b>Cancelled from ");
        date_text(&o, c->cancelled_on);
        put(&o, ".</b></p>\n");
    }
    if (c->notes[0]) {
        put(&o, "<p style=\"white-space:pre-line\">");
        esc(&o, c->notes);
        put(&o, "</p>\n");
    }
    if (db->settings.contract_text[0]) {
        put(&o, "<p style=\"white-space:pre-line;font-size:90%%\">");
        esc(&o, db->settings.contract_text);
        put(&o, "</p>\n");
    }
    put(&o, "<p style=\"margin-top:3em\">Signed for the customer: ______________________"
            "&nbsp;&nbsp;&nbsp; Date: ____________</p>\n");
    page_end(&o);
    return finish(&o, WT_OK);
}

wt_status wt_layby_write(const wt_db *db, const wt_layby *l, const char *path)
{
    const wt_customer *cu = NULL;
    for (size_t i = 0; i < db->ncustomers; i++)
        if (db->customers[i].number == l->customer_no)
            cu = &db->customers[i];
    out o = {wt_fopen(path, "wb"), false, db->settings.date_order};
    if (!o.fp)
        return WT_ERR_IO;
    page_start(&o, db, "LAY-BY STATEMENT");
    put(&o, "<table class=\"totals\" style=\"margin:0 0 1em 0\"><tr><td>Lay-by no.</td>"
            "<td>%s</td></tr><tr><td>Started</td><td>",
        l->number);
    date_text(&o, l->created);
    put(&o, "</td></tr><tr><td>Statement date</td><td>");
    date_text(&o, wt_date_today());
    put(&o, "</td></tr></table>\n");
    address_block(&o, cu, "Customer");
    put(&o, "<table>\n<tr><th>Item</th><th>Stock no.</th><th>Serial no.</th>"
            "<th class=\"n\">Price</th></tr>\n<tr><td>");
    esc(&o, l->description);
    put(&o, "</td><td>");
    esc(&o, l->stock_no);
    put(&o, "</td><td>");
    esc(&o, l->serial);
    put(&o, "</td><td class=\"n\">");
    money(&o, db, l->price);
    put(&o, "</td></tr>\n</table>\n");
    put(&o, "<table>\n<tr><th>Payment date</th><th>Method</th><th class=\"n\">Amount</th></tr>\n");
    bool any = false;
    for (size_t i = 0; i < db->nlayby_payments; i++) {
        const wt_layby_payment *p = &db->layby_payments[i];
        if (p->cancelled || strcmp(p->layby, l->number) != 0)
            continue;
        any = true;
        put(&o, "<tr><td>");
        date_text(&o, p->date);
        put(&o, "</td><td>");
        esc(&o, p->method);
        put(&o, "</td><td class=\"n\">");
        money(&o, db, p->amount);
        put(&o, "</td></tr>\n");
    }
    if (!any)
        put(&o, "<tr><td colspan=\"3\">No payments yet.</td></tr>\n");
    put(&o, "</table>\n<table class=\"totals\">\n");
    totals_row(&o, db, "Price", l->price, false);
    totals_row(&o, db, "Paid", wt_db_layby_paid(db, l), false);
    totals_row(&o, db, "Balance due", wt_db_layby_due(db, l), true);
    put(&o, "</table>\n");
    if (l->released) {
        put(&o, "<p><b>Paid in full. Item released on ");
        date_text(&o, l->released_on);
        put(&o, ".</b></p>\n");
    } else if (l->cancelled) {
        put(&o, "<p><b>Lay-by cancelled on ");
        date_text(&o, l->cancelled_on);
        put(&o, ".</b></p>\n");
    } else {
        put(&o, "<p>The item is kept for you and released when it is paid for in full.</p>\n");
    }
    page_end(&o);
    return finish(&o, WT_OK);
}

/* --------------------------------------------------------------- reports */

wt_status wt_report_write_html(const wt_db *db, const wt_report *r, const char *path)
{
    out o = {wt_fopen(path, "wb"), false, db->settings.date_order};
    if (!o.fp)
        return WT_ERR_IO;
    page_start(&o, db, "REPORT");
    /* reports can be wide: use the page's full width, and smaller type */
    put(&o, "<style>body{max-width:none;font-size:10pt}td,th{padding:.2em .5em}"
            ".total td{border-top:2px solid #333;border-bottom:none;font-weight:bold}"
            "tbody tr:nth-child(even){background:#f4f4f4}"
            "@media print{tbody tr:nth-child(even){background:none}}</style>\n");
    put(&o, "<h2 style=\"font-size:15pt;margin-top:0\">");
    esc(&o, r->title);
    put(&o, "</h2>\n");
    if (r->subtitle[0]) {
        put(&o, "<p class=\"muted\" style=\"margin-top:0\">");
        esc(&o, r->subtitle);
        put(&o, "</p>\n");
    }
    put(&o, "<table>\n<thead><tr>");
    for (size_t c = 0; c < r->ncols; c++) {
        put(&o, r->col_kind[c] == WT_COL_NUMBER ? "<th class=\"n\">" : "<th>");
        esc(&o, r->col_name[c]);
        put(&o, "</th>");
    }
    put(&o, "</tr></thead>\n<tbody>\n");
    for (size_t row = 0; row <= r->nrows; row++) {
        bool tot = row == r->nrows;
        if (tot) {
            if (!r->total || !r->nrows)
                break;
            put(&o, "</tbody>\n<tfoot><tr class=\"total\">");
        } else {
            put(&o, "<tr>");
        }
        for (size_t c = 0; c < r->ncols; c++) {
            const char *s = tot ? r->total[c] : wt_report_cell(r, row, c);
            put(&o, r->col_kind[c] == WT_COL_NUMBER ? "<td class=\"n\">" : "<td>");
            wt_date d;
            if (r->col_kind[c] == WT_COL_DATE && s[0] && wt_date_parse(s, &d) == WT_OK)
                date_text(&o, d);
            else
                esc(&o, s);
            put(&o, "</td>");
        }
        put(&o, tot ? "</tr></tfoot>\n" : "</tr>\n");
    }
    if (!r->total || !r->nrows)
        put(&o, "</tbody>\n");
    put(&o, "</table>\n");
    if (!r->nrows)
        put(&o, "<p class=\"muted\">Nothing to report.</p>\n");
    if (r->note[0]) {
        put(&o, "<p class=\"muted\">");
        esc(&o, r->note);
        put(&o, "</p>\n");
    }
    put(&o, "<footer>Printed ");
    date_text(&o, wt_date_today());
    put(&o, " &middot; amounts in ");
    esc(&o, db->settings.currency);
    put(&o, "</footer>\n");
    page_end(&o);
    return finish(&o, WT_OK);
}
