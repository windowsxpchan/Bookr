/* Bookr - reports: the table model, CSV and text output, and the
 * catalogue of reports. */
#include "report.h"

#include "fsutil.h"
#include "strutil.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* =============================================================== tables */

static char *dup_str(const char *s)
{
    size_t n = strlen(s ? s : "") + 1;
    char *d = malloc(n);
    if (d)
        memcpy(d, s ? s : "", n);
    return d;
}

wt_status wt_report_init(wt_report *r, const char *title, const char *columns)
{
    memset(r, 0, sizeof *r);
    WT_SET(r->title, title);
    const char *p = columns;
    while (*p) {
        if (r->ncols == WT_REPORT_MAXCOLS)
            return WT_ERR_INVALID;
        wt_col_kind k = WT_COL_TEXT;
        if (*p == '#') {
            k = WT_COL_NUMBER;
            p++;
        } else if (*p == '@') {
            k = WT_COL_DATE;
            p++;
        }
        const char *bar = strchr(p, '|');
        size_t len = bar ? (size_t)(bar - p) : strlen(p);
        if (len >= sizeof r->col_name[0])
            len = sizeof r->col_name[0] - 1;
        memcpy(r->col_name[r->ncols], p, len);
        r->col_name[r->ncols][len] = '\0';
        r->col_kind[r->ncols++] = k;
        p = bar ? bar + 1 : p + len;
    }
    return r->ncols ? WT_OK : WT_ERR_INVALID;
}

void wt_report_free(wt_report *r)
{
    for (size_t i = 0; i < r->nrows * r->ncols; i++)
        free(r->cells[i]);
    free(r->cells);
    if (r->total) {
        for (size_t i = 0; i < r->ncols; i++)
            free(r->total[i]);
        free(r->total);
    }
    r->cells = r->total = NULL;
    r->nrows = r->caprows = 0;
}

wt_status wt_report_add_row(wt_report *r, const char *const *cells)
{
    if (r->nrows == r->caprows) {
        size_t cap = r->caprows ? r->caprows * 2 : 32;
        char **grown = realloc(r->cells, cap * r->ncols * sizeof *grown);
        if (!grown)
            return WT_ERR_NOMEM;
        r->cells = grown;
        r->caprows = cap;
    }
    char **row = r->cells + r->nrows * r->ncols;
    for (size_t i = 0; i < r->ncols; i++) {
        if (!(row[i] = dup_str(cells[i]))) {
            while (i--)
                free(row[i]);
            return WT_ERR_NOMEM;
        }
    }
    r->nrows++;
    return WT_OK;
}

wt_status wt_report_set_total(wt_report *r, const char *const *cells)
{
    char **t = calloc(r->ncols, sizeof *t);
    if (!t)
        return WT_ERR_NOMEM;
    for (size_t i = 0; i < r->ncols; i++) {
        if (!(t[i] = dup_str(cells[i]))) {
            while (i--)
                free(t[i]);
            free(t);
            return WT_ERR_NOMEM;
        }
    }
    if (r->total) {
        for (size_t i = 0; i < r->ncols; i++)
            free(r->total[i]);
        free(r->total);
    }
    r->total = t;
    return WT_OK;
}

const char *wt_report_cell(const wt_report *r, size_t row, size_t col)
{
    return row < r->nrows && col < r->ncols ? r->cells[row * r->ncols + col] : "";
}

static void csv_cell(FILE *fp, const char *s)
{
    if (!strpbrk(s, ",\"\n\r")) {
        fputs(s, fp);
        return;
    }
    fputc('"', fp);
    for (; *s; s++) {
        if (*s == '"')
            fputc('"', fp);
        fputc(*s, fp);
    }
    fputc('"', fp);
}

static void csv_row(FILE *fp, size_t n, char *const *cells)
{
    for (size_t i = 0; i < n; i++) {
        if (i)
            fputc(',', fp);
        csv_cell(fp, cells[i]);
    }
    fputs("\r\n", fp);
}

wt_status wt_report_write_csv(const wt_report *r, const char *path)
{
    wt_atomic_file af;
    wt_status st = wt_atomic_open(&af, path);
    if (st != WT_OK)
        return st;
    FILE *fp = af.fp;
    fputs("\xEF\xBB\xBF", fp);
    char *names[WT_REPORT_MAXCOLS];
    for (size_t i = 0; i < r->ncols; i++)
        names[i] = (char *)r->col_name[i];
    csv_row(fp, r->ncols, names);
    for (size_t row = 0; row < r->nrows; row++)
        csv_row(fp, r->ncols, r->cells + row * r->ncols);
    if (r->total)
        csv_row(fp, r->ncols, r->total);
    if (ferror(fp)) {
        wt_atomic_abort(&af);
        return WT_ERR_IO;
    }
    return wt_atomic_commit(&af);
}

/* Characters, not bytes, so accented names line up. */
static size_t text_width(const char *s)
{
    size_t n = 0;
    for (; *s; s++)
        if (((unsigned char)*s & 0xC0) != 0x80)
            n++;
    return n;
}

static void text_cell(FILE *fp, const char *s, size_t width, bool right, size_t cap)
{
    size_t w = text_width(s);
    if (w > cap) { /* cut long text at a character boundary */
        size_t chars = 0, i = 0;
        for (; s[i]; i++) {
            if (((unsigned char)s[i] & 0xC0) != 0x80 && chars++ == cap)
                break;
        }
        fprintf(fp, "%.*s", (int)i, s);
        w = cap;
        s = "";
    }
    if (right)
        for (size_t i = w; i < width; i++)
            fputc(' ', fp);
    fputs(s, fp);
    if (!right)
        for (size_t i = w; i < width; i++)
            fputc(' ', fp);
}

void wt_report_print_text(const wt_report *r, FILE *fp)
{
    enum { CAP = 32 };
    size_t width[WT_REPORT_MAXCOLS];
    for (size_t c = 0; c < r->ncols; c++) {
        width[c] = text_width(r->col_name[c]);
        for (size_t row = 0; row < r->nrows; row++) {
            size_t w = text_width(wt_report_cell(r, row, c));
            if (w > width[c])
                width[c] = w;
        }
        if (r->total && text_width(r->total[c]) > width[c])
            width[c] = text_width(r->total[c]);
        if (width[c] > CAP)
            width[c] = CAP;
    }
    fprintf(fp, "%s\n", r->title);
    if (r->subtitle[0])
        fprintf(fp, "%s\n", r->subtitle);
    fputc('\n', fp);
    for (size_t c = 0; c < r->ncols; c++) {
        if (c)
            fputs("  ", fp);
        text_cell(fp, r->col_name[c], width[c], r->col_kind[c] == WT_COL_NUMBER, CAP);
    }
    fputc('\n', fp);
    for (size_t row = 0; row <= r->nrows; row++) {
        bool tot = row == r->nrows;
        if (tot && (!r->total || !r->nrows))
            break;
        if (tot) {
            for (size_t c = 0; c < r->ncols; c++) {
                if (c)
                    fputs("  ", fp);
                for (size_t i = 0; i < width[c]; i++)
                    fputc('-', fp);
            }
            fputc('\n', fp);
        }
        for (size_t c = 0; c < r->ncols; c++) {
            if (c)
                fputs("  ", fp);
            text_cell(fp, tot ? r->total[c] : wt_report_cell(r, row, c), width[c],
                      r->col_kind[c] == WT_COL_NUMBER, CAP);
        }
        fputc('\n', fp);
    }
    if (!r->nrows)
        fputs("(nothing to report)\n", fp);
    if (r->note[0])
        fprintf(fp, "\n%s\n", r->note);
}

/* ============================================================== helpers */

typedef struct {
    char s[WT_REPORT_MAXCOLS][128];
    const char *p[WT_REPORT_MAXCOLS];
} row_buf;

static void row_clear(row_buf *b)
{
    for (size_t i = 0; i < WT_REPORT_MAXCOLS; i++) {
        b->s[i][0] = '\0';
        b->p[i] = b->s[i];
    }
}

static void cell(row_buf *b, size_t i, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b->s[i], sizeof b->s[i], fmt, ap);
    va_end(ap);
}

static void cell_text(row_buf *b, size_t i, const char *s)
{
    snprintf(b->s[i], sizeof b->s[i], "%s", s ? s : "");
}

static void cell_money(row_buf *b, size_t i, wt_cents v)
{
    char m[24];
    wt_format_fixed2(v < 0 ? -v : v, m);
    snprintf(b->s[i], sizeof b->s[i], "%s%s", v < 0 ? "-" : "", m);
}

static void cell_date(row_buf *b, size_t i, wt_date d)
{
    if (wt_date_is_set(d)) {
        char t[11];
        wt_date_format(d, t);
        cell_text(b, i, t);
    } else {
        b->s[i][0] = '\0';
    }
}

static void cell_hours(row_buf *b, size_t i, int64_t minutes)
{
    cell(b, i, "%lld.%02lld", (long long)(minutes / 60), (long long)(minutes % 60 * 100 / 60));
}

static wt_status add(wt_report *r, row_buf *b)
{
    return wt_report_add_row(r, b->p);
}

static wt_status set_total(wt_report *r, row_buf *b)
{
    return wt_report_set_total(r, b->p);
}

static bool in_period(const wt_report_args *a, wt_date d)
{
    if (!wt_date_is_set(d))
        return !wt_date_is_set(a->from) && !wt_date_is_set(a->to);
    if (wt_date_is_set(a->from) && wt_date_compare(d, a->from) < 0)
        return false;
    if (wt_date_is_set(a->to) && wt_date_compare(d, a->to) > 0)
        return false;
    return true;
}

