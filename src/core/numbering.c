#include "numbering.h"

#include "tsv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WT_TICKET_MAX 99999999u
#define WT_SALE_MAX 9999999u   /* "M" + 7 digits */
#define WT_STOCK_AUTO_MAX 999999u

/* Counter keys in counter.tsv, in file order. */
enum { C_TICKET, C_CUSTOMER, C_SALE, C_STOCK, C_QUOTE, C_ORDER, C_COUNT };
static const char *const KEYS[C_COUNT] = {"ticket", "customer", "sale", "stock", "quote",
                                          "order"};

typedef struct {
    uint32_t next[C_COUNT];
} counters;

static wt_status parse_u32(const char *s, uint32_t *out)
{
    char *end;
    unsigned long long v = strtoull(s, &end, 10);
    if (!*s || *end || v > UINT32_MAX)
        return WT_ERR_PARSE;
    *out = (uint32_t)v;
    return WT_OK;
}

static wt_status counter_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    counters *c = ctx;
    if (n < 2)
        return WT_ERR_PARSE;
    for (size_t k = 0; k < C_COUNT; k++) {
        if (strcmp(f[0], KEYS[k]) == 0)
            return parse_u32(f[1], &c->next[k]);
    }
    return WT_OK; /* unknown keys are ignored for forward compatibility */
}

static wt_status write_counters(const char *path, const counters *c)
{
    wt_atomic_file af;
    wt_status st = wt_atomic_open(&af, path);
    if (st != WT_OK)
        return st;
    st = wt_tsv_write_header(af.fp, "bookr-counter", 1);
    for (size_t k = 0; k < C_COUNT && st == WT_OK; k++) {
        char v[16];
        snprintf(v, sizeof v, "%u", (unsigned)c->next[k]);
        const char *row[] = {KEYS[k], v};
        st = wt_tsv_write_row(af.fp, row, 2);
    }
    if (st != WT_OK) {
        wt_atomic_abort(&af);
        return st;
    }
    return wt_atomic_commit(&af);
}

/* Lock, read, let fn modify, write back. */
static wt_status update_counters(const char *dir, void (*fn)(counters *, void *), void *arg)
{
    char *path = wt_path_join(dir, "counter.tsv");
    if (!path)
        return WT_ERR_NOMEM;
    wt_lock lk;
    wt_status st = wt_lock_acquire(&lk, path, 5000);
    if (st == WT_OK) {
        counters c = {{1, 1, 1, 1, 1, 1}};
        st = wt_tsv_read(path, counter_row, &c);
        if (st == WT_OK) {
            fn(&c, arg);
            st = write_counters(path, &c);
        }
        wt_lock_release(&lk);
    }
    free(path);
    return st;
}

typedef struct {
    size_t which;
    uint32_t max;
    uint32_t value;
} take_args;

static void take(counters *c, void *arg)
{
    take_args *t = arg;
    uint32_t *n = &c->next[t->which];
    if (*n == 0 || *n > t->max)
        *n = 1; /* wrap rather than overflow the field width */
    t->value = (*n)++;
}

static wt_status take_next(const char *dir, size_t which, uint32_t max, uint32_t *out)
{
    take_args t = {which, max, 0};
    wt_status st = update_counters(dir, take, &t);
    if (st == WT_OK)
        *out = t.value;
    return st;
}

wt_status wt_next_ticket_no(const char *dir, char out[WT_TICKET_NO_LEN + 1])
{
    uint32_t n;
    wt_status st = take_next(dir, C_TICKET, WT_TICKET_MAX, &n);
    if (st == WT_OK)
        snprintf(out, WT_TICKET_NO_LEN + 1, "%08u", (unsigned)n);
    return st;
}

wt_status wt_next_sale_no(const char *dir, char out[WT_TICKET_NO_LEN + 1])
{
    uint32_t n;
    wt_status st = take_next(dir, C_SALE, WT_SALE_MAX, &n);
    if (st == WT_OK)
        snprintf(out, WT_TICKET_NO_LEN + 1, "M%07u", (unsigned)n);
    return st;
}

wt_status wt_next_customer_no(const char *dir, uint32_t *out)
{
    return take_next(dir, C_CUSTOMER, UINT32_MAX - 1, out);
}

wt_status wt_next_stock_no(const char *dir, char out[WT_STOCK_NO_LEN + 1])
{
    uint32_t n;
    wt_status st = take_next(dir, C_STOCK, WT_STOCK_AUTO_MAX, &n);
    if (st == WT_OK)
        snprintf(out, WT_STOCK_NO_LEN + 1, "%06u", (unsigned)n);
    return st;
}

typedef struct {
    uint32_t min_ticket, min_customer;
} bump_args;

static void bump(counters *c, void *arg)
{
    const bump_args *b = arg;
    if (b->min_ticket && b->min_ticket < WT_TICKET_MAX && c->next[C_TICKET] <= b->min_ticket)
        c->next[C_TICKET] = b->min_ticket + 1;
    if (b->min_customer && b->min_customer < UINT32_MAX - 1 &&
        c->next[C_CUSTOMER] <= b->min_customer)
        c->next[C_CUSTOMER] = b->min_customer + 1;
}

wt_status wt_counter_bump(const char *dir, uint32_t min_ticket, uint32_t min_customer)
{
    bump_args b = {min_ticket, min_customer};
    return update_counters(dir, bump, &b);
}

wt_status wt_next_quote_no(const char *dir, char out[WT_TICKET_NO_LEN + 1])
{
    uint32_t n;
    wt_status st = take_next(dir, C_QUOTE, WT_SALE_MAX, &n);
    if (st == WT_OK)
        snprintf(out, WT_TICKET_NO_LEN + 1, "Q%07u", (unsigned)n);
    return st;
}

wt_status wt_next_order_no(const char *dir, char out[WT_TICKET_NO_LEN + 1])
{
    uint32_t n;
    wt_status st = take_next(dir, C_ORDER, WT_SALE_MAX, &n);
    if (st == WT_OK)
        snprintf(out, WT_TICKET_NO_LEN + 1, "P%07u", (unsigned)n);
    return st;
}
