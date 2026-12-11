/* Bookr web - work tickets: the list, booking in, the ticket page with its
 * charges, closing, booking slips and telling the customer. */
#include "web.h"

#include "money.h"
#include "receipt.h"
#include "smtp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const k_statuses[] = {"In progress", "Waiting for parts",
                                         "Waiting for approval", "Work complete",
                                         "Ready for collection"};

static const char *customer_name(const wt_db *db, uint32_t no)
{
    if (no == WT_WALK_IN)
        return "Walk-in customer";
    for (size_t i = 0; i < db->ncustomers; i++)
        if (db->customers[i].number == no)
            return db->customers[i].name;
    return "?";
}

static const char *row_class(const wt_ticket *t)
{
    return t->closed ? "" : t->completed ? "done" : "pending";
}

/* ---------------------------------------------------------------- list */

typedef struct {
    web_req *r;
    const wt_db *db;
    const char *show;
    size_t shown;
} list_ctx;

static bool wanted(const wt_ticket *t, const char *show)
{
    if (strcmp(show, "all") == 0)
        return true;
    if (strcmp(show, "sales") == 0)
        return t->sale;
    if (t->sale)
        return false;
    if (strcmp(show, "pending") == 0)
        return !t->closed && !t->completed;
    if (strcmp(show, "done") == 0)
        return !t->closed && t->completed;
    if (strcmp(show, "closed") == 0)
        return t->closed;
    return !t->closed; /* open */
}

static void ticket_row(const wt_ticket *t, void *vctx)
{
    list_ctx *cx = vctx;
    if (!wanted(t, cx->show))
        return;
    web_req *r = cx->r;
    wt_totals tot = wt_ticket_totals(t, cx->db->settings.tax_rate_bp);
    out(r, "<tr class=\"%s\"><td><a href=\"/ticket?n=%s\">%s</a>%s</td><td>%s</td><td>%s</td>"
           "<td>%s</td><td>%s %s</td><td>%s</td><td class=\"n\">%s</td></tr>",
        row_class(t), U(t->number), E(t->number), t->priority ? " !" : "", D(t->received),
        E(customer_name(cx->db, t->customer_no)), E(t->description), E(t->manufacturer),
        E(t->model), E(t->closed ? "Closed" : t->status), M(tot.total));
    cx->shown++;
}

void route_tickets(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    const char *q = PV(r, "q", "");
    const char *show = PV(r, "show", q[0] ? "all" : "open");
    char no[WT_TICKET_NO_LEN + 1];
    if (q[0] && wt_ticket_normalize_no(q, no) == WT_OK && wt_db_ticket(&db, no)) {
        wt_db_close(&db);
        redirect(r, "/ticket?n=%s", U(no));
        return;
    }
    page_begin(r, &db, "Tickets");
    out(r, "<h1>Tickets</h1><form class=\"bar\" method=\"get\" action=\"/tickets\">"
           "<select name=\"show\" onchange=\"this.form.submit()\">");
    static const char *const shows[][2] = {{"open", "Open tickets"},
                                           {"pending", "Pending"},
                                           {"done", "Completed, waiting for collection"},
                                           {"closed", "Closed"},
                                           {"sales", "Counter sales"},
                                           {"all", "All tickets"}};
    for (size_t i = 0; i < WT_ARRAY_LEN(shows); i++)
        out(r, "<option value=\"%s\"%s>%s</option>", shows[i][0],
            strcmp(show, shows[i][0]) == 0 ? " selected" : "", shows[i][1]);
    out(r, "</select> <input name=\"q\" value=\"%s\" size=\"30\" placeholder=\"Number, "
           "description, make or customer\"%s> <button type=\"submit\">Find</button> "
           "<a class=\"btn\" href=\"/ticket/new\">New ticket</a>"
           "<span class=\"key pending\">Pending</span><span class=\"key done\">Completed</span>"
           "<span class=\"key\">Closed</span></form>",
        E(q), P(r, "find") ? " autofocus" : "");
    out(r, "<table class=\"list\"><tr><th>Ticket</th><th>Received</th><th>Customer</th>"
           "<th>Description</th><th>Equipment</th><th>Status</th><th class=\"n\">Total</th></tr>");
    list_ctx cx = {r, &db, show, 0};
    if (q[0]) {
        wt_db_find_tickets(&db, q, ticket_row, &cx);
    } else {
        for (size_t i = db.ntickets; i-- > 0;) /* newest first */
            ticket_row(&db.tickets[i], &cx);
    }
    out(r, "</table><p class=\"muted\">%zu ticket%s</p>", cx.shown, cx.shown == 1 ? "" : "s");
    page_end(r);
    wt_db_close(&db);
}

/* ------------------------------------------------------------- charges */

static const char *kind_name(wt_charge_kind k)
{
    switch (k) {
    case WT_CHARGE_LABOUR_HOURLY: return "Labour";
    case WT_CHARGE_LABOUR_FLAT: return "Labour (fixed)";
    case WT_CHARGE_STOCK: return "Parts";
    case WT_CHARGE_PERCENT: return "Percent";
    }
    return "";
}