static const char *cust_name(const wt_db *db, uint32_t no)
{
    if (no == WT_WALK_IN)
        return "Walk-in";
    for (size_t i = 0; i < db->ncustomers; i++)
        if (db->customers[i].number == no)
            return db->customers[i].name;
    return "?";
}

static const wt_customer *cust(const wt_db *db, uint32_t no)
{
    for (size_t i = 0; i < db->ncustomers; i++)
        if (db->customers[i].number == no)
            return &db->customers[i];
    return NULL;
}

static wt_totals totals(const wt_db *db, const wt_ticket *t)
{
    wt_totals x = wt_ticket_totals(t, db->settings.tax_rate_bp);
    x.discount = t->discount;
    return x;
}

/* Days from 1970-01-01, for the differences between dates. */
static long day_number(wt_date d)
{
    long y = d.year, m = d.month;
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d.day - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

/* Sort rows by an index array; each report sorts its own pointers. */
typedef int (*cmp_fn)(const void *, const void *);

static int ticket_by_number(const void *a, const void *b)
{
    return strcmp((*(const wt_ticket *const *)a)->number, (*(const wt_ticket *const *)b)->number);
}

/* Tickets matching keep(), sorted by cmp (NULL: file order). Caller frees. */
static const wt_ticket **pick_tickets(const wt_db *db, const wt_report_args *a,
                                      bool (*keep)(const wt_db *, const wt_report_args *,
                                                   const wt_ticket *),
                                      cmp_fn cmp, size_t *n)
{
    const wt_ticket **list = malloc((db->ntickets ? db->ntickets : 1) * sizeof *list);
    *n = 0;
    if (!list)
        return NULL;
    for (size_t i = 0; i < db->ntickets; i++)
        if (keep(db, a, &db->tickets[i]))
            list[(*n)++] = &db->tickets[i];
    if (cmp && *n > 1)
        qsort(list, *n, sizeof *list, cmp);
    return list;
}

/* ============================================================ accounts */

typedef struct {
    wt_date date;
    const char *kind;
    char ref[16];
    const char *who;
    const char *method;
    wt_cents amount;
} receipt;

static int receipt_cmp(const void *a, const void *b)
{
    const receipt *x = a, *y = b;
    int c = wt_date_compare(x->date, y->date);
    if (!c)
        c = strcmp(x->ref, y->ref);
    return c ? c : strcmp(x->kind, y->kind); /* "Deposit" before the rest */
}

static int receipt_method_cmp(const void *a, const void *b)
{
    const receipt *x = a, *y = b;
    int c = strcmp(x->method, y->method);
    return c ? c : receipt_cmp(a, b);
}

static wt_status rpt_receipts(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    bool by_method = a->option == 1;
    wt_status st = by_method
                       ? wt_report_init(r, "Receipts by payment method", "Payment method|#Receipts|#Amount")
                       : wt_report_init(r, "Receipts",
                                        "@Date|Received for|Reference|Customer|Payment method|#Amount");
    if (st != WT_OK)
        return st;
    size_t cap = db->ntickets * 2 + db->npayments + db->ncontract_payments + 1, n = 0;
    receipt *list = calloc(cap, sizeof *list);
    if (!list)
        return WT_ERR_NOMEM;
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (t->deposit && in_period(a, t->received)) {
            receipt *x = &list[n++];
            x->date = t->received;
            x->kind = "Deposit";
            WT_SET(x->ref, t->number);
            x->who = cust_name(db, t->customer_no);
            x->method = t->deposit_method[0] ? t->deposit_method : "(not given)";
            x->amount = t->deposit;
        }
        if (t->closed && !wt_ticket_on_account(t) && in_period(a, t->closed_on)) {
            wt_totals x2 = totals(db, t);
            if (x2.balance) {
                receipt *x = &list[n++];
                x->date = t->closed_on;
                x->kind = t->sale ? "Sale" : "Ticket closed";
                WT_SET(x->ref, t->number);
                x->who = cust_name(db, t->customer_no);
                x->method = t->payment_method[0] ? t->payment_method : "(not given)";
                x->amount = x2.balance;
            }
        }
    }
    for (size_t i = 0; i < db->npayments; i++) {
        const wt_payment *p = &db->payments[i];
        if (p->cancelled || !in_period(a, p->date))
            continue;
        const wt_customer *rec = wt_db_account_record(db, p->account);
        receipt *x = &list[n++];
        x->date = p->date;
        x->kind = "Account payment";
        WT_SET(x->ref, p->ticket);
        x->who = rec ? rec->name : "?";
        x->method = p->method[0] ? p->method : "(not given)";
        x->amount = p->amount;
    }
    for (size_t i = 0; i < db->ncontract_payments; i++) {
        const wt_contract_payment *p = &db->contract_payments[i];
        if (p->cancelled || !in_period(a, p->date))
            continue;
        const wt_contract *k = NULL;
        for (size_t j = 0; j < db->ncontracts; j++)
            if (strcmp(db->contracts[j].number, p->contract) == 0)
                k = &db->contracts[j];
        receipt *x = &list[n++];
        x->date = p->date;
        x->kind = "Contract payment";
        WT_SET(x->ref, p->contract);
        x->who = k ? cust_name(db, k->customer_no) : "?";
        x->method = p->method[0] ? p->method : "(not given)";
        x->amount = p->amount;
    }
    qsort(list, n, sizeof *list, by_method ? receipt_method_cmp : receipt_cmp);
    row_buf b;
    wt_cents sum = 0;
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        sum += list[i].amount;
        row_clear(&b);
        if (by_method) {
            size_t j = i;
            wt_cents m = 0;
            while (j < n && strcmp(list[j].method, list[i].method) == 0)
                m += list[j++].amount;
            cell_text(&b, 0, list[i].method);
            cell(&b, 1, "%zu", j - i);
            cell_money(&b, 2, m);
            for (size_t k = i + 1; k < j; k++)
                sum += list[k].amount;
            i = j - 1;
        } else {
            cell_date(&b, 0, list[i].date);
            cell_text(&b, 1, list[i].kind);
            cell_text(&b, 2, list[i].ref);
            cell_text(&b, 3, list[i].who);
            cell_text(&b, 4, list[i].method);
            cell_money(&b, 5, list[i].amount);
        }
        st = add(r, &b);
    }
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        if (by_method)
            cell(&b, 1, "%zu", n);
        cell_money(&b, by_method ? 2 : 5, sum);
        st = set_total(r, &b);
    }
    free(list);
    return st;
}

static bool keep_closed_in_period(const wt_db *db, const wt_report_args *a, const wt_ticket *t)
{
    (void)db;
    return t->closed && in_period(a, t->closed_on);
}

static int ticket_by_closed(const void *a, const void *b)
{
    const wt_ticket *x = *(const wt_ticket *const *)a, *y = *(const wt_ticket *const *)b;
    int c = wt_date_compare(x->closed_on, y->closed_on);
    return c ? c : strcmp(x->number, y->number);
}

static wt_status rpt_revenue(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Revenue by date closed",
                                  "@Closed|Ticket|Customer|#Labour|#Stock|#Other|#Tax|#Discount|#Total");
    if (st != WT_OK)
        return st;
    size_t n;
    const wt_ticket **list = pick_tickets(db, a, keep_closed_in_period, ticket_by_closed, &n);
    if (!list)
        return WT_ERR_NOMEM;
    wt_totals sum = {0};
    row_buf b;
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        wt_totals x = totals(db, list[i]);
        sum.labour += x.labour;
        sum.stock += x.stock;
        sum.percent += x.percent;
        sum.tax += x.tax;
        sum.discount += x.discount;
        sum.total += x.total;
        row_clear(&b);
        cell_date(&b, 0, list[i]->closed_on);
        cell_text(&b, 1, list[i]->number);
        cell_text(&b, 2, cust_name(db, list[i]->customer_no));
        cell_money(&b, 3, x.labour);
        cell_money(&b, 4, x.stock);
        cell_money(&b, 5, x.percent);
        cell_money(&b, 6, x.tax);
        cell_money(&b, 7, x.discount);
        cell_money(&b, 8, x.total);
        st = add(r, &b);
    }
    free(list);
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell(&b, 2, "%zu tickets", n);
        cell_money(&b, 3, sum.labour);
        cell_money(&b, 4, sum.stock);
        cell_money(&b, 5, sum.percent);
        cell_money(&b, 6, sum.tax);
        cell_money(&b, 7, sum.discount);
        cell_money(&b, 8, sum.total);
        st = set_total(r, &b);
    }
    return st;
}

static bool keep_due(const wt_db *db, const wt_report_args *a, const wt_ticket *t)
{
    return wt_ticket_on_account(t) && in_period(a, t->closed_on) && wt_db_ticket_due(db, t) > 0;
}

