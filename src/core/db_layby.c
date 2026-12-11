/* Bookr - lay-bys in the data folder: laybys.tsv and
 * layby_payments.tsv. See layby.h. */
#include "db_priv.h"

#include "strutil.h"
#include "tsv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static wt_status opt_date(const char *s, wt_date *out)
{
    if (!s[0]) {
        *out = (wt_date){0, 0, 0};
        return WT_OK;
    }
    return wt_date_parse(s, out);
}

/* number, customer, stock no, description, serial, created, price,
 * released, released on, cancelled, cancelled on */
wt_status wtp_layby_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 11)
        return WT_ERR_PARSE;
    wt_layby l = {0};
    if (wt_layby_normalize_no(f[0], l.number) != WT_OK ||
        wtp_parse_u32(f[1], &l.customer_no) != WT_OK || !WT_SET(l.stock_no, f[2]) ||
        !WT_SET(l.description, f[3]) || !WT_SET(l.serial, f[4]) ||
        wt_date_parse(f[5], &l.created) != WT_OK || wtp_parse_i64(f[6], &l.price) != WT_OK ||
        wtp_parse_bool(f[7], &l.released) != WT_OK || opt_date(f[8], &l.released_on) != WT_OK ||
        wtp_parse_bool(f[9], &l.cancelled) != WT_OK || opt_date(f[10], &l.cancelled_on) != WT_OK ||
        wt_layby_validate(&l) != WT_OK)
        return WT_ERR_PARSE;
    if (wt_db_layby(db, l.number))
        return WT_ERR_DUPLICATE;
    wt_status st = wtp_grow((void **)&db->laybys, &db->caplaybys, db->nlaybys + 1, sizeof *db->laybys);
    if (st == WT_OK)
        db->laybys[db->nlaybys++] = l;
    return st;
}

/* id, lay-by, date, amount, method, cancelled */
wt_status wtp_layby_payment_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 6)
        return WT_ERR_PARSE;
    wt_layby_payment p = {0};
    if (wtp_parse_u32(f[0], &p.id) != WT_OK || !p.id ||
        wt_layby_normalize_no(f[1], p.layby) != WT_OK || wt_date_parse(f[2], &p.date) != WT_OK ||
        wtp_parse_i64(f[3], &p.amount) != WT_OK || p.amount <= 0 || !WT_SET(p.method, f[4]) ||
        wtp_parse_bool(f[5], &p.cancelled) != WT_OK || !wt_db_layby(db, p.layby))
        return WT_ERR_PARSE;
    wt_status st = wtp_grow((void **)&db->layby_payments, &db->caplayby_payments,
                            db->nlayby_payments + 1, sizeof *db->layby_payments);
    if (st == WT_OK)
        db->layby_payments[db->nlayby_payments++] = p;
    return st;
}

wt_status wtp_save_laybys(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-laybys", WT_FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->nlaybys; i++) {
        const wt_layby *l = &db->laybys[i];
        char cust[16], created[11], price[24], rel[11] = "", can[11] = "";
        snprintf(cust, sizeof cust, "%u", (unsigned)l->customer_no);
        wt_date_format(l->created, created);
        snprintf(price, sizeof price, "%lld", (long long)l->price);
        if (l->released)
            wt_date_format(l->released_on, rel);
        if (l->cancelled)
            wt_date_format(l->cancelled_on, can);
        const char *row[] = {l->number, cust, l->stock_no, l->description, l->serial, created,
                             price, l->released ? "1" : "0", rel, l->cancelled ? "1" : "0", can};
        st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
    }
    return st;
}

wt_status wtp_save_layby_payments(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-layby-payments", WT_FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->nlayby_payments; i++) {
        const wt_layby_payment *p = &db->layby_payments[i];
        char id[16], date[11], amount[24];
        snprintf(id, sizeof id, "%u", (unsigned)p->id);
        wt_date_format(p->date, date);
        snprintf(amount, sizeof amount, "%lld", (long long)p->amount);
        const char *row[] = {id, p->layby, date, amount, p->method, p->cancelled ? "1" : "0"};
        st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
    }
    return st;
}

wt_layby *wt_db_layby(wt_db *db, const char *number)
{
    char no[WT_LAYBY_NO_LEN + 1];
    if (wt_layby_normalize_no(number, no) != WT_OK)
        return NULL;
    for (size_t i = 0; i < db->nlaybys; i++)
        if (strcmp(db->laybys[i].number, no) == 0)
            return &db->laybys[i];
    return NULL;
}

wt_cents wt_db_layby_paid(const wt_db *db, const wt_layby *l)
{
    wt_cents sum = 0;
    for (size_t i = 0; i < db->nlayby_payments; i++)
        if (!db->layby_payments[i].cancelled && strcmp(db->layby_payments[i].layby, l->number) == 0)
            sum += db->layby_payments[i].amount;
    return sum;
}

wt_cents wt_db_layby_due(const wt_db *db, const wt_layby *l)
{
    if (l->cancelled)
        return 0;
    wt_cents due = l->price - wt_db_layby_paid(db, l);
    return due > 0 ? due : 0;
}