void charges_table(web_req *r, const wt_db *db, const wt_ticket *t, const char *action,
                   bool editable)
{
    out(r, "<table class=\"list\"><tr><th>#</th><th>Type</th><th>Description</th>"
           "<th class=\"n\">Qty / time</th><th class=\"n\">Each</th><th class=\"n\">Discount</th>"
           "<th class=\"n\">Amount</th><th></th></tr>");
    for (size_t i = 0; i < t->ncharges; i++) {
        const wt_charge *c = &t->charges[i];
        char qty[32] = "", each[32] = "", disc[32] = "";
        if (c->kind == WT_CHARGE_LABOUR_HOURLY) {
            char mm[24];
            wt_minutes_format((long)c->quantity, mm);
            snprintf(qty, sizeof qty, "%s", mm);
            snprintf(each, sizeof each, "%s/h", M(c->unit));
        } else if (c->kind == WT_CHARGE_PERCENT) {
            snprintf(qty, sizeof qty, "%s%%", M(c->quantity));
        } else {
            snprintf(qty, sizeof qty, "%lld", (long long)c->quantity);
            snprintf(each, sizeof each, "%s", M(c->unit));
        }
        if (c->discount_bp)
            snprintf(disc, sizeof disc, "%s%%", M(c->discount_bp));
        out(r, "<tr><td>%zu</td><td>%s</td><td>%s%s%s%s%s</td><td class=\"n\">%s</td>"
               "<td class=\"n\">%s</td><td class=\"n\">%s</td><td class=\"n\">%s</td><td>",
            i + 1, kind_name(c->kind), E(c->description),
            c->stock_no[0] ? F(" <span class=\"muted small\">%s</span>", E(c->stock_no)) : "",
            c->employee[0] ? F(" <span class=\"muted small\">by %s</span>", E(c->employee))
                           : "",
            c->taxable ? "" : " <span class=\"muted small\">(no tax)</span>",
            c->kind == WT_CHARGE_PERCENT && c->percent_incl_stock
                ? " <span class=\"muted small\">(of labour and parts)</span>"
                : "",
            qty, each, disc, M(wt_ticket_line_amount(t, i)));
        if (editable)
            button_form(r, F("%s&do=uncharge&line=%zu", action, i), "Remove",
                        "Remove this line?", "plain");
        out(r, "</td></tr>");
    }
    if (!t->ncharges)
        out(r, "<tr><td colspan=\"8\" class=\"muted\">No charges yet.</td></tr>");
    wt_totals tot = wt_ticket_totals(t, db->settings.tax_rate_bp);
    out(r, "<tr><td colspan=\"6\" class=\"n\">Subtotal</td><td class=\"n\">%s</td><td></td></tr>",
        M(tot.subtotal));
    if (tot.tax)
        out(r, "<tr><td colspan=\"6\" class=\"n\">Tax</td><td class=\"n\">%s</td><td></td></tr>",
            M(tot.tax));
    if (tot.discount)
        out(r, "<tr><td colspan=\"6\" class=\"n\">Discount</td><td class=\"n\">-%s</td><td></td>"
               "</tr>",
            M(tot.discount));
    out(r, "<tr class=\"tot\"><td colspan=\"6\" class=\"n\">Total</td><td class=\"n\">%s</td>"
           "<td></td></tr>",
        MC(r, tot.total, db));
    if (tot.deposit)
        out(r, "<tr><td colspan=\"6\" class=\"n\">Deposit</td><td class=\"n\">-%s</td><td></td>"
               "</tr><tr class=\"tot\"><td colspan=\"6\" class=\"n\">Balance</td>"
               "<td class=\"n\">%s</td><td></td></tr>",
            M(tot.deposit), MC(r, tot.balance, db));
    out(r, "</table>");
}

static int cmp_stock(const void *a, const void *b)
{
    const wt_stock_item *x = *(const wt_stock_item *const *)a,
                        *y = *(const wt_stock_item *const *)b;
    return wt_strcasecmp(x->description, y->description);
}

static void stock_options(web_req *r, const wt_db *db)
{
    const wt_stock_item **list = malloc((db->nstock + 1) * sizeof *list);
    if (!list)
        return;
    for (size_t i = 0; i < db->nstock; i++)
        list[i] = &db->stock[i];
    qsort(list, db->nstock, sizeof *list, cmp_stock);
    f_select_begin(r, "Stock item", "stock_no");
    for (size_t i = 0; i < db->nstock; i++) {
        const wt_stock_item *s = list[i];
        f_option(r, s->number,
                 F("%s (%s) - %s, %lld in stock", s->description, s->number,
                   s->price == WT_PRICE_FLEXIBLE ? "price at sale" : M(s->price),
                   (long long)s->quantity),
                 false);
    }
    f_select_end(r);
    free(list);
}

