#include "quote.h"

#include "strutil.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WT_QUOTE_MAX 9999999u /* "Q" + 7 digits */

void wt_quote_init(wt_quote *q)
{
    memset(q, 0, sizeof *q);
    wt_ticket_init(&q->t);
}

void wt_quote_free(wt_quote *q)
{
    wt_ticket_free(&q->t);
}

wt_status wt_quote_normalize_no(const char *in, char out[WT_TICKET_NO_LEN + 1])
{
    if (in[0] == 'Q' || in[0] == 'q')
        in++;
    size_t n = strlen(in);
    if (n == 0 || n > 7 || !wt_all_digits(in))
        return WT_ERR_INVALID;
    unsigned long v = strtoul(in, NULL, 10);
    if (v == 0 || v > WT_QUOTE_MAX)
        return WT_ERR_INVALID;
    snprintf(out, WT_TICKET_NO_LEN + 1, "Q%07lu", v);
    return WT_OK;
}

wt_status wt_quote_validate(const wt_quote *q)
{
    char norm[WT_TICKET_NO_LEN + 1];
    if (wt_quote_normalize_no(q->t.number, norm) != WT_OK || strcmp(norm, q->t.number) != 0)
        return WT_ERR_INVALID;
    if (q->t.customer_no == WT_WALK_IN || q->t.sale || q->t.closed)
        return WT_ERR_INVALID;
    if (wt_date_is_set(q->valid_until) && !wt_date_valid(q->valid_until))
        return WT_ERR_INVALID;
    if (q->ticket_no[0]) {
        if (wt_ticket_normalize_no(q->ticket_no, norm) != WT_OK || strcmp(norm, q->ticket_no) != 0)
            return WT_ERR_INVALID;
    }
    for (size_t i = 0; i < q->t.ncharges; i++)
        if (q->t.charges[i].inventory)
            return WT_ERR_INVALID; /* quotes never hold stock */
    return wt_ticket_validate(&q->t);
}

wt_quote_state wt_quote_state_of(const wt_quote *q, wt_date today)
{
    if (q->ticket_no[0])
        return WT_QUOTE_CONVERTED;
    if (q->declined)
        return WT_QUOTE_DECLINED;
    if (wt_date_is_set(q->valid_until) && wt_date_compare(q->valid_until, today) < 0)
        return WT_QUOTE_EXPIRED;
    return WT_QUOTE_OPEN;
}

const char *wt_quote_state_name(wt_quote_state s)
{
    switch (s) {
    case WT_QUOTE_OPEN: return "Open";
    case WT_QUOTE_EXPIRED: return "Expired";
    case WT_QUOTE_DECLINED: return "Declined";
    case WT_QUOTE_CONVERTED: return "Converted";
    }
    return "?";
}
