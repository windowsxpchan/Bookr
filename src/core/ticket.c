#include "ticket.h"

#include "strutil.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

void wt_ticket_init(wt_ticket *t)
{
    memset(t, 0, sizeof *t);
    t->collect_time = -1;
    t->received_time = -1;
    t->approval_time = -1;
}

void wt_ticket_free(wt_ticket *t)
{
    free(t->charges);
    t->charges = NULL;
    t->ncharges = t->capcharges = 0;
}

wt_status wt_ticket_copy(wt_ticket *dst, const wt_ticket *src)
{
    *dst = *src;
    dst->charges = NULL;
    dst->ncharges = dst->capcharges = 0;
    if (src->ncharges == 0)
        return WT_OK;
    dst->charges = malloc(src->ncharges * sizeof *dst->charges);
    if (!dst->charges)
        return WT_ERR_NOMEM;
    memcpy(dst->charges, src->charges, src->ncharges * sizeof *dst->charges);
    dst->ncharges = dst->capcharges = src->ncharges;
    return WT_OK;
}

wt_status wt_ticket_normalize_no(const char *in, char out[WT_TICKET_NO_LEN + 1])
{
    size_t n = strlen(in);
    if (n == 0 || n > WT_TICKET_NO_LEN)
        return WT_ERR_INVALID;
    for (size_t i = 0; i < n; i++) {
        if (!isalnum((unsigned char)in[i]))
            return WT_ERR_INVALID;
    }
    if (wt_all_digits(in)) {
        memset(out, '0', WT_TICKET_NO_LEN - n);
        memcpy(out + WT_TICKET_NO_LEN - n, in, n);
    } else {
        if (n != WT_TICKET_NO_LEN)
            return WT_ERR_INVALID; /* custom numbers must be 8 characters */
        for (size_t i = 0; i < n; i++)
            out[i] = (char)toupper((unsigned char)in[i]);
    }
    out[WT_TICKET_NO_LEN] = '\0';
    return WT_OK;
}

wt_status wt_ticket_validate(const wt_ticket *t)
{
    char norm[WT_TICKET_NO_LEN + 1];
    if (wt_ticket_normalize_no(t->number, norm) != WT_OK || strcmp(norm, t->number) != 0)
        return WT_ERR_INVALID;
    if ((t->customer_no == WT_WALK_IN && !t->sale) || wt_is_blank(t->description))
        return WT_ERR_INVALID;
    if (!wt_date_valid(t->received))
        return WT_ERR_INVALID;
    if (wt_date_is_set(t->collect_date) && !wt_date_valid(t->collect_date))
        return WT_ERR_INVALID;
    if (t->deposit < 0 || t->discount < 0 || t->estimate < 0 || t->approval_amount < 0)
        return WT_ERR_INVALID;
    return WT_OK;
}

static wt_status validate_charge(const wt_charge *c)
{
    if (wt_is_blank(c->description) || c->quantity <= 0 || c->unit < 0)
        return WT_ERR_INVALID;
    if (c->inventory && c->kind != WT_CHARGE_STOCK)
        return WT_ERR_INVALID;
    switch (c->kind) {
    case WT_CHARGE_LABOUR_HOURLY:
    case WT_CHARGE_LABOUR_FLAT:
        return (c->discount_bp >= 0 && c->discount_bp <= 10000) ? WT_OK : WT_ERR_INVALID;
    case WT_CHARGE_STOCK:
        if (c->inventory && !c->stock_no[0])
            return WT_ERR_INVALID;
        return (c->discount_bp >= 0 && c->discount_bp <= 10000) ? WT_OK : WT_ERR_INVALID;
    case WT_CHARGE_PERCENT:
        return c->quantity <= 100000 ? WT_OK : WT_ERR_INVALID; /* <= 1000% */
    }
    return WT_ERR_INVALID;
}

wt_status wt_ticket_add_charge(wt_ticket *t, const wt_charge *c)
{
    wt_status st = validate_charge(c);
    if (st != WT_OK)
        return st;
    if (t->ncharges == t->capcharges) {
        size_t cap = t->capcharges ? t->capcharges * 2 : 4;
        wt_charge *p = realloc(t->charges, cap * sizeof *p);
        if (!p)
            return WT_ERR_NOMEM;
        t->charges = p;
        t->capcharges = cap;
    }
    t->charges[t->ncharges++] = *c;
    return WT_OK;
}

wt_status wt_ticket_remove_charge(wt_ticket *t, size_t index)
{
    if (index >= t->ncharges)
        return WT_ERR_NOT_FOUND;
    memmove(&t->charges[index], &t->charges[index + 1],
            (t->ncharges - index - 1) * sizeof *t->charges);
    t->ncharges--;
    return WT_OK;
}

