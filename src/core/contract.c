/* Bookr - service contracts: validation and state. */
#include "contract.h"

#include <stdio.h>
#include <string.h>

static bool text_ok(const char *s)
{
    for (; *s; s++)
        if (*s == '\t' || *s == '\n' || *s == '\r')
            return false;
    return true;
}

wt_status wt_contract_validate(const wt_contract *c)
{
    if (!c->customer_no || !c->description[0] || !text_ok(c->description) ||
        !text_ok(c->notes) || !wt_date_valid(c->start) || !wt_date_valid(c->end) ||
        wt_date_compare(c->start, c->end) > 0 || c->fee < 0 || c->labour_bp < 0 ||
        c->labour_bp > 10000 || c->parts_bp < 0 || c->parts_bp > 10000)
        return WT_ERR_INVALID;
    if (c->cancelled && !wt_date_valid(c->cancelled_on))
        return WT_ERR_INVALID;
    return WT_OK;
}

wt_contract_state wt_contract_state_on(const wt_contract *c, wt_date day)
{
    if (c->cancelled)
        return WT_CONTRACT_CANCELLED;
    if (wt_date_compare(day, c->start) < 0)
        return WT_CONTRACT_FUTURE;
    if (wt_date_compare(day, c->end) > 0)
        return WT_CONTRACT_EXPIRED;
    return WT_CONTRACT_ACTIVE;
}

const char *wt_contract_state_name(wt_contract_state s)
{
    switch (s) {
    case WT_CONTRACT_FUTURE: return "Not started";
    case WT_CONTRACT_ACTIVE: return "Active";
    case WT_CONTRACT_EXPIRED: return "Expired";
    case WT_CONTRACT_CANCELLED: return "Cancelled";
    }
    return "?";
}

bool wt_contract_covers(const wt_contract *c, wt_date day)
{
    if (wt_date_compare(day, c->start) < 0 || wt_date_compare(day, c->end) > 0)
        return false;
    return !c->cancelled || wt_date_compare(day, c->cancelled_on) < 0;
}

wt_status wt_contract_normalize_no(const char *in, char out[WT_CONTRACT_NO_LEN + 1])
{
    while (*in == ' ')
        in++;
    if (*in == 'C' || *in == 'c')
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
    snprintf(out, WT_CONTRACT_NO_LEN + 1, "C%07lu", n);
    return WT_OK;
}