void charges_forms(web_req *r, const wt_db *db, const char *action)
{
    const char *kind = (r->err && P(r, "kind")) ? P(r, "kind") : "";
    char rate[24];
    wt_format_fixed2(db->settings.labour_rate, rate);
    out(r, "<h2>Add a charge</h2>");

    form_begin(r, action);
    f_hidden(r, "do", "charge");
    f_hidden(r, "kind", "labour");
    out(r, "<b>Labour by time</b><br>");
    f_text(r, "Time (1:30 or 90 minutes)", strcmp(kind, "labour") ? "x_time" : "time", "", 10,
           "required");
    f_text(r, "Rate per hour", "rate", rate, 12, NULL);
    f_text(r, "Description", "desc", "Labour", 60, NULL);
    f_text(r, "Employee", "employee", "", 30, "list=\"emps\"");
    out(r, "<datalist id=\"emps\">");
    for (size_t i = 0; i < db->nemployees; i++)
        out(r, "<option value=\"%s\">", E(db->employees[i].name));
    out(r, "</datalist>");
    f_check(r, "No tax", "notax", false);
    form_end(r, "Add labour");

    form_begin(r, action);
    f_hidden(r, "do", "charge");
    f_hidden(r, "kind", "flat");
    out(r, "<b>Labour at a fixed price</b><br>");
    f_text(r, "Description", "desc", "", 60, "required");
    f_text(r, "Amount", "amount", "", 12, "required");
    f_check(r, "No tax", "notax", false);
    form_end(r, "Add fixed labour");

    if (db->nstock) {
        form_begin(r, action);
        f_hidden(r, "do", "charge");
        f_hidden(r, "kind", "stock");
        out(r, "<b>A stock item</b><br>");
        stock_options(r, db);
        f_text(r, "Quantity", "qty", "1", 6, NULL);
        f_text(r, "Price each (blank = its price)", "price", "", 12, NULL);
        f_text(r, "Discount %", "discount", "", 6, NULL);
        form_end(r, "Add stock");
    }

    form_begin(r, action);
    f_hidden(r, "do", "charge");
    f_hidden(r, "kind", "part");
    out(r, "<b>A part not kept in stock</b><br>");
    f_text(r, "Description", "desc", "", 60, "required");
    f_text(r, "Quantity", "qty", "1", 6, NULL);
    f_text(r, "Price each", "price", "", 12, "required");
    f_text(r, "Part number", "partno", "", 14, NULL);
    f_text(r, "Discount %", "discount", "", 6, NULL);
    f_check(r, "No tax", "notax", false);
    form_end(r, "Add part");

    form_begin(r, action);
    f_hidden(r, "do", "charge");
    f_hidden(r, "kind", "percent");
    out(r, "<b>A percentage charge</b><br>");
    f_text(r, "Description", "desc", "", 60, "required");
    f_text(r, "Percent", "pct", "", 8, "required");
    f_check(r, "Of labour and parts (not labour only)", "withstock", false);
    f_check(r, "No tax", "notax", false);
    form_end(r, "Add percentage");
}

/* "1:30", "90", "1.5h" */
static bool parse_labour_time(const char *s, int64_t *minutes)
{
    char buf[24];
    WT_SET(buf, s ? s : "");
    char *t = wt_trim(buf);
    if (!*t)
        return false;
    char *colon = strchr(t, ':');
    char *end;
    if (colon) {
        *colon = '\0';
        long h = strtol(t, &end, 10);
        if (*end)
            return false;
        long m = strtol(colon + 1, &end, 10);
        if (*end || h < 0 || m < 0 || m > 59)
            return false;
        *minutes = h * 60 + m;
    } else if (t[strlen(t) - 1] == 'h' || t[strlen(t) - 1] == 'H') {
        t[strlen(t) - 1] = '\0';
        int64_t v;
        if (wt_parse_fixed2(t, &v) != WT_OK)
            return false;
        *minutes = (v * 60 + 50) / 100;
    } else {
        long m = strtol(t, &end, 10);
        if (*end)
            return false;
        *minutes = m;
    }
    return *minutes > 0 && *minutes <= 60 * 24 * 31;
}

static bool parse_pct(web_req *r, const char *what, const char *s, int64_t *bp)
{
    if (!s || !*s) {
        *bp = 0;
        return true;
    }
    if (!parse_money(r, what, s, bp, true))
        return false;
    if (*bp < 0 || *bp > 10000) {
        r->err = "A discount is a percentage from 0 to 100.";
        return false;
    }
    return true;
}