bool wt_db_customer_has_laybys(const wt_db *db, uint32_t customer)
{
    for (size_t i = 0; i < db->nlaybys; i++)
        if (db->laybys[i].customer_no == customer)
            return true;
    return false;
}

wt_status wt_db_add_layby(wt_db *db, wt_layby *l, wt_cents first_payment, const char *method)
{
    if (!wt_db_customer(db, l->customer_no))
        return WT_ERR_NOT_FOUND;
    wt_stock_item *s = l->stock_no[0] ? wt_db_stock(db, l->stock_no) : NULL;
    if (l->stock_no[0] && !s)
        return WT_ERR_NOT_FOUND;
    if (s && !l->description[0])
        WT_SET(l->description, s->description);
    if (!wt_date_valid(l->created))
        l->created = wt_date_today();
    l->released = l->cancelled = false;
    if (wt_layby_validate(l) != WT_OK || first_payment < 0 || first_payment > l->price ||
        (first_payment > 0 && wt_is_blank(method ? method : "")))
        return WT_ERR_INVALID;
    unsigned long max = 0;
    for (size_t i = 0; i < db->nlaybys; i++) {
        unsigned long v = strtoul(db->laybys[i].number + 1, NULL, 10);
        if (v > max)
            max = v;
    }
    snprintf(l->number, sizeof l->number, "L%07lu", max + 1);
    wt_status st = wtp_grow((void **)&db->laybys, &db->caplaybys, db->nlaybys + 1, sizeof *db->laybys);
    if (st != WT_OK)
        return st;
    db->laybys[db->nlaybys++] = *l;
    if (s)
        s->quantity--; /* set aside for the customer */
    if (first_payment > 0) {
        wt_layby_payment p = {0};
        WT_SET(p.layby, l->number);
        p.amount = first_payment;
        WT_SET(p.method, method);
        st = wt_db_add_layby_payment(db, &p);
    }
    return st;
}

wt_status wt_db_add_layby_payment(wt_db *db, wt_layby_payment *p)
{
    wt_layby *l = wt_db_layby(db, p->layby);
    if (!l)
        return WT_ERR_NOT_FOUND;
    if (l->released || l->cancelled)
        return WT_ERR_CONFLICT;
    if (p->amount <= 0 || wt_is_blank(p->method))
        return WT_ERR_INVALID;
    if (p->amount > wt_db_layby_due(db, l))
        return WT_ERR_INVALID; /* more than is owed */
    if (!wt_date_valid(p->date))
        p->date = wt_date_today();
    WT_SET(p->layby, l->number);
    uint32_t max = 0;
    for (size_t i = 0; i < db->nlayby_payments; i++)
        if (db->layby_payments[i].id > max)
            max = db->layby_payments[i].id;
    p->id = max + 1;
    p->cancelled = false;
    wt_status st = wtp_grow((void **)&db->layby_payments, &db->caplayby_payments,
                            db->nlayby_payments + 1, sizeof *db->layby_payments);
    if (st == WT_OK)
        db->layby_payments[db->nlayby_payments++] = *p;
    return st;
}

wt_layby_payment *wt_db_layby_payment(wt_db *db, uint32_t id)
{
    for (size_t i = 0; i < db->nlayby_payments; i++)
        if (db->layby_payments[i].id == id)
            return &db->layby_payments[i];
    return NULL;
}

wt_status wt_db_cancel_layby_payment(wt_db *db, uint32_t id)
{
    wt_layby_payment *p = wt_db_layby_payment(db, id);
    if (!p)
        return WT_ERR_NOT_FOUND;
    const wt_layby *l = wt_db_layby(db, p->layby);
    if (p->cancelled)
        return WT_ERR_DUPLICATE;
    if (l && l->released)
        return WT_ERR_CONFLICT; /* the item is gone */
    p->cancelled = true;
    return WT_OK;
}

wt_status wt_db_release_layby(wt_db *db, const char *number)
{
    wt_layby *l = wt_db_layby(db, number);
    if (!l)
        return WT_ERR_NOT_FOUND;
    if (l->released || l->cancelled)
        return WT_ERR_DUPLICATE;
    if (wt_db_layby_due(db, l) > 0)
        return WT_ERR_CONFLICT;
    l->released = true;
    l->released_on = wt_date_today();
    return WT_OK;
}

wt_status wt_db_cancel_layby(wt_db *db, const char *number)
{
    wt_layby *l = wt_db_layby(db, number);
    if (!l)
        return WT_ERR_NOT_FOUND;
    if (l->released || l->cancelled)
        return WT_ERR_DUPLICATE;
    if (wt_db_layby_paid(db, l) > 0)
        return WT_ERR_CONFLICT; /* cancel (refund) the payments first */
    l->cancelled = true;
    l->cancelled_on = wt_date_today();
    wt_stock_item *s = l->stock_no[0] ? wt_db_stock(db, l->stock_no) : NULL;
    if (s)
        s->quantity++; /* back in stock */
    return WT_OK;
}