static wt_status rpt_account_due(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Tickets requiring account payment",
                                  "@Closed|Ticket|Account|#Total|#Paid|#Due|#Days");
    if (st != WT_OK)
        return st;
    size_t n;
    const wt_ticket **list = pick_tickets(db, a, keep_due, ticket_by_closed, &n);
    if (!list)
        return WT_ERR_NOMEM;
    long today = day_number(wt_date_today());
    wt_cents due = 0;
    row_buf b;
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        const wt_ticket *t = list[i];
        const wt_customer *rec = wt_db_account_record(db, wt_ticket_account(t));
        wt_cents d = wt_db_ticket_due(db, t);
        due += d;
        row_clear(&b);
        cell_date(&b, 0, t->closed_on);
        cell_text(&b, 1, t->number);
        cell(&b, 2, "%s%s", rec ? rec->name : "?", t->account_holder ? " (holder)" : "");
        cell_money(&b, 3, totals(db, t).balance);
        cell_money(&b, 4, wt_db_ticket_paid(db, t->number));
        cell_money(&b, 5, d);
        cell(&b, 6, "%ld", today - day_number(t->closed_on));
        st = add(r, &b);
    }
    free(list);
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell_money(&b, 5, due);
        st = set_total(r, &b);
    }
    if (st == WT_OK)
        WT_SET(r->note, "Days: since the ticket was closed. Set the period's end date to list only "
                        "tickets closed before it (overdue).");
    return st;
}

static bool keep_deposit(const wt_db *db, const wt_report_args *a, const wt_ticket *t)
{
    (void)db;
    (void)a;
    return !t->closed && t->deposit > 0;
}

static wt_status rpt_deposits(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Deposits held on open tickets",
                                  "Ticket|@Received|Customer|Description|Payment method|#Deposit");
    if (st != WT_OK)
        return st;
    size_t n;
    const wt_ticket **list = pick_tickets(db, a, keep_deposit, ticket_by_number, &n);
    if (!list)
        return WT_ERR_NOMEM;
    wt_cents sum = 0;
    row_buf b;
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        const wt_ticket *t = list[i];
        sum += t->deposit;
        row_clear(&b);
        cell_text(&b, 0, t->number);
        cell_date(&b, 1, t->received);
        cell_text(&b, 2, cust_name(db, t->customer_no));
        cell_text(&b, 3, t->description);
        cell_text(&b, 4, t->deposit_method);
        cell_money(&b, 5, t->deposit);
        st = add(r, &b);
    }
    free(list);
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell_money(&b, 5, sum);
        st = set_total(r, &b);
    }
    return st;
}

static wt_status rpt_commission(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Revenue from employees (commission)",
                                  "Employee|#Tickets|#Hours|#Labour|#Commission %|#Commission");
    if (st != WT_OK)
        return st;
    row_buf b;
    wt_cents all_lab = 0, all_com = 0;
    for (size_t e = 0; st == WT_OK && e <= db->nemployees; e++) {
        /* the last pass is labour in no employee's name */
        const wt_employee *emp = e < db->nemployees ? &db->employees[e] : NULL;
        int64_t minutes = 0;
        wt_cents lab = 0;
        size_t tickets = 0;
        for (size_t i = 0; i < db->ntickets; i++) {
            const wt_ticket *t = &db->tickets[i];
            if (!keep_closed_in_period(db, a, t))
                continue;
            bool any = false;
            for (size_t k = 0; k < t->ncharges; k++) {
                const wt_charge *c = &t->charges[k];
                if (c->kind != WT_CHARGE_LABOUR_HOURLY && c->kind != WT_CHARGE_LABOUR_FLAT)
                    continue;
                bool mine = emp ? wt_strcasecmp(c->employee, emp->name) == 0
                                : !wt_db_employee_named(db, c->employee);
                if (!mine)
                    continue;
                any = true;
                lab += wt_charge_amount(c);
                if (c->kind == WT_CHARGE_LABOUR_HOURLY)
                    minutes += c->quantity;
            }
            tickets += any;
        }
        if (!emp && !lab)
            continue;
        wt_cents com = emp ? wt_apply_bp(lab, emp->commission_bp) : 0;
        all_lab += lab;
        all_com += com;
        row_clear(&b);
        cell_text(&b, 0, emp ? emp->name : "(no employee named)");
        cell(&b, 1, "%zu", tickets);
        cell_hours(&b, 2, minutes);
        cell_money(&b, 3, lab);
        if (emp) {
            char pct[24];
            wt_format_fixed2(emp->commission_bp, pct);
            cell_text(&b, 4, pct);
        }
        cell_money(&b, 5, com);
        st = add(r, &b);
    }
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell_money(&b, 3, all_lab);
        cell_money(&b, 5, all_com);
        st = set_total(r, &b);
    }
    if (st == WT_OK)
        WT_SET(r->note, "Labour lines on tickets closed in the period, by the employee named on "
                        "each line.");
    return st;
}

/* ============================================================ contracts */

static const wt_contract *contract_named(const wt_db *db, const char *no)
{
    for (size_t j = 0; j < db->ncontracts; j++)
        if (strcmp(db->contracts[j].number, no) == 0)
            return &db->contracts[j];
    return NULL;
}

static wt_status rpt_contract_payments(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Service contract payments",
                                  "@Date|Contract|Customer|Payment method|#Amount");
    if (st != WT_OK)
        return st;
    row_buf b;
    wt_cents sum = 0;
    for (size_t i = 0; st == WT_OK && i < db->ncontract_payments; i++) {
        const wt_contract_payment *p = &db->contract_payments[i];
        if (p->cancelled || !in_period(a, p->date))
            continue;
        const wt_contract *k = contract_named(db, p->contract);
        sum += p->amount;
        row_clear(&b);
        cell_date(&b, 0, p->date);
        cell_text(&b, 1, p->contract);
        cell_text(&b, 2, k ? cust_name(db, k->customer_no) : "?");
        cell_text(&b, 3, p->method);
        cell_money(&b, 4, p->amount);
        st = add(r, &b);
    }
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell_money(&b, 4, sum);
        st = set_total(r, &b);
    }
    return st;
}

static wt_status rpt_contracts(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Service contracts summary",
                                  "Contract|Customer|Description|@From|@To|State|#Fee|#Paid|#Due|#Cost");
    if (st != WT_OK)
        return st;
    row_buf b;
    wt_cents fee = 0, paid = 0, due = 0, cost = 0;
    wt_date today = wt_date_today();
    for (size_t i = 0; st == WT_OK && i < db->ncontracts; i++) {
        const wt_contract *k = &db->contracts[i];
        wt_contract_state s = wt_contract_state_on(k, today);
        if (a->option == 1 && s != WT_CONTRACT_ACTIVE && s != WT_CONTRACT_FUTURE)
            continue;
        wt_cents p = wt_db_contract_paid(db, k), d = wt_db_contract_due(db, k),
                 c = wt_db_contract_cost(db, k);
        fee += k->fee;
        paid += p;
        due += d;
        cost += c;
        row_clear(&b);
        cell_text(&b, 0, k->number);
        cell_text(&b, 1, cust_name(db, k->customer_no));
        cell_text(&b, 2, k->description);
        cell_date(&b, 3, k->start);
        cell_date(&b, 4, k->end);
        cell_text(&b, 5, wt_contract_state_name(s));
        cell_money(&b, 6, k->fee);
        cell_money(&b, 7, p);
        cell_money(&b, 8, d);
        cell_money(&b, 9, c);
        st = add(r, &b);
    }
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell_money(&b, 6, fee);
        cell_money(&b, 7, paid);
        cell_money(&b, 8, due);
        cell_money(&b, 9, cost);
        st = set_total(r, &b);
    }
    if (st == WT_OK)
        WT_SET(r->note, "Cost: the discount the customer has had through the contract on their "
                        "repairs.");
    return st;
}

/* ============================================================ customers */

static wt_status rpt_customers(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    (void)a;
    wt_status st = wt_report_init(r, "Customer list",
                                  "#Number|Name|Contact number|Email|#Tickets|@Last visit");
    if (st != WT_OK)
        return st;
    row_buf b;
    for (size_t i = 0; st == WT_OK && i < db->ncustomers; i++) {
        const wt_customer *c = &db->customers[i];
        size_t n = 0;
        wt_date last = {0, 0, 0};
        for (size_t k = 0; k < db->ntickets; k++) {
            if (db->tickets[k].customer_no != c->number)
                continue;
            n++;
            if (wt_date_compare(db->tickets[k].received, last) > 0)
                last = db->tickets[k].received;
        }
        row_clear(&b);
        cell(&b, 0, "%u", (unsigned)c->number);
        cell_text(&b, 1, c->name);
        cell_text(&b, 2, c->phone[0] ? c->phone : c->mobile);
        cell_text(&b, 3, c->email);
        cell(&b, 4, "%zu", n);
        cell_date(&b, 5, last);
        st = add(r, &b);
    }
    if (st == WT_OK) {
        row_clear(&b);
        cell(&b, 1, "%zu customers", db->ncustomers);
        st = set_total(r, &b);
    }
    return st;
}

typedef struct {
    uint32_t no;
    size_t tickets;
    wt_cents spent;
} activity;

static int activity_cmp(const void *a, const void *b)
{
    const activity *x = a, *y = b;
    if (x->spent != y->spent)
        return x->spent < y->spent ? 1 : -1;
    if (x->tickets != y->tickets)
        return x->tickets < y->tickets ? 1 : -1;
    return x->no < y->no ? -1 : x->no > y->no;
}