bool charges_apply(web_req *r, wt_db *db, wt_ticket *t, wt_quote *q)
{
    const char *kind = PV(r, "kind", "");
    wt_charge c = {0};
    c.taxable = !PB(r, "notax");
    int64_t v;
    if (strcmp(kind, "labour") == 0) {
        c.kind = WT_CHARGE_LABOUR_HOURLY;
        if (!parse_labour_time(P(r, "time"), &c.quantity)) {
            r->err = "Give the time worked, like 1:30 or 90 (minutes).";
            return false;
        }
        c.unit = db->settings.labour_rate;
        if (P(r, "rate") && *P(r, "rate") && !parse_money(r, "The rate", P(r, "rate"), &c.unit, true))
            return false;
        if (!SETF(r, "The description", c.description, PV(r, "desc", "")) ||
            !SETF(r, "The employee", c.employee, PV(r, "employee", "")))
            return false;
        if (!c.description[0])
            WT_SET(c.description, "Labour");
    } else if (strcmp(kind, "flat") == 0) {
        c.kind = WT_CHARGE_LABOUR_FLAT;
        c.quantity = 1;
        if (!parse_money(r, "The amount", P(r, "amount"), &c.unit, true) ||
            !SETF(r, "The description", c.description, PV(r, "desc", "")))
            return false;
        if (!c.description[0]) {
            r->err = "Give a description.";
            return false;
        }
        if (wt_is_blank(t->description))
            WT_SET(t->description, c.description);
    } else if (strcmp(kind, "stock") == 0) {
        const char *no = PV(r, "stock_no", "");
        wt_stock_item *s = wt_db_stock(db, no);
        int64_t qty, disc;
        wt_cents price = -1;
        if (!s) {
            r->err = "Choose a stock item.";
            return false;
        }
        if (!parse_int(r, "The quantity", PV(r, "qty", "1"), &qty, 1, 100000) ||
            !parse_pct(r, "The discount", P(r, "discount"), &disc))
            return false;
        if (P(r, "price") && *P(r, "price") && !parse_money(r, "The price", P(r, "price"), &price, true))
            return false;
        if (price < 0 && s->price == WT_PRICE_FLEXIBLE &&
            !(db->settings.repairs_at_cost && !t->sale && !q)) {
            r->err = "That item has no set price: give the price.";
            return false;
        }
        wt_status st = q ? wt_db_quote_stock(db, q, s->number, qty, price, disc)
                         : wt_db_charge_stock(db, t, s->number, qty, price, disc);
        if (st != WT_OK) {
            r->err = F("Adding the stock failed: %s.", status_text(st));
            return false;
        }
        s = wt_db_stock(db, no);
        if (!q && s && s->quantity < 0)
            r->ok = F("Added. %s is now oversold: %lld in stock.", s->description,
                      (long long)s->quantity);
        return true;
    } else if (strcmp(kind, "part") == 0) {
        c.kind = WT_CHARGE_STOCK;
        if (!parse_int(r, "The quantity", PV(r, "qty", "1"), &v, 1, 100000) ||
            !parse_money(r, "The price", P(r, "price"), &c.unit, true) ||
            !parse_pct(r, "The discount", P(r, "discount"), &c.discount_bp) ||
            !SETF(r, "The description", c.description, PV(r, "desc", "")) ||
            !SETF(r, "The part number", c.stock_no, PV(r, "partno", "")))
            return false;
        c.quantity = v;
        if (!c.description[0]) {
            r->err = "Give a description.";
            return false;
        }
    } else if (strcmp(kind, "percent") == 0) {
        c.kind = WT_CHARGE_PERCENT;
        if (!parse_money(r, "The percentage", P(r, "pct"), &c.quantity, true) ||
            !SETF(r, "The description", c.description, PV(r, "desc", "")))
            return false;
        if (c.quantity <= 0) {
            r->err = "The percentage must be above 0.";
            return false;
        }
        if (!c.description[0]) {
            r->err = "Give a description.";
            return false;
        }
        c.percent_incl_stock = PB(r, "withstock");
    } else {
        r->err = "Choose what to add.";
        return false;
    }
    wt_db_apply_contract(db, t, &c);
    wt_status st = wt_ticket_add_charge(t, &c);
    if (st != WT_OK) {
        r->err = F("Adding the charge failed: %s.", status_text(st));
        return false;
    }
    return true;
}

/* ------------------------------------------------------- printing slips */

/* Print the booking slip on the receipt printer; a message for the page. */
static const char *print_slip(const wt_db *db, const wt_ticket *t)
{
    if (!db->settings.receipt_printer[0])
        return "No receipt printer is set up (Setup > Settings).";
    wt_buf b = {0};
    wt_status st = wt_receipt_ticket(db, t, WT_RECEIPT_ESCPOS, &b);
    if (st == WT_OK)
        st = wt_print_raw(db->settings.receipt_printer, F("Ticket %s", t->number), b.data,
                          b.len);
    wt_buf_free(&b);
    return st == WT_OK ? F("The booking slip was sent to %s.", db->settings.receipt_printer)
                       : F("The slip didn't print on %s: %s.", db->settings.receipt_printer,
                           status_text(st));
}

void route_slip(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    wt_ticket *t = wt_db_ticket(&db, PV(r, "n", ""));
    if (!t) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no ticket %s.", PV(r, "n", ""));
        return;
    }
    if (r->post) {
        const char *msg = print_slip(&db, t);
        char no[WT_TICKET_NO_LEN + 1];
        WT_SET(no, t->number);
        wt_db_close(&db);
        redirect(r, "/ticket?n=%s&msg=%s", U(no), U(msg));
        return;
    }
    wt_buf b = {0};
    wt_receipt_ticket(&db, t, WT_RECEIPT_TEXT, &b);
    wt_buf_putc(&b, '\0');
    page_begin(r, &db, F("Slip for ticket %s", t->number));
    out(r, "<h1>Booking slip, ticket %s</h1><div class=\"bar\"><a class=\"btn plain\" "
           "href=\"/ticket?n=%s\">Back to the ticket</a> <button onclick=\"window.print()\">"
           "Print from this browser</button></div><pre class=\"slip\">%s</pre>",
        E(t->number), U(t->number), E(b.data ? b.data : ""));
    wt_buf_free(&b);
    page_end(r);
    wt_db_close(&db);
}

/* ---------------------------------------------------------- new ticket */

static bool new_customer_from_form(web_req *r, wt_db *db, uint32_t *number)
{
    wt_customer c = {0};
    if (!SETF(r, "The customer's name", c.name, PV(r, "c_name", "")) ||
        !SETF(r, "The contact number", c.phone, PV(r, "c_phone", "")) ||
        !SETF(r, "The email address", c.email, PV(r, "c_email", "")))
        return false;
    if (!c.name[0]) {
        r->err = "Choose a customer, or give the new customer's name.";
        return false;
    }
    wt_status st = wt_db_add_customer(db, &c);
    if (st != WT_OK) {
        r->err = F("The customer couldn't be added: %s.", status_text(st));
        return false;
    }
    *number = c.number;
    return true;
}

