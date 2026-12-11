/* Bookr - suppliers and stock orders in the data folder:
 * suppliers.tsv, orders.tsv and order_lines.tsv. */
#include "db_priv.h"

#include "numbering.h"
#include "strutil.h"
#include "tsv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ load */

wt_status wtp_supplier_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    wt_supplier s;
    if (wtp_parse_person(f, n, &s) != WT_OK)
        return WT_ERR_PARSE;
    if (wt_db_supplier(db, s.number))
        return WT_ERR_DUPLICATE;
    wt_status st = wtp_grow((void **)&db->suppliers, &db->capsuppliers, db->nsuppliers + 1,
                            sizeof *db->suppliers);
    if (st == WT_OK)
        db->suppliers[db->nsuppliers++] = s;
    return st;
}

/* number, supplier, created, notes */
wt_status wtp_order_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 4)
        return WT_ERR_PARSE;
    wt_order o;
    wt_order_init(&o);
    if (!WT_SET(o.number, f[0]) || wtp_parse_u32(f[1], &o.supplier_no) != WT_OK ||
        wt_date_parse(f[2], &o.created) != WT_OK || !WT_SET(o.notes, f[3]) ||
        wt_order_validate(&o) != WT_OK)
        return WT_ERR_PARSE;
    if (wt_db_order(db, o.number))
        return WT_ERR_DUPLICATE;
    wt_status st =
        wtp_grow((void **)&db->orders, &db->caporders, db->norders + 1, sizeof *db->orders);
    if (st == WT_OK)
        db->orders[db->norders++] = o;
    return st;
}

/* order, stock no, description, supplier code, qty, received, cost,
 * received on */
wt_status wtp_order_line_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 8)
        return WT_ERR_PARSE;
    wt_order *o = wt_db_order(db, f[0]);
    if (!o)
        return WT_ERR_PARSE; /* a line without its order */
    wt_order_line l = {0};
    if (!WT_SET(l.stock_no, f[1]) || wtp_parse_i64(f[4], &l.qty) != WT_OK ||
        wtp_parse_i64(f[5], &l.received) != WT_OK || wtp_parse_i64(f[6], &l.cost) != WT_OK ||
        (f[7][0] && wt_date_parse(f[7], &l.received_on) != WT_OK))
        return WT_ERR_PARSE;
    WT_SET(l.description, f[2]);
    WT_SET(l.supplier_code, f[3]);
    if (wt_order_line_validate(&l) != WT_OK)
        return WT_ERR_PARSE;
    for (size_t i = 0; i < o->nlines; i++)
        if (strcmp(o->lines[i].stock_no, l.stock_no) == 0)
            return WT_ERR_DUPLICATE;
    wt_status st = wtp_grow((void **)&o->lines, &o->caplines, o->nlines + 1, sizeof *o->lines);
    if (st == WT_OK)
        o->lines[o->nlines++] = l;
    return st;
}

/* ------------------------------------------------------------------ save */

wt_status wtp_save_suppliers(FILE *fp, const wt_db *db)
{
    return wtp_save_people(fp, "bookr-suppliers", db->suppliers, db->nsuppliers);
}

wt_status wtp_save_orders(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-orders", WT_FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->norders; i++) {
        const wt_order *o = &db->orders[i];
        char sup[16], created[11];
        snprintf(sup, sizeof sup, "%u", (unsigned)o->supplier_no);
        wt_date_format(o->created, created);
        const char *row[] = {o->number, sup, created, o->notes};
        st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
    }
    return st;
}

wt_status wtp_save_order_lines(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-order-lines", WT_FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->norders; i++) {
        const wt_order *o = &db->orders[i];
        for (size_t k = 0; st == WT_OK && k < o->nlines; k++) {
            const wt_order_line *l = &o->lines[k];
            char qty[24], rec[24], cost[24], on[11] = "";
            snprintf(qty, sizeof qty, "%lld", (long long)l->qty);
            snprintf(rec, sizeof rec, "%lld", (long long)l->received);
            snprintf(cost, sizeof cost, "%lld", (long long)l->cost);
            if (wt_date_is_set(l->received_on))
                wt_date_format(l->received_on, on);
            const char *row[] = {o->number, l->stock_no, l->description, l->supplier_code,
                                 qty, rec, cost, on};
            st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
        }
    }
    return st;
}

/* ------------------------------------------------------------- suppliers */

wt_supplier *wt_db_supplier(wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->nsuppliers; i++)
        if (db->suppliers[i].number == number)
            return &db->suppliers[i];
    return NULL;
}

wt_status wt_db_add_supplier(wt_db *db, wt_supplier *s)
{
    if (s->number == 0) {
        uint32_t max = 0;
        for (size_t i = 0; i < db->nsuppliers; i++)
            if (db->suppliers[i].number > max)
                max = db->suppliers[i].number;
        if (max == UINT32_MAX)
            return WT_ERR_INVALID;
        s->number = max + 1;
    } else if (wt_db_supplier(db, s->number)) {
        return WT_ERR_DUPLICATE;
    }
    wt_status st = wt_customer_validate(s);
    if (st == WT_OK)
        st = wtp_grow((void **)&db->suppliers, &db->capsuppliers, db->nsuppliers + 1,
                      sizeof *db->suppliers);
    if (st == WT_OK)
        db->suppliers[db->nsuppliers++] = *s;
    return st;
}