static wt_status rpt_top_customers(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Most active customers",
                                  "#Rank|Customer|Contact number|#Tickets|#Spent");
    if (st != WT_OK)
        return st;
    activity *list = calloc(db->ncustomers + 1, sizeof *list);
    if (!list)
        return WT_ERR_NOMEM;
    size_t n = 0;
    for (size_t i = 0; i < db->ncustomers; i++) {
        activity x = {db->customers[i].number, 0, 0};
        for (size_t k = 0; k < db->ntickets; k++) {
            const wt_ticket *t = &db->tickets[k];
            if (t->customer_no != x.no || !in_period(a, t->received))
                continue;
            x.tickets++;
            if (t->closed)
                x.spent += totals(db, t).total;
        }
        if (x.tickets)
            list[n++] = x;
    }
    qsort(list, n, sizeof *list, activity_cmp);
    row_buf b;
    for (size_t i = 0; st == WT_OK && i < n && i < 100; i++) {
        const wt_customer *c = cust(db, list[i].no);
        row_clear(&b);
        cell(&b, 0, "%zu", i + 1);
        cell_text(&b, 1, c ? c->name : "?");
        cell_text(&b, 2, c ? (c->phone[0] ? c->phone : c->mobile) : "");
        cell(&b, 3, "%zu", list[i].tickets);
        cell_money(&b, 4, list[i].spent);
        st = add(r, &b);
    }
    free(list);
    if (st == WT_OK)
        WT_SET(r->note, "Tickets booked in during the period; spent counts the closed ones. The "
                        "top 100 are shown.");
    return st;
}

static bool keep_customer(const wt_db *db, const wt_report_args *a, const wt_ticket *t)
{
    (void)db;
    return t->customer_no == a->customer && in_period(a, t->received);
}

static int ticket_by_received(const void *a, const void *b)
{
    const wt_ticket *x = *(const wt_ticket *const *)a, *y = *(const wt_ticket *const *)b;
    int c = wt_date_compare(x->received, y->received);
    return c ? c : strcmp(x->number, y->number);
}

static const char *ticket_state(const wt_ticket *t)
{
    if (t->closed)
        return "Closed";
    if (t->completed)
        return "Complete";
    return t->status[0] ? t->status : "Pending";
}

static wt_status rpt_customer_tickets(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    const wt_customer *c = cust(db, a->customer);
    if (!c)
        return WT_ERR_NOT_FOUND;
    wt_status st = wt_report_init(r, "Customer ticket summary",
                                  "Ticket|@Received|Equipment|Description|State|@Closed|#Total|#Owed");
    if (st != WT_OK)
        return st;
    size_t n;
    const wt_ticket **list = pick_tickets(db, a, keep_customer, ticket_by_received, &n);
    if (!list)
        return WT_ERR_NOMEM;
    row_buf b;
    wt_cents sum = 0, owed = 0;
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        const wt_ticket *t = list[i];
        wt_cents tot = totals(db, t).total, due = wt_db_ticket_due(db, t);
        sum += tot;
        owed += due;
        row_clear(&b);
        cell_text(&b, 0, t->number);
        cell_date(&b, 1, t->received);
        cell(&b, 2, "%s %s", t->manufacturer, t->model);
        cell_text(&b, 3, t->description);
        cell_text(&b, 4, ticket_state(t));
        if (t->closed)
            cell_date(&b, 5, t->closed_on);
        cell_money(&b, 6, tot);
        cell_money(&b, 7, due);
        st = add(r, &b);
    }
    free(list);
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell(&b, 3, "%zu tickets", n);
        cell_money(&b, 6, sum);
        cell_money(&b, 7, owed);
        st = set_total(r, &b);
    }
    if (st == WT_OK)
        snprintf(r->title, sizeof r->title, "Ticket summary: %s", c->name);
    return st;
}

/* ============================================================ employees */

static bool on_holiday(const wt_db *db, uint32_t emp, wt_date d)
{
    for (size_t i = 0; i < db->nholidays; i++) {
        const wt_holiday *h = &db->holidays[i];
        if ((h->employee == 0 || h->employee == emp) && wt_date_compare(d, h->from) >= 0 &&
            wt_date_compare(d, h->to) <= 0)
            return true;
    }
    return false;
}

static int overlap(int a0, int a1, int b0, int b1)
{
    int lo = a0 > b0 ? a0 : b0, hi = a1 < b1 ? a1 : b1;
    return hi > lo ? hi - lo : 0;
}

static wt_status rpt_utilization(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Employee utilization",
                                  "Employee|#Working days|#Hours available|#Hours booked|#Utilization %");
    if (st != WT_OK)
        return st;
    wt_date from = a->from, to = a->to, today = wt_date_today();
    if (!wt_date_is_set(from) && !wt_date_is_set(to))
        from = to = today;
    else if (!wt_date_is_set(from))
        from = wt_date_add_days(to, -30);
    else if (!wt_date_is_set(to))
        to = today;
    if (day_number(to) - day_number(from) > 366)
        from = wt_date_add_days(to, -366);
    int ds = db->settings.day_start, de = db->settings.day_end;
    row_buf b;
    int64_t all_avail = 0, all_booked = 0;
    for (size_t e = 0; st == WT_OK && e < db->nemployees; e++) {
        const wt_employee *emp = &db->employees[e];
        int64_t avail = 0, booked = 0;
        size_t days = 0;
        for (wt_date d = from; wt_date_compare(d, to) <= 0; d = wt_date_add_days(d, 1)) {
            if ((emp->off_days >> wt_date_weekday(d)) & 1u)
                continue;
            if (on_holiday(db, emp->number, d))
                continue;
            days++;
            int m = de - ds;
            for (size_t k = 0; k < db->nbreaks; k++) {
                const wt_break *br = &db->breaks[k];
                if ((br->employee == 0 || br->employee == emp->number) &&
                    (!wt_date_is_set(br->date) || wt_date_compare(br->date, d) == 0))
                    m -= overlap(ds, de, br->start, br->end);
            }
            avail += m > 0 ? m : 0;
        }
        for (size_t k = 0; k < db->nperiods; k++) {
            const wt_period *p = &db->periods[k];
            if (p->employee == emp->number && wt_date_compare(p->date, from) >= 0 &&
                wt_date_compare(p->date, to) <= 0)
                booked += p->end - p->start;
        }
        all_avail += avail;
        all_booked += booked;
        row_clear(&b);
        cell_text(&b, 0, emp->name);
        cell(&b, 1, "%zu", days);
        cell_hours(&b, 2, avail);
        cell_hours(&b, 3, booked);
        if (avail)
            cell(&b, 4, "%.1f", 100.0 * (double)booked / (double)avail);
        st = add(r, &b);
    }
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell_hours(&b, 2, all_avail);
        cell_hours(&b, 3, all_booked);
        if (all_avail)
            cell(&b, 4, "%.1f", 100.0 * (double)all_booked / (double)all_avail);
        st = set_total(r, &b);
    }
    if (st == WT_OK) {
        char f[11], t[11];
        wt_date_format(from, f);
        wt_date_format(to, t);
        snprintf(r->note, sizeof r->note,
                 "Work booked in the scheduler from %s to %s, against each employee's working "
                 "hours less days off, holidays and breaks.", f, t);
    }
    return st;
}

/* =============================================================== orders */

static const char *supplier_name(const wt_db *db, uint32_t no)
{
    for (size_t i = 0; i < db->nsuppliers; i++)
        if (db->suppliers[i].number == no)
            return db->suppliers[i].name;
    return "?";
}

static wt_status rpt_orders(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Stock orders",
                                  "Order|@Date|Supplier|State|#Lines|#Ordered|#Received|#Value");
    if (st != WT_OK)
        return st;
    row_buf b;
    wt_cents sum = 0;
    for (size_t i = 0; st == WT_OK && i < db->norders; i++) {
        const wt_order *o = &db->orders[i];
        wt_order_state s = wt_order_state_of(o);
        if (!in_period(a, o->created) || s == WT_ORDER_EMPTY)
            continue;
        if (a->option == 1 && s == WT_ORDER_COMPLETE)
            continue;
        int64_t qty = 0, got = 0;
        for (size_t k = 0; k < o->nlines; k++) {
            qty += o->lines[k].qty;
            got += o->lines[k].received;
        }
        wt_cents v = wt_order_total(o);
        sum += v;
        row_clear(&b);
        cell_text(&b, 0, o->number);
        cell_date(&b, 1, o->created);
        cell_text(&b, 2, supplier_name(db, o->supplier_no));
        cell_text(&b, 3, wt_order_state_name(s));
        cell(&b, 4, "%zu", o->nlines);
        cell(&b, 5, "%lld", (long long)qty);
        cell(&b, 6, "%lld", (long long)got);
        cell_money(&b, 7, v);
        st = add(r, &b);
    }
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell_money(&b, 7, sum);
        st = set_total(r, &b);
    }
    return st;
}

static wt_status rpt_orders_received(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Stock received on orders",
                                  "@Received|Order|Supplier|Stock no.|Description|#Quantity|#Cost each|#Value");
    if (st != WT_OK)
        return st;
    row_buf b;
    wt_cents sum = 0;
    for (size_t i = 0; st == WT_OK && i < db->norders; i++) {
        const wt_order *o = &db->orders[i];
        for (size_t k = 0; st == WT_OK && k < o->nlines; k++) {
            const wt_order_line *l = &o->lines[k];
            if (!l->received || !in_period(a, l->received_on))
                continue;
            wt_cents v = l->cost * l->received;
            sum += v;
            row_clear(&b);
            cell_date(&b, 0, l->received_on);
            cell_text(&b, 1, o->number);
            cell_text(&b, 2, supplier_name(db, o->supplier_no));
            cell_text(&b, 3, l->stock_no);
            cell_text(&b, 4, l->description);
            cell(&b, 5, "%lld", (long long)l->received);
            cell_money(&b, 6, l->cost);
            cell_money(&b, 7, v);
            st = add(r, &b);
        }
    }
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell_money(&b, 7, sum);
        st = set_total(r, &b);
    }
    if (st == WT_OK)
        WT_SET(r->note, "Lines are dated by their latest delivery.");
    return st;
}