static bool ticket_fields(web_req *r, wt_ticket *t)
{
    if (!SETF(r, "The description", t->description, PV(r, "desc", "")) ||
        !SETF(r, "The manufacturer", t->manufacturer, PV(r, "make", "")) ||
        !SETF(r, "The model", t->model, PV(r, "model", "")) ||
        !SETF(r, "The serial number", t->serial, PV(r, "serial", "")) ||
        !SETF(r, "The password", t->device_password, PV(r, "passcode", "")) ||
        !SETF(r, "The status", t->status, PV(r, "status", "")) ||
        !SETF(r, "The work required", t->work_required, PV(r, "work", "")) ||
        !SETF(r, "The notes", t->notes, PV(r, "notes", "")) ||
        !SETF(r, "The deposit method", t->deposit_method, PV(r, "depmethod", "")) ||
        !parse_money(r, "The estimated cost", P(r, "estimate"), &t->estimate, false) ||
        !parse_money(r, "The deposit", P(r, "deposit"), &t->deposit, false) ||
        !parse_date(r, "The collect-on date", P(r, "collect"), &t->collect_date, false) ||
        !parse_time(r, "The collect-on time", P(r, "collecttime"), &t->collect_time, false))
        return false;
    if (!t->description[0]) {
        r->err = "The brief description of the work is needed.";
        return false;
    }
    if (!wt_date_is_set(t->collect_date))
        t->collect_time = -1;
    if (t->deposit && !t->deposit_method[0])
        WT_SET(t->deposit_method, "Cash");
    t->priority = PB(r, "priority");
    return true;
}

static void status_field(web_req *r, const char *val)
{
    f_text(r, "Status", "status", val, 20, "list=\"statuses\"");
    out(r, "<datalist id=\"statuses\">");
    for (size_t i = 0; i < WT_ARRAY_LEN(k_statuses); i++)
        out(r, "<option value=\"%s\">", k_statuses[i]);
    out(r, "</datalist>");
}

static void equipment_fields(web_req *r, const wt_ticket *t)
{
    f_text(r, "Brief description of the work", "desc", t->description, 40, "required");
    f_text(r, "Manufacturer", "make", t->manufacturer, 30, NULL);
    f_text(r, "Model", "model", t->model, 30, NULL);
    out(r, "<br>");
    f_text(r, "Serial number", "serial", t->serial, 20, NULL);
    f_text(r, "Password", "passcode", t->device_password, 40, NULL);
    status_field(r, t->status);
    out(r, "<br>");
    f_area(r, "Work required", "work", t->work_required, WT_LONG_TEXT - 1);
    f_area(r, "Notes", "notes", t->notes, WT_LONG_TEXT - 1);
    f_text(r, "Estimated cost", "estimate", t->estimate ? M(t->estimate) : "", 12, NULL);
    f_text(r, "Deposit", "deposit", t->deposit ? M(t->deposit) : "", 12, NULL);
    f_text(r, "Deposit paid by", "depmethod", t->deposit_method, 20, NULL);
    f_text(r, "Collect on", "collect", D(t->collect_date), 10, "type=\"date\"");
    f_text(r, "at", "collecttime", T(t->collect_time), 5, "type=\"time\"");
    out(r, "<br>");
    f_check(r, "Priority", "priority", t->priority);
}

void route_ticket_new(web_req *r)
{
    wt_db db;
    if (r->post) {
        if (!db_write(r, &db))
            return;
        wt_ticket t;
        wt_ticket_init(&t);
        t.received = wt_date_today();
        WT_SET(t.status, "In progress");
        const char *cust = PV(r, "customer", "new");
        bool ok = true;
        if (strcmp(cust, "new") == 0) {
            ok = ticket_fields(r, &t) && new_customer_from_form(r, &db, &t.customer_no);
        } else if (!parse_uint(cust, &t.customer_no) || !wt_db_customer(&db, t.customer_no)) {
            r->err = "Choose a customer.";
            ok = false;
        } else {
            ok = ticket_fields(r, &t);
        }
        wt_status st = WT_OK;
        if (ok && (st = wt_db_add_ticket(&db, &t)) != WT_OK) {
            r->err = F("The ticket couldn't be created: %s.", status_text(st));
            ok = false;
        }
        if (!ok) {
            wt_ticket_free(&t);
            wt_db_close(&db);
            r->post = false; /* show the form again, with what was typed */
            route_ticket_new(r);
            return;
        }
        char no[WT_TICKET_NO_LEN + 1];
        WT_SET(no, t.number);
        bool print = strcmp(PV(r, "do", ""), "print") == 0 || db.settings.receipt_auto;
        if (!db_commit(r, &db))
            return;
        const char *msg = F("Created ticket %s.", no);
        if (print && db_read(r, &db)) {
            const wt_ticket *saved = wt_db_ticket(&db, no);
            if (saved)
                msg = F("Created ticket %s. %s", no, print_slip(&db, saved));
            wt_db_close(&db);
        }
        redirect(r, "/ticket?n=%s&msg=%s", U(no), U(msg));
        return;
    }
    if (!db_read(r, &db))
        return;
    page_begin(r, &db, "New ticket");
    out(r, "<h1>New ticket</h1>");
    form_begin(r, "/ticket/new");
    uint32_t pre = 0;
    parse_uint(P(r, "customer"), &pre);
    if (r->err)
        pre = 0;
    out(r, "<h2>Customer</h2>");
    customer_select(r, &db, "customer", pre, false, true);
    out(r, "<br><span class=\"muted small\">or a new customer:</span><br>");
    f_text(r, "Name", "c_name", "", 60, NULL);
    f_text(r, "Contact number", "c_phone", "", 24, NULL);
    f_text(r, "Email", "c_email", "", 80, "type=\"email\"");
    out(r, "<h2>The work</h2>");
    wt_ticket blank;
    wt_ticket_init(&blank);
    WT_SET(blank.status, "In progress");
    equipment_fields(r, &blank);
    out(r, "<div><button type=\"submit\" name=\"do\" value=\"create\">Create ticket</button> "
           "<button type=\"submit\" name=\"do\" value=\"print\">Create and print slip</button>"
           "</div></form>");
    page_end(r);
    wt_db_close(&db);
}

