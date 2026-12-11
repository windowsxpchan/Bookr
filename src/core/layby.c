/* Bookr - lay-by rules. */
#include "layby.h"

#include "strutil.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

wt_status wt_layby_validate(const wt_layby *l)
{
    if (l->customer_no == 0 || wt_is_blank(l->description) || l->price <= 0 ||
        !wt_date_valid(l->created) || (l->released && l->cancelled) ||
        (l->released && !wt_date_valid(l->released_on)) ||
        (l->cancelled && !wt_date_valid(l->cancelled_on)))
        return WT_ERR_INVALID;
    return WT_OK;
}

wt_layby_state wt_layby_state_of(const wt_layby *l)
{
    return l->cancelled ? WT_LAYBY_CANCELLED : l->released ? WT_LAYBY_RELEASED : WT_LAYBY_OPEN;
}

const char *wt_layby_state_name(wt_layby_state s)
{
    switch (s) {
    case WT_LAYBY_OPEN: return "Open";
    case WT_LAYBY_RELEASED: return "Released";
    case WT_LAYBY_CANCELLED: return "Cancelled";
    }
    return "";
}

wt_status wt_layby_normalize_no(const char *in, char out[WT_LAYBY_NO_LEN + 1])
{
    while (isspace((unsigned char)*in))
        in++;
    if (*in == 'L' || *in == 'l')
        in++;
    if (!*in)
        return WT_ERR_INVALID;
    char *end;
    unsigned long n = strtoul(in, &end, 10);
    while (isspace((unsigned char)*end))
        end++;
    if (*end || n == 0 || n > 9999999UL || !isdigit((unsigned char)*in))
        return WT_ERR_INVALID;
    snprintf(out, WT_LAYBY_NO_LEN + 1, "L%07lu", n);
    return WT_OK;
}