static wt_status rpt_suppliers(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    (void)a;
    wt_status st = wt_report_init(r, "Suppliers",
                                  "#Number|Name|Contact|Phone|Email|#Orders|#Outstanding");
    if (st != WT_OK)
        return st;
    row_buf b;
    for (size_t i = 0; st == WT_OK && i < db->nsuppliers; i++) {
        const wt_supplier *s = &db->suppliers[i];
        size_t n = 0, open = 0;
        for (size_t k = 0; k < db->norders; k++) {
            if (db->orders[k].supplier_no != s->number)
                continue;
            wt_order_state os = wt_order_state_of(&db->orders[k]);
            n += os != WT_ORDER_EMPTY;
            open += os == WT_ORDER_OPEN || os == WT_ORDER_PART;
        }
        row_clear(&b);
        cell(&b, 0, "%u", (unsigned)s->number);
        cell_text(&b, 1, s->name);
        cell_text(&b, 2, s->contact);
        cell_text(&b, 3, s->phone);
        cell_text(&b, 4, s->email);
        cell(&b, 5, "%zu", n);
        cell(&b, 6, "%zu", open);
        st = add(r, &b);
    }
    return st;
}

/* =========================================================== quotations */

static wt_status rpt_quotes(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Quotations",
                                  "Quote|@Date|Customer|Description|State|Ticket|#Total");
    if (st != WT_OK)
        return st;
    row_buf b;
    wt_cents sum = 0, won = 0;
    size_t n = 0, converted = 0;
    wt_date today = wt_date_today();
    for (size_t i = 0; st == WT_OK && i < db->nquotes; i++) {
        const wt_quote *q = &db->quotes[i];
        if (!in_period(a, q->t.received))
            continue;
        wt_quote_state s = wt_quote_state_of(q, today);
        wt_cents tot = totals(db, &q->t).total;
        n++;
        sum += tot;
        if (s == WT_QUOTE_CONVERTED) {
            converted++;
            won += tot;
        }
        row_clear(&b);
        cell_text(&b, 0, q->t.number);
        cell_date(&b, 1, q->t.received);
        cell_text(&b, 2, cust_name(db, q->t.customer_no));
        cell_text(&b, 3, q->t.description);
        cell_text(&b, 4, wt_quote_state_name(s));
        cell_text(&b, 5, q->ticket_no);
        cell_money(&b, 6, tot);
        st = add(r, &b);
    }
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell(&b, 3, "%zu quotations", n);
        cell_money(&b, 6, sum);
        st = set_total(r, &b);
    }
    if (st == WT_OK && n) {
        char m[24];
        wt_format_fixed2(won, m);
        snprintf(r->note, sizeof r->note, "%zu of %zu went ahead (%.0f%%), worth %s.", converted,
                 n, 100.0 * (double)converted / (double)n, m);
    }
    return st;
}

/* ================================================================ stock */

static wt_status rpt_stock(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    bool low = a->option == 1;
    wt_status st = wt_report_init(r, low ? "Stock at or below its reorder level" : "Stock list",
                                  "Stock no.|Description|Category|#On hand|#Reorder at|#Cost|#Price|#Value at cost");
    if (st != WT_OK)
        return st;
    row_buf b;
    wt_cents value = 0;
    for (size_t i = 0; st == WT_OK && i < db->nstock; i++) {
        const wt_stock_item *s = &db->stock[i];
        if (low && s->quantity > s->reorder_level)
            continue;
        wt_cents v = s->quantity > 0 ? s->cost * s->quantity : 0;
        value += v;
        row_clear(&b);
        cell_text(&b, 0, s->number);
        cell_text(&b, 1, s->description);
        cell_text(&b, 2, s->category);
        cell(&b, 3, "%lld", (long long)s->quantity);
        cell(&b, 4, "%lld", (long long)s->reorder_level);
        cell_money(&b, 5, s->cost);
        if (s->price == WT_PRICE_FLEXIBLE)
            cell_text(&b, 6, "flexible");
        else
            cell_money(&b, 6, s->price);
        cell_money(&b, 7, v);
        st = add(r, &b);
    }
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell_money(&b, 7, value);
        st = set_total(r, &b);
    }
    return st;
}

/* ============================================================== tickets */

static bool keep_open(const wt_db *db, const wt_report_args *a, const wt_ticket *t)
{
    (void)db;
    if (t->closed)
        return false;
    return a->option == 0 || (a->option == 1) == t->completed;
}

static wt_status rpt_open_tickets(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    static const char *const titles[] = {"Open tickets", "Open tickets: work complete",
                                         "Open tickets: work incomplete"};
    wt_status st = wt_report_init(r, titles[a->option >= 0 && a->option < 3 ? a->option : 0],
                                  "Ticket|@Received|Customer|Description|Status|@Collect by|#Balance");
    if (st != WT_OK)
        return st;
    size_t n;
    const wt_ticket **list = pick_tickets(db, a, keep_open, ticket_by_number, &n);
    if (!list)
        return WT_ERR_NOMEM;
    row_buf b;
    wt_cents sum = 0;
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        const wt_ticket *t = list[i];
        wt_cents bal = totals(db, t).balance;
        sum += bal;
        row_clear(&b);
        cell(&b, 0, "%s%s", t->number, t->priority ? " !" : "");
        cell_date(&b, 1, t->received);
        cell_text(&b, 2, cust_name(db, t->customer_no));
        cell_text(&b, 3, t->description);
        cell_text(&b, 4, ticket_state(t));
        cell_date(&b, 5, t->collect_date);
        cell_money(&b, 6, bal);
        st = add(r, &b);
    }
    free(list);
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell(&b, 3, "%zu tickets", n);
        cell_money(&b, 6, sum);
        st = set_total(r, &b);
    }
    if (st == WT_OK)
        WT_SET(r->note, "! marks priority tickets.");
    return st;
}

static bool keep_repair_closed(const wt_db *db, const wt_report_args *a, const wt_ticket *t)
{
    return !t->sale && keep_closed_in_period(db, a, t);
}

static wt_status rpt_days(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Days to complete",
                                  "Ticket|Customer|Description|@Received|@Closed|#Days");
    if (st != WT_OK)
        return st;
    size_t n;
    const wt_ticket **list = pick_tickets(db, a, keep_repair_closed, ticket_by_closed, &n);
    if (!list)
        return WT_ERR_NOMEM;
    row_buf b;
    long total = 0, most = 0;
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        const wt_ticket *t = list[i];
        long d = day_number(t->closed_on) - day_number(t->received);
        if (d < 0)
            d = 0;
        total += d;
        if (d > most)
            most = d;
        row_clear(&b);
        cell_text(&b, 0, t->number);
        cell_text(&b, 1, cust_name(db, t->customer_no));
        cell_text(&b, 2, t->description);
        cell_date(&b, 3, t->received);
        cell_date(&b, 4, t->closed_on);
        cell(&b, 5, "%ld", d);
        st = add(r, &b);
    }
    free(list);
    if (st == WT_OK && n)
        snprintf(r->note, sizeof r->note,
                 "%zu repairs closed: %.1f days on average from booking in to closing, %ld at "
                 "most.", n, (double)total / (double)n, most);
    return st;
}

typedef struct {
    const char *employee;
    const wt_ticket *t;
    const wt_charge *c;
} labour_line;

static int labour_cmp(const void *a, const void *b)
{
    const labour_line *x = a, *y = b;
    int c = wt_strcasecmp(x->employee, y->employee);
    if (c)
        return c;
    c = wt_date_compare(x->t->closed_on, y->t->closed_on);
    return c ? c : strcmp(x->t->number, y->t->number);
}

static wt_status rpt_labour(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Labour by employee",
                                  "Employee|@Closed|Ticket|Work|#Hours|#Amount");
    if (st != WT_OK)
        return st;
    size_t cap = 1, n = 0;
    for (size_t i = 0; i < db->ntickets; i++)
        cap += db->tickets[i].ncharges;
    labour_line *list = malloc(cap * sizeof *list);
    if (!list)
        return WT_ERR_NOMEM;
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (!keep_closed_in_period(db, a, t))
            continue;
        for (size_t k = 0; k < t->ncharges; k++) {
            const wt_charge *c = &t->charges[k];
            if (c->kind == WT_CHARGE_LABOUR_HOURLY || c->kind == WT_CHARGE_LABOUR_FLAT)
                list[n++] = (labour_line){c->employee[0] ? c->employee : "(none)", t, c};
        }
    }
    qsort(list, n, sizeof *list, labour_cmp);
    row_buf b;
    int64_t minutes = 0;
    wt_cents sum = 0;
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        const wt_charge *c = list[i].c;
        wt_cents v = wt_charge_amount(c);
        sum += v;
        row_clear(&b);
        cell_text(&b, 0, list[i].employee);
        cell_date(&b, 1, list[i].t->closed_on);
        cell_text(&b, 2, list[i].t->number);
        cell_text(&b, 3, c->description);
        if (c->kind == WT_CHARGE_LABOUR_HOURLY) {
            minutes += c->quantity;
            cell_hours(&b, 4, c->quantity);
        } else {
            cell(&b, 4, "flat x%lld", (long long)c->quantity);
        }
        cell_money(&b, 5, v);
        st = add(r, &b);
    }
    free(list);
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell_hours(&b, 4, minutes);
        cell_money(&b, 5, sum);
        st = set_total(r, &b);
    }
    return st;
}