/* --------------------------------------------------------- ticket page */

static void ticket_page(web_req *r, wt_db *db, wt_ticket *t)
{
    const char *action = F("/ticket?n=%s", U(t->number));
    page_begin(r, db, F("Ticket %s", t->number));
    const wt_customer *c = wt_db_customer(db, t->customer_no);
    out(r, "<h1>%s %s%s</h1>", t->sale ? "Sale" : "Ticket", E(t->number),
        t->closed ? " <span class=\"muted\">(closed)</span>"
                  : t->completed ? " <span class=\"muted\">(work complete)</span>" : "");
    out(r, "<div class=\"bar\">");
    if (!t->sale) {
        button_form(r, F("/slip?n=%s", U(t->number)), "Print slip", NULL, NULL);
        out(r, "<a class=\"btn plain\" href=\"/slip?n=%s\">View slip</a> ", U(t->number));
        out(r, "<a class=\"btn plain\" href=\"/notify?n=%s\">Tell the customer</a> ",
            U(t->number));
    }
    out(r, "<a class=\"btn plain\" href=\"/invoice?t=%s\" target=\"_blank\">Invoice</a> ",
        U(t->number));
    button_form(r, F("%s&do=delete", action), "Delete",
                "Delete this ticket? Its charges, notices, time clock entries and scheduled work "
                "go with it, and any stock it used goes back into stock. This can't be undone.",
                "danger");
    out(r, "</div>");

    out(r, "<p>Customer: ");
    if (c)
        out(r, "<a href=\"/customer?n=%u\">%s</a> %s %s", (unsigned)c->number, E(c->name),
            E(c->phone[0] ? c->phone : c->mobile),
            c->email[0] ? F("&middot; <a href=\"mailto:%s\">%s</a>", E(c->email), E(c->email))
                        : "");
    else
        out(r, "%s", E(customer_name(db, t->customer_no)));
    out(r, "<br>Booked in %s %s", D(t->received), T(t->received_time));
    const wt_contract *k = wt_db_contract_for(db, t->customer_no, t->received);
    if (k)
        out(r, " &middot; covered by service contract <a href=\"/contract?n=%s\">%s</a>",
            U(k->number), E(k->number));
    out(r, "</p>");

    bool editable = !t->closed;
    if (!t->sale) {
        form_begin(r, action);
        f_hidden(r, "do", "save");
        if (editable)
            equipment_fields(r, t);
        else
            equipment_fields(r, t);
        f_check(r, "Work complete", "completed", t->completed);
        f_check(r, "Collected", "collected", t->collected);
        form_end(r, editable ? "Save" : "Save changes");
    }

    out(r, "<h2>Charges</h2>");
    charges_table(r, db, t, action, editable);
    if (editable)
        charges_forms(r, db, action);

    out(r, "<h2>%s</h2>", t->closed ? "Closed" : "Close the ticket");
    if (t->closed) {
        wt_totals tot = wt_ticket_totals(t, db->settings.tax_rate_bp);
        out(r, "<p>Closed %s: %s %s.", D(t->closed_on), MC(r, tot.balance, db),
            wt_ticket_on_account(t) ? "posted to account" : F("paid by %s", E(t->payment_method)));
        if (wt_ticket_on_account(t))
            out(r, " %s still due on it.", MC(r, wt_db_ticket_due(db, t), db));
        out(r, "</p>");
        button_form(r, F("%s&do=reopen", action), "Reopen", "Reopen this ticket?", "plain");
    } else {
        form_begin(r, action);
        f_hidden(r, "do", "close");
        method_select(r, "method", "Cash", true);
        f_select_begin(r, "Bill to (posted to account)", "holder");
        f_option(r, "0", "The customer's own account", true);
        for (size_t i = 0; i < db->nholders; i++)
            f_option(r, F("%u", (unsigned)db->holders[i].number), db->holders[i].name, false);
        f_select_end(r);
        f_text(r, "Discount", "discount", "", 12, NULL);
        form_end(r, "Close ticket");
    }

    /* what was sent to the customer */
    size_t shown = 0;
    for (size_t i = 0; i < db->nnotes; i++) {
        const wt_notification *n = &db->notes[i];
        if (strcmp(n->ticket_no, t->number) != 0)
            continue;
        if (!shown++)
            out(r, "<h2>Customer told</h2><table class=\"list\"><tr><th>When</th><th>What</th>"
                   "<th>How</th></tr>");
        out(r, "<tr><td>%s %s</td><td>%s</td><td>%s</td></tr>", D(n->date), T(n->time),
            wt_note_kind_label(n->kind), wt_note_method_label(n->method));
    }
    if (shown)
        out(r, "</table>");
    page_end(r);
}