wt_status wt_db_update_supplier(wt_db *db, const wt_supplier *s)
{
    wt_supplier *cur = wt_db_supplier(db, s->number);
    if (!cur)
        return WT_ERR_NOT_FOUND;
    wt_status st = wt_customer_validate(s);
    if (st == WT_OK)
        *cur = *s;
    return st;
}

wt_status wt_db_remove_supplier(wt_db *db, uint32_t number)
{
    wt_supplier *s = wt_db_supplier(db, number);
    if (!s)
        return WT_ERR_NOT_FOUND;
    for (size_t i = 0; i < db->norders; i++)
        if (db->orders[i].supplier_no == number)
            return WT_ERR_CONFLICT;
    size_t idx = (size_t)(s - db->suppliers);
    memmove(s, s + 1, (db->nsuppliers - idx - 1) * sizeof *s);
    db->nsuppliers--;
    return WT_OK;
}

size_t wt_db_find_suppliers(const wt_db *db, const char *query, wt_supplier_fn fn, void *ctx)
{
    size_t n = 0;
    for (size_t i = 0; i < db->nsuppliers; i++) {
        if (!*query || wt_customer_matches(&db->suppliers[i], query)) {
            fn(&db->suppliers[i], ctx);
            n++;
        }
    }
    return n;
}

/* ---------------------------------------------------------------- orders */

wt_order *wt_db_order(wt_db *db, const char *number)
{
    char norm[WT_ORDER_NO_LEN + 1];
    if (wt_order_normalize_no(number, norm) != WT_OK)
        return NULL;
    for (size_t i = 0; i < db->norders; i++)
        if (strcmp(db->orders[i].number, norm) == 0)
            return &db->orders[i];
    return NULL;
}

wt_status wt_db_add_order(wt_db *db, wt_order *o)
{
    if (!wt_db_supplier(db, o->supplier_no))
        return WT_ERR_NOT_FOUND;
    if (!wt_date_is_set(o->created))
        o->created = wt_date_today();
    wt_status st;
    if (o->number[0] == '\0') {
        do {
            if ((st = wt_next_order_no(db->dir, o->number)) != WT_OK)
                return st;
        } while (wt_db_order(db, o->number));
    } else {
        char norm[WT_ORDER_NO_LEN + 1];
        if (wt_order_normalize_no(o->number, norm) != WT_OK)
            return WT_ERR_INVALID;
        memcpy(o->number, norm, sizeof norm);
        if (wt_db_order(db, norm))
            return WT_ERR_DUPLICATE;
    }
    if ((st = wt_order_validate(o)) != WT_OK)
        return st;
    if ((st = wtp_grow((void **)&db->orders, &db->caporders, db->norders + 1,
                       sizeof *db->orders)) != WT_OK)
        return st;
    db->orders[db->norders++] = *o; /* takes ownership of the lines */
    o->lines = NULL;
    o->nlines = o->caplines = 0;
    return WT_OK;
}

wt_status wt_db_remove_order(wt_db *db, const char *number)
{
    wt_order *o = wt_db_order(db, number);
    if (!o)
        return WT_ERR_NOT_FOUND;
    for (size_t i = 0; i < o->nlines; i++)
        if (o->lines[i].received > 0)
            return WT_ERR_CONFLICT;
    wt_order_free(o);
    size_t idx = (size_t)(o - db->orders);
    memmove(o, o + 1, (db->norders - idx - 1) * sizeof *o);
    db->norders--;
    return WT_OK;
}

const char *wt_db_last_supplier_code(const wt_db *db, uint32_t supplier_no,
                                     const char *stock_no)
{
    const char *code = NULL;
    wt_date when = {0, 0, 0};
    for (size_t i = 0; i < db->norders; i++) {
        const wt_order *o = &db->orders[i];
        if (o->supplier_no != supplier_no)
            continue;
        for (size_t k = 0; k < o->nlines; k++) {
            const wt_order_line *l = &o->lines[k];
            /* the latest order wins; on the same day, the later one in the file */
            if (strcmp(l->stock_no, stock_no) == 0 && l->supplier_code[0] &&
                (!code || wt_date_compare(o->created, when) >= 0)) {
                code = l->supplier_code;
                when = o->created;
            }
        }
    }
    return code;
}