static bool keep_sale(const wt_db *db, const wt_report_args *a, const wt_ticket *t)
{
    if (!keep_closed_in_period(db, a, t))
        return false;
    return a->option == 0 || (a->option == 1) == t->sale;
}

static wt_status rpt_sales(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    static const char *const titles[] = {"Sales summary", "Sales summary: point of sale",
                                         "Sales summary: tickets"};
    wt_status st = wt_report_init(r, titles[a->option >= 0 && a->option < 3 ? a->option : 0],
                                  "@Closed|Ticket|Type|Customer|Payment method|#Subtotal|#Tax|#Total");
    if (st != WT_OK)
        return st;
    size_t n;
    const wt_ticket **list = pick_tickets(db, a, keep_sale, ticket_by_closed, &n);
    if (!list)
        return WT_ERR_NOMEM;
    row_buf b;
    wt_cents sub = 0, tax = 0, tot = 0;
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        const wt_ticket *t = list[i];
        wt_totals x = totals(db, t);
        sub += x.subtotal - x.discount;
        tax += x.tax;
        tot += x.total;
        row_clear(&b);
        cell_date(&b, 0, t->closed_on);
        cell_text(&b, 1, t->number);
        cell_text(&b, 2, t->sale ? "Sale" : "Repair");
        cell_text(&b, 3, cust_name(db, t->customer_no));
        cell_text(&b, 4, t->payment_method);
        cell_money(&b, 5, x.subtotal - x.discount);
        cell_money(&b, 6, x.tax);
        cell_money(&b, 7, x.total);
        st = add(r, &b);
    }
    free(list);
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell(&b, 3, "%zu", n);
        cell_money(&b, 5, sub);
        cell_money(&b, 6, tax);
        cell_money(&b, 7, tot);
        st = set_total(r, &b);
    }
    return st;
}

static bool keep_collect(const wt_db *db, const wt_report_args *a, const wt_ticket *t)
{
    (void)db;
    (void)a;
    return !t->closed && t->completed && !t->collected;
}

static wt_status rpt_collection(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Tickets requiring collection",
                                  "Ticket|@Received|Customer|Contact number|Description|#Days waiting|#Balance");
    if (st != WT_OK)
        return st;
    size_t n;
    const wt_ticket **list = pick_tickets(db, a, keep_collect, ticket_by_received, &n);
    if (!list)
        return WT_ERR_NOMEM;
    long today = day_number(wt_date_today());
    row_buf b;
    wt_cents sum = 0;
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        const wt_ticket *t = list[i];
        const wt_customer *c = cust(db, t->customer_no);
        wt_cents bal = totals(db, t).balance;
        sum += bal;
        row_clear(&b);
        cell_text(&b, 0, t->number);
        cell_date(&b, 1, t->received);
        cell_text(&b, 2, cust_name(db, t->customer_no));
        cell_text(&b, 3, c ? (c->phone[0] ? c->phone : c->mobile) : "");
        cell_text(&b, 4, t->description);
        cell(&b, 5, "%ld", today - day_number(t->received));
        cell_money(&b, 6, bal);
        st = add(r, &b);
    }
    free(list);
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell_money(&b, 6, sum);
        st = set_total(r, &b);
    }
    if (st == WT_OK)
        WT_SET(r->note, "Work complete, not yet collected. Days waiting: since booking in.");
    return st;
}

static bool keep_incomplete(const wt_db *db, const wt_report_args *a, const wt_ticket *t)
{
    (void)db;
    (void)a;
    return !t->closed && !t->completed && !t->sale;
}

static int ticket_by_due(const void *a, const void *b)
{
    const wt_ticket *x = *(const wt_ticket *const *)a, *y = *(const wt_ticket *const *)b;
    bool xs = wt_date_is_set(x->collect_date), ys = wt_date_is_set(y->collect_date);
    if (xs != ys)
        return xs ? -1 : 1; /* no due date last */
    int c = wt_date_compare(x->collect_date, y->collect_date);
    if (c)
        return c;
    if (x->collect_time != y->collect_time)
        return x->collect_time < y->collect_time ? -1 : 1;
    if (x->priority != y->priority)
        return x->priority ? -1 : 1;
    return strcmp(x->number, y->number);
}

static wt_status rpt_incomplete(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Work incomplete, by due date",
                                  "@Due|Time|Ticket|Customer|Equipment|Description|Status");
    if (st != WT_OK)
        return st;
    size_t n;
    const wt_ticket **list = pick_tickets(db, a, keep_incomplete, ticket_by_due, &n);
    if (!list)
        return WT_ERR_NOMEM;
    row_buf b;
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        const wt_ticket *t = list[i];
        row_clear(&b);
        cell_date(&b, 0, t->collect_date);
        if (t->collect_time >= 0) {
            char tm[6];
            wt_time_format(t->collect_time, tm);
            cell_text(&b, 1, tm);
        }
        cell(&b, 2, "%s%s", t->number, t->priority ? " !" : "");
        cell_text(&b, 3, cust_name(db, t->customer_no));
        cell(&b, 4, "%s %s", t->manufacturer, t->model);
        cell_text(&b, 5, t->description);
        cell_text(&b, 6, t->status[0] ? t->status : "Pending");
        st = add(r, &b);
    }
    free(list);
    if (st == WT_OK)
        WT_SET(r->note, "! marks priority tickets. Tickets with no collection date come last.");
    return st;
}

static bool keep_serial(const wt_db *db, const wt_report_args *a, const wt_ticket *t)
{
    (void)db;
    return t->serial[0] && wt_icontains(t->serial, a->search);
}

static int ticket_by_serial(const void *a, const void *b)
{
    const wt_ticket *x = *(const wt_ticket *const *)a, *y = *(const wt_ticket *const *)b;
    int c = strcmp(x->serial, y->serial);
    return c ? c : ticket_by_received(a, b);
}

static wt_status rpt_equipment(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Equipment history",
                                  "Serial|Ticket|@Received|Customer|Manufacturer|Model|Description|State");
    if (st != WT_OK)
        return st;
    size_t n;
    const wt_ticket **list = pick_tickets(db, a, keep_serial, ticket_by_serial, &n);
    if (!list)
        return WT_ERR_NOMEM;
    row_buf b;
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        const wt_ticket *t = list[i];
        row_clear(&b);
        cell_text(&b, 0, t->serial);
        cell_text(&b, 1, t->number);
        cell_date(&b, 2, t->received);
        cell_text(&b, 3, cust_name(db, t->customer_no));
        cell_text(&b, 4, t->manufacturer);
        cell_text(&b, 5, t->model);
        cell_text(&b, 6, t->description);
        cell_text(&b, 7, ticket_state(t));
        st = add(r, &b);
    }
    free(list);
    return st;
}

typedef struct {
    char make[31], model[31];
    size_t count;
    wt_cents value;
} model_count;

static int model_cmp(const void *a, const void *b)
{
    const model_count *x = a, *y = b;
    int c = wt_strcasecmp(x->make, y->make);
    return c ? c : wt_strcasecmp(x->model, y->model);
}

static wt_status rpt_models(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Manufacturers and models serviced",
                                  "Manufacturer|Model|#Tickets|#Value");
    if (st != WT_OK)
        return st;
    model_count *list = calloc(db->ntickets + 1, sizeof *list);
    if (!list)
        return WT_ERR_NOMEM;
    size_t n = 0;
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (t->sale || !in_period(a, t->received))
            continue;
        const char *make = t->manufacturer[0] ? t->manufacturer : "(not given)";
        size_t k = 0;
        while (k < n && !(wt_strcasecmp(list[k].make, make) == 0 &&
                          wt_strcasecmp(list[k].model, t->model) == 0))
            k++;
        if (k == n) {
            WT_SET(list[n].make, make);
            WT_SET(list[n].model, t->model);
            n++;
        }
        list[k].count++;
        list[k].value += totals(db, t).total;
    }
    qsort(list, n, sizeof *list, model_cmp);
    row_buf b;
    size_t tickets = 0;
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        tickets += list[i].count;
        row_clear(&b);
        cell_text(&b, 0, list[i].make);
        cell_text(&b, 1, list[i].model);
        cell(&b, 2, "%zu", list[i].count);
        cell_money(&b, 3, list[i].value);
        st = add(r, &b);
    }
    free(list);
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell(&b, 2, "%zu", tickets);
        st = set_total(r, &b);
    }
    return st;
}

typedef struct {
    const char *kind;
    char desc[61];
    int64_t qty; /* minutes for hourly labour */
    bool hourly;
    size_t times;
    wt_cents value;
} charge_sum;

static int charge_sum_cmp(const void *a, const void *b)
{
    const charge_sum *x = a, *y = b;
    int c = strcmp(x->kind, y->kind);
    if (c)
        return c;
    if (x->value != y->value)
        return x->value < y->value ? 1 : -1;
    return wt_strcasecmp(x->desc, y->desc);
}

static const char *charge_kind_name(wt_charge_kind k)
{
    switch (k) {
    case WT_CHARGE_LABOUR_HOURLY: return "Labour (hourly)";
    case WT_CHARGE_LABOUR_FLAT: return "Labour (flat)";
    case WT_CHARGE_STOCK: return "Stock and parts";
    case WT_CHARGE_PERCENT: return "Percentage";
    }
    return "?";
}