void route_ticket(web_req *r)
{
    wt_db db;
    const char *n = PV(r, "n", "");
    if (!r->post) {
        if (!db_read(r, &db))
            return;
        wt_ticket *t = wt_db_ticket(&db, n);
        if (!t) {
            wt_db_close(&db);
            web_error_page(r, 404, "There is no ticket %s.", n);
            return;
        }
        ticket_page(r, &db, t);
        wt_db_close(&db);
        return;
    }
    if (!db_write(r, &db))
        return;
    wt_ticket *t = wt_db_ticket(&db, n);
    if (!t) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no ticket %s.", n);
        return;
    }
    char no[WT_TICKET_NO_LEN + 1];
    WT_SET(no, t->number);
    const char *what = PV(r, "do", "");
    const char *msg = NULL;
    bool ok = true;
    wt_status st;

    if (strcmp(what, "save") == 0) {
        wt_ticket f;
        wt_ticket_init(&f);
        if (!ticket_fields(r, &f)) {
            ok = false;
        } else {
            bool completed = PB(r, "completed");
            if (completed && !t->completed)
                WT_SET(f.status, "Work complete");
            else if (!completed && t->completed && strcmp(f.status, "Work complete") == 0)
                WT_SET(f.status, "In progress");
            memcpy(t->description, f.description, sizeof t->description);
            memcpy(t->manufacturer, f.manufacturer, sizeof t->manufacturer);
            memcpy(t->model, f.model, sizeof t->model);
            memcpy(t->serial, f.serial, sizeof t->serial);
            memcpy(t->device_password, f.device_password, sizeof t->device_password);
            memcpy(t->status, f.status, sizeof t->status);
            memcpy(t->work_required, f.work_required, sizeof t->work_required);
            memcpy(t->notes, f.notes, sizeof t->notes);
            memcpy(t->deposit_method, f.deposit_method, sizeof t->deposit_method);
            t->deposit = f.deposit;
            t->estimate = f.estimate;
            t->priority = f.priority;
            t->collect_date = f.collect_date;
            t->collect_time = f.collect_time;
            t->completed = completed;
            t->collected = PB(r, "collected");
            msg = "Saved.";
        }
        wt_ticket_free(&f);
    } else if (strcmp(what, "charge") == 0) {
        if (t->closed) {
            r->err = "The ticket is closed: reopen it to change its charges.";
            ok = false;
        } else {
            ok = charges_apply(r, &db, t, NULL);
            msg = r->ok ? r->ok : "Added.";
        }
    } else if (strcmp(what, "uncharge") == 0) {
        int64_t line;
        if (!parse_int(r, "The line", P(r, "line"), &line, 0, 100000) ||
            (st = wt_db_remove_charge(&db, t, (size_t)line)) != WT_OK) {
            r->err = r->err ? r->err : "That line couldn't be removed.";
            ok = false;
        } else {
            msg = "Removed the line.";
        }
    } else if (strcmp(what, "close") == 0) {
        const char *method = PV(r, "method", "Cash");
        wt_cents disc = 0;
        uint32_t holder = 0;
        parse_uint(P(r, "holder"), &holder);
        if (!wt_is_account_method(method))
            holder = 0;
        if (!parse_money(r, "The discount", P(r, "discount"), &disc, false)) {
            ok = false;
        } else if ((st = wt_db_close_ticket(&db, t, method, disc, holder, wt_date_today())) !=
                   WT_OK) {
            r->err = st == WT_ERR_INVALID && t->customer_no == WT_WALK_IN
                         ? "A walk-in sale can only be posted to an account holder."
                         : F("The ticket couldn't be closed: %s.", status_text(st));
            ok = false;
        } else {
            if (!t->collected) {
                t->collected = true;
                t->collect_date = wt_date_today();
                t->collect_time = -1;
            }
            msg = "Closed.";
        }
    } else if (strcmp(what, "reopen") == 0) {
        if (wt_db_reopen_ticket(&db, t) != WT_OK) {
            r->err = "Account payments have been taken for this ticket: cancel them first "
                     "(Accounts).";
            ok = false;
        } else {
            msg = "Reopened.";
        }
    } else if (strcmp(what, "delete") == 0) {
        if (!need_setup(r, &db, WT_AREA_REMOVE))
            return;
        size_t back = 0;
        st = wt_db_remove_ticket(&db, no, &back);
        if (st == WT_ERR_CONFLICT) {
            r->err = "This ticket has an account payment against it. Cancel the payment first "
                     "(Accounts).";
            ok = false;
        } else if (st != WT_OK) {
            r->err = F("The ticket couldn't be deleted: %s.", status_text(st));
            ok = false;
        } else {
            if (!db_commit(r, &db))
                return;
            redirect(r, "/tickets?msg=%s",
                     U(back ? F("Deleted ticket %s. %zu stock item%s went back into stock.", no,
                                back, back == 1 ? "" : "s")
                            : F("Deleted ticket %s.", no)));
            return;
        }
    } else {
        r->err = "Unknown action.";
        ok = false;
    }

    if (!ok) {
        /* show the page again with the message; nothing is saved */
        wt_db_close(&db);
        if (!db_read(r, &db))
            return;
        t = wt_db_ticket(&db, no);
        if (t)
            ticket_page(r, &db, t);
        wt_db_close(&db);
        return;
    }
    if (!db_commit(r, &db))
        return;
    redirect(r, "/ticket?n=%s&msg=%s", U(no), U(msg ? msg : "Saved."));
}

