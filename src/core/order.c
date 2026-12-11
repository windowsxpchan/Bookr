#include "order.h"

#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* keeps qty * cost and order totals far from overflow */
#define ORDER_COST_MAX INT64_C(100000000000)

void wt_order_init(wt_order *o)
{
    memset(o, 0, sizeof *o);
}

void wt_order_free(wt_order *o)
{
    free(o->lines);
    o->lines = NULL;
    o->nlines = o->caplines = 0;
}

wt_status wt_order_normalize_no(const char *in, char out[WT_ORDER_NO_LEN + 1])
{
    while (*in == ' ')
        in++;
    if (*in == 'P' || *in == 'p')
        in++;
    size_t len = strlen(in);
    while (len && in[len - 1] == ' ')
        len--;
    if (len == 0 || len > 7)
        return WT_ERR_INVALID;
    unsigned long n = 0;
    for (size_t i = 0; i < len; i++) {
        if (in[i] < '0' || in[i] > '9')
            return WT_ERR_INVALID;
        n = n * 10 + (unsigned long)(in[i] - '0');
    }
    if (n == 0)
        return WT_ERR_INVALID;
    snprintf(out, WT_ORDER_NO_LEN + 1, "P%07lu", n);
    return WT_OK;
}

wt_status wt_order_line_validate(const wt_order_line *l)
{
    if (!wt_stock_number_valid(l->stock_no) || l->qty < 1 || l->qty > 1000000 ||
        l->received < 0 || l->received > l->qty || l->cost < 0 || l->cost > ORDER_COST_MAX)
        return WT_ERR_INVALID;
    if (wt_date_is_set(l->received_on) && !wt_date_valid(l->received_on))
        return WT_ERR_INVALID;
    return WT_OK;
}

wt_status wt_order_validate(const wt_order *o)
{
    char norm[WT_ORDER_NO_LEN + 1];
    if (wt_order_normalize_no(o->number, norm) != WT_OK || strcmp(norm, o->number) != 0)
        return WT_ERR_INVALID;
    if (o->supplier_no == 0 || !wt_date_valid(o->created))
        return WT_ERR_INVALID;
    for (size_t i = 0; i < o->nlines; i++) {
        if (wt_order_line_validate(&o->lines[i]) != WT_OK)
            return WT_ERR_INVALID;
        for (size_t k = 0; k < i; k++)
            if (strcmp(o->lines[k].stock_no, o->lines[i].stock_no) == 0)
                return WT_ERR_INVALID; /* one line per item */
    }
    return WT_OK;
}

wt_order_state wt_order_state_of(const wt_order *o)
{
    if (o->nlines == 0)
        return WT_ORDER_EMPTY;
    bool any = false, all = true;
    for (size_t i = 0; i < o->nlines; i++) {
        any = any || o->lines[i].received > 0;
        all = all && o->lines[i].received >= o->lines[i].qty;
    }
    return all ? WT_ORDER_COMPLETE : any ? WT_ORDER_PART : WT_ORDER_OPEN;
}

const char *wt_order_state_name(wt_order_state s)
{
    switch (s) {
    case WT_ORDER_EMPTY: return "Empty";
    case WT_ORDER_OPEN: return "Ordered";
    case WT_ORDER_PART: return "Part received";
    case WT_ORDER_COMPLETE: return "Complete";
    }
    return "?";
}

wt_cents wt_order_total(const wt_order *o)
{
    wt_cents t = 0;
    for (size_t i = 0; i < o->nlines; i++)
        t += o->lines[i].qty * o->lines[i].cost;
    return t;
}