static wt_status rpt_charges(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Summary of charges",
                                  "Kind|Description|#Quantity|#Times|#Amount");
    if (st != WT_OK)
        return st;
    size_t cap = 1, n = 0;
    for (size_t i = 0; i < db->ntickets; i++)
        cap += db->tickets[i].ncharges;
    charge_sum *list = calloc(cap, sizeof *list);
    if (!list)
        return WT_ERR_NOMEM;
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (!keep_closed_in_period(db, a, t))
            continue;
        wt_totals x = totals(db, t);
        for (size_t k = 0; k < t->ncharges; k++) {
            const wt_charge *c = &t->charges[k];
            const char *kind = charge_kind_name(c->kind);
            size_t j = 0;
            while (j < n && !(list[j].kind == kind && wt_strcasecmp(list[j].desc, c->description) == 0))
                j++;
            if (j == n) {
                list[n].kind = kind;
                WT_SET(list[n].desc, c->description);
                list[n].hourly = c->kind == WT_CHARGE_LABOUR_HOURLY;
                n++;
            }
            list[j].times++;
            if (c->kind == WT_CHARGE_PERCENT) {
                wt_cents basis = x.labour + (c->percent_incl_stock ? x.stock : 0);
                list[j].value += wt_apply_bp(basis, c->quantity);
            } else {
                list[j].qty += c->quantity;
                list[j].value += wt_charge_amount(c);
            }
        }
    }
    qsort(list, n, sizeof *list, charge_sum_cmp);
    row_buf b;
    wt_cents sum = 0;
    for (size_t j = 0; st == WT_OK && j < n; j++) {
        int64_t qty = list[j].qty;
        sum += list[j].value;
        row_clear(&b);
        cell_text(&b, 0, list[j].kind);
        cell_text(&b, 1, list[j].desc);
        if (list[j].hourly)
            cell_hours(&b, 2, qty);
        else if (strcmp(list[j].kind, "Percentage") != 0)
            cell(&b, 2, "%lld", (long long)qty);
        cell(&b, 3, "%zu", list[j].times);
        cell_money(&b, 4, list[j].value);
        st = add(r, &b);
    }
    free(list);
    if (st == WT_OK) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell_money(&b, 4, sum);
        st = set_total(r, &b);
    }
    if (st == WT_OK)
        WT_SET(r->note, "Lines on tickets closed in the period, after line discounts and before "
                        "tax. Quantity: hours for hourly labour.");
    return st;
}

/* ============================================================ time clock */

static const char *emp_name(const wt_db *db, uint32_t no)
{
    for (size_t i = 0; i < db->nemployees; i++)
        if (db->employees[i].number == no)
            return db->employees[i].name;
    return "?";
}

static const wt_db *g_clock_db; /* for the qsort comparison */

static int clock_cmp(const void *pa, const void *pb)
{
    const wt_clock *a = &g_clock_db->clocks[*(const size_t *)pa];
    const wt_clock *b = &g_clock_db->clocks[*(const size_t *)pb];
    int c = wt_date_compare(a->on_date, b->on_date);
    if (c)
        return c;
    if (a->on_time != b->on_time)
        return a->on_time < b->on_time ? -1 : 1;
    return a->number < b->number ? -1 : a->number > b->number;
}

static int clock_emp_cmp(const void *pa, const void *pb)
{
    const wt_clock *a = &g_clock_db->clocks[*(const size_t *)pa];
    const wt_clock *b = &g_clock_db->clocks[*(const size_t *)pb];
    int c = strcmp(emp_name(g_clock_db, a->employee), emp_name(g_clock_db, b->employee));
    return c ? c : clock_cmp(pa, pb);
}

/* Entries passing keep(), sorted; NULL with *n = 0 when there are none. */
static size_t *clock_list(const wt_db *db, bool by_employee,
                          bool (*keep)(const wt_db *, const wt_report_args *, const wt_clock *),
                          const wt_report_args *a, size_t *n)
{
    *n = 0;
    size_t *idx = malloc((db->nclocks ? db->nclocks : 1) * sizeof *idx);
    if (!idx)
        return NULL;
    for (size_t i = 0; i < db->nclocks; i++)
        if (keep(db, a, &db->clocks[i]))
            idx[(*n)++] = i;
    g_clock_db = db;
    qsort(idx, *n, sizeof *idx, by_employee ? clock_emp_cmp : clock_cmp);
    return idx;
}

static void cell_clock_times(row_buf *b, size_t i, const wt_clock *k)
{
    char t[6];
    wt_time_format(k->on_time, t);
    cell_text(b, i, t);
    if (wt_clock_is_on(k)) {
        cell_text(b, i + 1, "(clocked on)");
    } else if (wt_date_compare(k->off_date, k->on_date) != 0) {
        char d[11];
        wt_date_format(k->off_date, d);
        wt_time_format(k->off_time, t);
        cell(b, i + 1, "%s %s", t, d);
    } else {
        wt_time_format(k->off_time, t);
        cell_text(b, i + 1, t);
    }
}

static bool keep_on(const wt_db *db, const wt_report_args *a, const wt_clock *k)
{
    (void)db;
    (void)a;
    return wt_clock_is_on(k);
}

static wt_status rpt_clocked_on(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Employees clocked on",
                                  "Employee|Ticket|Customer|Labour|@Clocked on|At|#Hours so far");
    if (st != WT_OK)
        return st;
    size_t n;
    size_t *idx = clock_list(db, true, keep_on, a, &n);
    if (!idx)
        return WT_ERR_NOMEM;
    wt_date today = wt_date_today();
    int now = wt_time_now();
    row_buf b;
    for (size_t j = 0; st == WT_OK && j < n; j++) {
        const wt_clock *k = &db->clocks[idx[j]];
        const wt_ticket *t = wt_db_ticket((wt_db *)db, k->ticket_no);
        row_clear(&b);
        cell_text(&b, 0, emp_name(db, k->employee));
        cell_text(&b, 1, k->ticket_no);
        cell_text(&b, 2, t ? cust_name(db, t->customer_no) : "");
        cell_text(&b, 3, k->labour);
        cell_date(&b, 4, k->on_date);
        char tm[6];
        wt_time_format(k->on_time, tm);
        cell_text(&b, 5, tm);
        cell_hours(&b, 6, wt_clock_minutes(k, today, now));
        st = add(r, &b);
    }
    free(idx);
    if (st == WT_OK)
        snprintf(r->note, sizeof r->note, "%zu employee%s clocked on.", n, n == 1 ? "" : "s");
    return st;
}

static bool keep_employee(const wt_db *db, const wt_report_args *a, const wt_clock *k)
{
    (void)db;
    return (!a->employee || k->employee == a->employee) && in_period(a, k->on_date);
}

static wt_status rpt_clock_employee(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(
        r, "Time clock for an employee",
        "Employee|@Date|On|Off|Ticket|Labour|#Hours|On ticket");
    if (st != WT_OK)
        return st;
    size_t n;
    size_t *idx = clock_list(db, true, keep_employee, a, &n);
    if (!idx)
        return WT_ERR_NOMEM;
    wt_date today = wt_date_today();
    int now = wt_time_now();
    int64_t sum = 0;
    row_buf b;
    for (size_t j = 0; st == WT_OK && j < n; j++) {
        const wt_clock *k = &db->clocks[idx[j]];
        long m = wt_clock_minutes(k, today, now);
        sum += m;
        row_clear(&b);
        cell_text(&b, 0, emp_name(db, k->employee));
        cell_date(&b, 1, k->on_date);
        cell_clock_times(&b, 2, k);
        cell_text(&b, 4, k->ticket_no);
        cell_text(&b, 5, k->labour);
        cell_hours(&b, 6, m);
        cell_text(&b, 7, k->labour_added ? "Yes" : "");
        st = add(r, &b);
    }
    free(idx);
    if (st == WT_OK && n) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell_hours(&b, 6, sum);
        st = set_total(r, &b);
    }
    if (st == WT_OK)
        WT_SET(r->note, "Clocked on and off with the time clock. Hours run to now for anyone "
                        "still clocked on.");
    return st;
}

static bool keep_ticket(const wt_db *db, const wt_report_args *a, const wt_clock *k)
{
    (void)db;
    char no[WT_TICKET_NO_LEN + 1];
    return wt_ticket_normalize_no(a->search, no) == WT_OK && strcmp(k->ticket_no, no) == 0 &&
           in_period(a, k->on_date);
}

static wt_status rpt_clock_ticket(const wt_db *db, const wt_report_args *a, wt_report *r)
{
    wt_status st = wt_report_init(r, "Time clock for a ticket",
                                  "@Date|On|Off|Employee|Labour|#Hours|#Rate|On ticket");
    if (st != WT_OK)
        return st;
    size_t n;
    size_t *idx = clock_list(db, false, keep_ticket, a, &n);
    if (!idx)
        return WT_ERR_NOMEM;
    wt_date today = wt_date_today();
    int now = wt_time_now();
    int64_t sum = 0;
    row_buf b;
    for (size_t j = 0; st == WT_OK && j < n; j++) {
        const wt_clock *k = &db->clocks[idx[j]];
        long m = wt_clock_minutes(k, today, now);
        sum += m;
        row_clear(&b);
        cell_date(&b, 0, k->on_date);
        cell_clock_times(&b, 1, k);
        cell_text(&b, 3, emp_name(db, k->employee));
        cell_text(&b, 4, k->labour);
        cell_hours(&b, 5, m);
        cell_money(&b, 6, k->rate);
        cell_text(&b, 7, k->labour_added ? "Yes" : "");
        st = add(r, &b);
    }
    free(idx);
    if (st == WT_OK && n) {
        row_clear(&b);
        cell_text(&b, 0, "Total");
        cell_hours(&b, 5, sum);
        st = set_total(r, &b);
    }
    if (st == WT_OK) {
        char no[WT_TICKET_NO_LEN + 1];
        const wt_ticket *t = wt_ticket_normalize_no(a->search, no) == WT_OK
                                 ? wt_db_ticket((wt_db *)db, no)
                                 : NULL;
        if (t)
            snprintf(r->note, sizeof r->note, "Ticket %s: %s, %s.", t->number,
                     cust_name(db, t->customer_no), t->description);
        else
            WT_SET(r->note, "There is no ticket with that number.");
    }
    return st;
}