/* -------------------------------------------------- telling the customer */

void route_notify(web_req *r)
{
    wt_db db;
    const char *n = PV(r, "n", "");
    wt_note_kind kind = WT_NOTE_READY;
    wt_note_kind_parse(PV(r, "kind", "ready"), &kind);
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    wt_ticket *t = wt_db_ticket(&db, n);
    const wt_customer *c = t ? wt_db_customer(&db, t->customer_no) : NULL;
    if (!t || !c) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no ticket %s with a customer.", n);
        return;
    }
    char no[WT_TICKET_NO_LEN + 1];
    WT_SET(no, t->number);
    char msg[1024];
    wt_db_note_message(&db, t->number, kind, msg, sizeof msg);
    const char *phone = c->phone[0] ? c->phone : c->mobile;
    char intl[24] = "";
    bool has_wa = wt_phone_international(phone, db.settings.notify_country, intl, sizeof intl);

    if (r->post) {
        wt_note_method by = WT_NOTE_EMAIL;
        wt_note_method_parse(PV(r, "by", "email"), &by);
        if (P(r, "message") && *P(r, "message"))
            WT_SET(msg, P(r, "message"));
        const char *done = NULL;
        if (by == WT_NOTE_EMAIL) {
            if (!c->email[0]) {
                r->err = "The customer has no email address.";
            } else {
                char subject[400], pw[256], err[600] = "";
                wt_note_fields f = {c->name, t->number, t->description, t->status, "",
                                    db.settings.shop_name, db.settings.shop_phone};
                wt_note_fill(db.settings.notify_subject, &f, subject, sizeof subject);
                wt_smtp_password_load(pw, sizeof pw);
                wt_smtp_account a = {db.settings.smtp_host, db.settings.smtp_port,
                                     (wt_smtp_security)db.settings.smtp_security,
                                     db.settings.smtp_user, pw, db.settings.smtp_from,
                                     db.settings.shop_name};
                wt_status st = wt_smtp_send(&a, c->email, subject, msg, err, sizeof err);
                memset(pw, 0, sizeof pw);
                if (st != WT_OK)
                    r->err = F("The email wasn't sent: %s", err[0] ? err : status_text(st));
                else
                    done = F("Emailed %s.", c->email);
            }
        } else {
            done = F("Noted: %s.", wt_note_method_label(by));
        }
        if (done && wt_db_log_notification(&db, no, kind, by) == WT_OK && db_commit(r, &db)) {
            if (by == WT_NOTE_WHATSAPP && has_wa) {
                char enc[3200];
                wt_url_encode(msg, enc, sizeof enc);
                redirect(r, "https://wa.me/%s?text=%s", intl, enc);
            } else {
                redirect(r, "/ticket?n=%s&msg=%s", U(no), U(done));
            }
            return;
        }
        if (done) /* commit failed: the page is already shown */
            return;
        wt_db_close(&db);
        if (!db_read(r, &db))
            return;
        t = wt_db_ticket(&db, no);
        c = t ? wt_db_customer(&db, t->customer_no) : NULL;
        if (!t || !c) {
            wt_db_close(&db);
            return;
        }
    }

    page_begin(r, &db, F("Tell the customer, ticket %s", no));
    out(r, "<h1>Tell %s about ticket %s</h1>", E(c->name), E(no));
    out(r, "<form class=\"bar\" method=\"get\" action=\"/notify\"><input type=\"hidden\" "
           "name=\"n\" value=\"%s\"><select name=\"kind\" onchange=\"this.form.submit()\">"
           "<option value=\"ready\"%s>Ready to collect</option><option value=\"update\"%s>"
           "Repair update</option></select> <noscript><button>Change</button></noscript></form>",
        E(no), kind == WT_NOTE_READY ? " selected" : "", kind == WT_NOTE_UPDATE ? " selected" : "");
    form_begin(r, F("/notify?n=%s&kind=%s", U(no), wt_note_kind_key(kind)));
    f_area(r, "Message", "message", msg, 1000);
    out(r, "<p class=\"small muted\">Email: %s &middot; Phone: %s</p><div>",
        c->email[0] ? E(c->email) : "none", phone[0] ? E(phone) : "none");
    if (c->email[0])
        out(r, "<button type=\"submit\" name=\"by\" value=\"email\">Send email</button> ");
    if (has_wa)
        out(r, "<button type=\"submit\" name=\"by\" value=\"whatsapp\">WhatsApp</button> ");
    out(r, "<button type=\"submit\" name=\"by\" value=\"text\" class=\"plain\">Sent as a text"
           "</button> <button type=\"submit\" name=\"by\" value=\"phoned\" class=\"plain\">"
           "Phoned them</button></div></form>");
    out(r, "<p><a href=\"/ticket?n=%s\">Back to the ticket</a></p>", U(no));
    page_end(r);
    wt_db_close(&db);
}