wt_cents wt_charge_amount(const wt_charge *c)
{
    switch (c->kind) {
    case WT_CHARGE_LABOUR_HOURLY: {
        wt_cents base = wt_mul_div_round(c->unit, c->quantity, 60);
        return c->discount_bp ? wt_mul_div_round(base, 10000 - c->discount_bp, 10000) : base;
    }
    case WT_CHARGE_LABOUR_FLAT: {
        wt_cents base = c->unit * c->quantity;
        return c->discount_bp ? wt_mul_div_round(base, 10000 - c->discount_bp, 10000) : base;
    }
    case WT_CHARGE_STOCK:
        return wt_mul_div_round(c->unit * c->quantity, 10000 - c->discount_bp, 10000);
    case WT_CHARGE_PERCENT:
        return 0; /* depends on the other lines; see wt_ticket_totals */
    }
    return 0;
}

wt_totals wt_ticket_totals(const wt_ticket *t, int64_t tax_rate_bp)
{
    wt_totals r = {0};
    wt_cents taxable = 0;

    for (size_t i = 0; i < t->ncharges; i++) {
        const wt_charge *c = &t->charges[i];
        if (c->kind == WT_CHARGE_PERCENT)
            continue;
        wt_cents amt = wt_charge_amount(c);
        if (c->kind == WT_CHARGE_STOCK)
            r.stock += amt;
        else
            r.labour += amt;
        if (c->taxable)
            taxable += amt;
    }
    for (size_t i = 0; i < t->ncharges; i++) {
        const wt_charge *c = &t->charges[i];
        if (c->kind != WT_CHARGE_PERCENT)
            continue;
        wt_cents basis = r.labour + (c->percent_incl_stock ? r.stock : 0);
        wt_cents amt = wt_apply_bp(basis, c->quantity);
        r.percent += amt;
        if (c->taxable)
            taxable += amt;
    }

    r.subtotal = r.labour + r.stock + r.percent;
    r.tax = wt_apply_bp(taxable, tax_rate_bp);
    r.discount = t->discount;
    r.total = r.subtotal + r.tax - r.discount;
    r.deposit = t->deposit;
    r.balance = r.total - r.deposit;
    return r;
}

bool wt_ticket_matches(const wt_ticket *t, const char *query)
{
    if (!*query)
        return false;
    char norm[WT_TICKET_NO_LEN + 1];
    if (wt_ticket_normalize_no(query, norm) == WT_OK && strcmp(norm, t->number) == 0)
        return true;
    return wt_istarts_with(t->description, query) || wt_istarts_with(t->manufacturer, query);
}

wt_status wt_ticket_append_note(wt_ticket *t, const char *text)
{
    size_t have = strlen(t->notes), add = strlen(text);
    size_t sep = have ? 1 : 0; /* one entry per line */
    if (have + sep + add >= sizeof t->notes)
        return WT_ERR_INVALID;
    if (sep)
        t->notes[have] = '\n';
    memcpy(t->notes + have + sep, text, add + 1);
    return WT_OK;
}

bool wt_is_account_method(const char *method)
{
    return strlen(method) == strlen(WT_POST_TO_ACCOUNT) &&
           wt_istarts_with(method, WT_POST_TO_ACCOUNT);
}

bool wt_ticket_on_account(const wt_ticket *t)
{
    return t->closed && wt_is_account_method(t->payment_method);
}

wt_cents wt_ticket_line_amount(const wt_ticket *t, size_t i)
{
    const wt_charge *c = &t->charges[i];
    if (c->kind != WT_CHARGE_PERCENT)
        return wt_charge_amount(c);
    wt_cents labour = 0, stock = 0;
    for (size_t k = 0; k < t->ncharges; k++) {
        const wt_charge *o = &t->charges[k];
        if (o->kind == WT_CHARGE_STOCK)
            stock += wt_charge_amount(o);
        else if (o->kind != WT_CHARGE_PERCENT)
            labour += wt_charge_amount(o);
    }
    return wt_apply_bp(labour + (c->percent_incl_stock ? stock : 0), c->quantity);
}

bool wt_ticket_stopped(const wt_ticket *t)
{
    return !t->closed && !t->sale && wt_status_stopped(t->status);
}

bool wt_ticket_in_progress(const wt_ticket *t)
{
    return !t->closed && !t->sale && !t->completed && wt_strcasecmp(t->status, "In progress") == 0;
}

bool wt_status_stopped(const char *status)
{
    return wt_strcasecmp(status, "Beyond Economical Repair") == 0 ||
           wt_strcasecmp(status, "Estimate declined") == 0;
}

bool wt_ticket_set_status(wt_ticket *t, const char *status)
{
    bool was = wt_status_stopped(t->status);
    if (!WT_SET(t->status, status))
        return false;
    if (wt_status_stopped(status))
        t->completed = true;
    else if (was)
        t->completed = false;
    return true;
}