/* ============================================================ catalogue */

static const wt_report_def k_reports[] = {
    {"receipts", "Accounts", "Receipts", WT_RP_PERIOD | WT_RP_OPTION,
     "Every receipt|Totals by payment method",
     "Money taken: deposits, tickets and sales paid, account and contract payments.",
     rpt_receipts},
    {"revenue", "Accounts", "Revenue by date closed", WT_RP_PERIOD, NULL,
     "Tickets closed in the period with their labour, stock, tax and totals.", rpt_revenue},
    {"account-due", "Accounts", "Tickets requiring account payment", WT_RP_PERIOD, NULL,
     "Tickets posted to accounts that still have money owing.", rpt_account_due},
    {"deposits", "Accounts", "Deposits held", 0, NULL,
     "Deposits taken on tickets that are still open.", rpt_deposits},
    {"commission", "Accounts", "Revenue from employees (commission)", WT_RP_PERIOD, NULL,
     "Labour each employee did on closed tickets, and their commission.", rpt_commission},
    {"contract-payments", "Contracts", "Service contract payments", WT_RP_PERIOD, NULL,
     "Payments received on service contracts.", rpt_contract_payments},
    {"contracts", "Contracts", "Service contracts summary", WT_RP_OPTION, "All contracts|Current only",
     "Each contract's fee, payments, balance and the discount it has given.", rpt_contracts},
    {"customers", "Customers", "Customer list", 0, NULL,
     "Every customer with their contact details and number of tickets.", rpt_customers},
    {"top-customers", "Customers", "Most active customers", WT_RP_PERIOD, NULL,
     "Customers by what they spent on tickets booked in during the period.", rpt_top_customers},
    {"customer-tickets", "Customers", "Customer ticket summary", WT_RP_PERIOD | WT_RP_CUSTOMER, NULL,
     "One customer's tickets, with totals and anything owed.", rpt_customer_tickets},
    {"utilization", "Employees", "Employee utilization", WT_RP_PERIOD, NULL,
     "Hours booked in the scheduler against hours available.", rpt_utilization},
    {"clocked-on", "Employees", "Employees clocked on", 0, NULL,
     "Who is clocked on with the time clock now, and to which tickets.", rpt_clocked_on},
    {"clock-employee", "Employees", "Time clock for an employee", WT_RP_PERIOD | WT_RP_EMPLOYEE,
     NULL, "Clock times for one employee, or everyone, over the period.", rpt_clock_employee},
    {"clock-ticket", "Employees", "Time clock for a ticket", WT_RP_PERIOD | WT_RP_TICKET, NULL,
     "Clock times on one ticket over the period.", rpt_clock_ticket},
    {"orders", "Orders", "Stock orders", WT_RP_PERIOD | WT_RP_OPTION, "All orders|Outstanding only",
     "Orders to suppliers with what has been received.", rpt_orders},
    {"orders-received", "Orders", "Stock received", WT_RP_PERIOD, NULL,
     "Stock delivered on orders, with its cost.", rpt_orders_received},
    {"suppliers", "Orders", "Suppliers", 0, NULL, "Suppliers and their orders.", rpt_suppliers},
    {"quotes", "Quotations", "Quotations", WT_RP_PERIOD, NULL,
     "Quotations given in the period and how many went ahead.", rpt_quotes},
    {"stock", "Stock", "Stock list", WT_RP_OPTION, "All stock|At or below reorder level",
     "Stock on hand and its value at cost.", rpt_stock},
    {"open-tickets", "Tickets", "Open tickets", WT_RP_OPTION,
     "All open tickets|Work complete|Work incomplete", "Tickets not yet closed.", rpt_open_tickets},
    {"incomplete", "Tickets", "Work incomplete by due date", 0, NULL,
     "Repairs still to do, soonest due first.", rpt_incomplete},
    {"collection", "Tickets", "Tickets requiring collection", 0, NULL,
     "Finished work waiting for the customer.", rpt_collection},
    {"sales", "Tickets", "Sales summary", WT_RP_PERIOD | WT_RP_OPTION,
     "All|Point of sale only|Tickets only", "Tickets and sales closed in the period.", rpt_sales},
    {"days", "Tickets", "Days to complete", WT_RP_PERIOD, NULL,
     "How long repairs closed in the period took.", rpt_days},
    {"labour", "Tickets", "Labour by employee", WT_RP_PERIOD, NULL,
     "Every labour line on tickets closed in the period, by employee.", rpt_labour},
    {"charges", "Tickets", "Summary of charges", WT_RP_PERIOD, NULL,
     "What was charged for, added up by description.", rpt_charges},
    {"models", "Tickets", "Manufacturers and models serviced", WT_RP_PERIOD, NULL,
     "Repairs booked in, counted by manufacturer and model.", rpt_models},
    {"equipment", "Tickets", "Equipment history by serial number", WT_RP_SEARCH, NULL,
     "Every ticket for equipment whose serial number contains the search.", rpt_equipment},
};

const wt_report_def *wt_reports(size_t *count)
{
    *count = WT_ARRAY_LEN(k_reports);
    return k_reports;
}

const wt_report_def *wt_report_find(const char *id)
{
    for (size_t i = 0; i < WT_ARRAY_LEN(k_reports); i++)
        if (strcmp(k_reports[i].id, id) == 0)
            return &k_reports[i];
    return NULL;
}

bool wt_report_option(const wt_report_def *d, int i, char *out, size_t size)
{
    if (!d->options || i < 0)
        return false;
    const char *p = d->options;
    for (int k = 0; k < i; k++) {
        p = strchr(p, '|');
        if (!p)
            return false;
        p++;
    }
    const char *bar = strchr(p, '|');
    size_t len = bar ? (size_t)(bar - p) : strlen(p);
    if (len >= size)
        len = size - 1;
    memcpy(out, p, len);
    out[len] = '\0';
    return true;
}

wt_status wt_report_run(const wt_db *db, const wt_report_def *d, const wt_report_args *a,
                        wt_report *r)
{
    memset(r, 0, sizeof *r);
    if ((d->params & WT_RP_CUSTOMER) && !a->customer)
        return WT_ERR_INVALID;
    if ((d->params & WT_RP_SEARCH) && wt_is_blank(a->search))
        return WT_ERR_INVALID;
    char tno[WT_TICKET_NO_LEN + 1];
    if ((d->params & WT_RP_TICKET) && wt_ticket_normalize_no(a->search, tno) != WT_OK)
        return WT_ERR_INVALID;
    if ((d->params & WT_RP_EMPLOYEE) && a->employee && !wt_db_employee((wt_db *)db, a->employee))
        return WT_ERR_NOT_FOUND;
    if (wt_date_is_set(a->from) && wt_date_is_set(a->to) && wt_date_compare(a->from, a->to) > 0)
        return WT_ERR_INVALID;
    char opt[64] = "";
    if (d->options && !wt_report_option(d, a->option, opt, sizeof opt))
        return WT_ERR_INVALID;
    wt_status st = d->run(db, a, r);
    if (st != WT_OK)
        return st;
    /* the subtitle: period, option and search */
    char sub[161] = "", f[11], t[11];
    if (d->params & WT_RP_PERIOD) {
        if (wt_date_is_set(a->from))
            wt_date_format(a->from, f);
        if (wt_date_is_set(a->to))
            wt_date_format(a->to, t);
        if (wt_date_is_set(a->from) && wt_date_is_set(a->to))
            snprintf(sub, sizeof sub, "From %s to %s", f, t);
        else if (wt_date_is_set(a->from))
            snprintf(sub, sizeof sub, "From %s", f);
        else if (wt_date_is_set(a->to))
            snprintf(sub, sizeof sub, "Up to %s", t);
        else
            snprintf(sub, sizeof sub, "All dates");
    }
    if (d->params & WT_RP_SEARCH) {
        size_t len = strlen(sub);
        snprintf(sub + len, sizeof sub - len, "%sSerial number containing \"%s\"", len ? "; " : "",
                 a->search);
    }
    if (d->params & WT_RP_TICKET) {
        size_t len = strlen(sub);
        char no[WT_TICKET_NO_LEN + 1];
        wt_ticket_normalize_no(a->search, no);
        snprintf(sub + len, sizeof sub - len, "%sTicket %s", len ? "; " : "", no);
    }
    if (d->params & WT_RP_EMPLOYEE) {
        size_t len = strlen(sub);
        snprintf(sub + len, sizeof sub - len, "%s%s", len ? "; " : "",
                 a->employee ? emp_name(db, a->employee) : "All employees");
    }
    WT_SET(r->subtitle, sub);
    return WT_OK;
}