wt_status wt_db_order_add_item(wt_db *db, wt_order *o, const char *stock_no, int64_t qty,
                               wt_cents cost, const char *code)
{
    const wt_stock_item *s = wt_db_stock(db, stock_no);
    if (!s)
        return WT_ERR_NOT_FOUND;
    for (size_t i = 0; i < o->nlines; i++)
        if (strcmp(o->lines[i].stock_no, s->number) == 0)
            return WT_ERR_DUPLICATE;
    wt_order_line l = {0};
    WT_SET(l.stock_no, s->number);
    WT_SET(l.description, s->description);
    l.qty = qty > 0 ? qty : s->order_qty > 0 ? s->order_qty : 1;
    l.cost = cost >= 0 ? cost : s->cost;
    if (!code)
        code = wt_db_last_supplier_code(db, o->supplier_no, s->number);
    if (!WT_SET(l.supplier_code, code ? code : s->number))
        return WT_ERR_INVALID;
    wt_status st = wt_order_line_validate(&l);
    if (st == WT_OK)
        st = wtp_grow((void **)&o->lines, &o->caplines, o->nlines + 1, sizeof *o->lines);
    if (st == WT_OK)
        o->lines[o->nlines++] = l;
    return st;
}

wt_status wt_db_order_set_line(wt_db *db, wt_order *o, size_t index, int64_t qty,
                               wt_cents cost, const char *code)
{
    (void)db;
    if (index >= o->nlines)
        return WT_ERR_NOT_FOUND;
    wt_order_line l = o->lines[index];
    l.qty = qty;
    l.cost = cost;
    if (code && !WT_SET(l.supplier_code, code))
        return WT_ERR_INVALID;
    wt_status st = wt_order_line_validate(&l);
    if (st == WT_OK)
        o->lines[index] = l;
    return st;
}

wt_status wt_db_order_remove_line(wt_db *db, wt_order *o, size_t index)
{
    (void)db;
    if (index >= o->nlines)
        return WT_ERR_NOT_FOUND;
    if (o->lines[index].received > 0)
        return WT_ERR_CONFLICT;
    memmove(&o->lines[index], &o->lines[index + 1],
            (o->nlines - index - 1) * sizeof *o->lines);
    o->nlines--;
    return WT_OK;
}

static wt_status apply_price(wt_stock_item *s, wt_cents cost, wt_price_rule price)
{
    switch (price.kind) {
    case WT_PRICE_KEEP: return WT_OK;
    case WT_PRICE_SET:
        if (price.value < 0 && price.value != WT_PRICE_FLEXIBLE)
            return WT_ERR_INVALID;
        s->price = price.value;
        return WT_OK;
    case WT_PRICE_MARKUP:
        if (price.value < 0 || price.value > 10000000)
            return WT_ERR_INVALID;
        s->price = wt_stock_markup_price(cost, price.value);
        return WT_OK;
    }
    return WT_ERR_INVALID;
}

wt_status wt_db_order_receive(wt_db *db, wt_order *o, size_t index, int64_t qty,
                              wt_cents cost, wt_price_rule price, wt_date today)
{
    if (index >= o->nlines)
        return WT_ERR_NOT_FOUND;
    wt_order_line *l = &o->lines[index];
    int64_t left = l->qty - l->received;
    if (qty <= 0)
        qty = left;
    if (qty <= 0 || qty > left)
        return WT_ERR_INVALID;
    if (cost < 0)
        cost = l->cost;
    wt_stock_item *s = wt_db_stock(db, l->stock_no);
    if (!s)
        return WT_ERR_NOT_FOUND;
    wt_stock_item copy = *s;
    copy.cost = cost;
    wt_status st = apply_price(&copy, cost, price);
    if (st != WT_OK)
        return st;
    copy.quantity += qty;
    if ((st = wt_stock_validate(&copy)) != WT_OK)
        return st;
    *s = copy;
    l->received += qty;
    l->cost = cost;
    l->received_on = today;
    return WT_OK;
}

wt_status wt_db_order_receive_all(wt_db *db, wt_order *o, wt_price_rule price, wt_date today,
                                  size_t *count)
{
    size_t n = 0;
    wt_status st = WT_OK;
    for (size_t i = 0; i < o->nlines && st == WT_OK; i++) {
        if (o->lines[i].received >= o->lines[i].qty)
            continue;
        if (!wt_db_stock(db, o->lines[i].stock_no))
            continue; /* the item was removed: nothing to add it to */
        st = wt_db_order_receive(db, o, i, 0, -1, price, today);
        n += st == WT_OK;
    }
    if (count)
        *count = n;
    return st;
}

size_t wt_db_find_orders(const wt_db *db, const char *query, wt_order_fn fn, void *ctx)
{
    size_t n = 0;
    char norm[WT_ORDER_NO_LEN + 1];
    bool by_no = *query && wt_order_normalize_no(query, norm) == WT_OK;
    for (size_t i = 0; i < db->norders; i++) {
        const wt_order *o = &db->orders[i];
        bool hit = !*query || (by_no && strcmp(norm, o->number) == 0);
        for (size_t k = 0; !hit && k < db->nsuppliers; k++)
            hit = db->suppliers[k].number == o->supplier_no &&
                  wt_icontains(db->suppliers[k].name, query);
        for (size_t k = 0; !hit && k < o->nlines; k++)
            hit = wt_icontains(o->lines[k].description, query) ||
                  wt_icontains(o->lines[k].stock_no, query) ||
                  wt_icontains(o->lines[k].supplier_code, query);
        if (hit) {
            fn(o, ctx);
            n++;
        }
    }
    return n;
}
