#include "stock.h"

#include "strutil.h"

#include <string.h>

void wt_stock_init(wt_stock_item *s)
{
    memset(s, 0, sizeof *s);
    s->price = WT_PRICE_FLEXIBLE;
    s->taxable = true;
    s->web = true;
}

bool wt_stock_number_valid(const char *number)
{
    size_t n = strlen(number);
    if (n == 0 || n > WT_STOCK_NO_LEN)
        return false;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)number[i];
        /* printable ASCII, and none of the characters that are unsafe in a
         * file name or an HTML attribute */
        if (c <= ' ' || c > '~' || strchr("\"'<>&/\\:*?|", c))
            return false;
    }
    return true;
}

wt_status wt_stock_validate(const wt_stock_item *s)
{
    if (!wt_stock_number_valid(s->number) || wt_is_blank(s->description))
        return WT_ERR_INVALID;
    if (s->cost < 0 || (s->price < 0 && s->price != WT_PRICE_FLEXIBLE) || s->reorder_level < 0 ||
        s->order_qty < 0 || s->order_qty > 1000000)
        return WT_ERR_INVALID;
    return WT_OK;
}

bool wt_stock_matches(const wt_stock_item *s, const char *query)
{
    if (!*query)
        return false;
    return wt_istarts_with(s->number, query) || wt_icontains(s->description, query) ||
           wt_icontains(s->category, query);
}

wt_cents wt_stock_markup_price(wt_cents cost, int64_t markup_bp)
{
    return cost + wt_apply_bp(cost, markup_bp);
}
