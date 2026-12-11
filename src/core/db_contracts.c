/* Bookr - service contracts in the data folder: contracts.tsv and
 * contract_payments.tsv. */
#include "db_priv.h"

#include "strutil.h"
#include "tsv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ load */

static wt_status parse_optional_date(const char *s, wt_date *out)
{
    if (!s[0]) {
        *out = (wt_date){0, 0, 0};
        return WT_OK;
    }
    return wt_date_parse(s, out);
}

/* number, customer, description, created, start, end, fee, labour bp,
 * parts bp, cancelled, cancelled on, notes */
wt_status wtp_contract_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 12)
        return WT_ERR_PARSE;
    wt_contract c = {0};
    if (wt_contract_normalize_no(f[0], c.number) != WT_OK ||
        wtp_parse_u32(f[1], &c.customer_no) != WT_OK || !WT_SET(c.description, f[2]) ||
        parse_optional_date(f[3], &c.created) != WT_OK || wt_date_parse(f[4], &c.start) != WT_OK ||
        wt_date_parse(f[5], &c.end) != WT_OK || wtp_parse_i64(f[6], &c.fee) != WT_OK ||
        wtp_parse_i64(f[7], &c.labour_bp) != WT_OK || wtp_parse_i64(f[8], &c.parts_bp) != WT_OK ||
        wtp_parse_bool(f[9], &c.cancelled) != WT_OK ||
        parse_optional_date(f[10], &c.cancelled_on) != WT_OK || !WT_SET(c.notes, f[11]) ||
        wt_contract_validate(&c) != WT_OK)
        return WT_ERR_PARSE;
    if (wt_db_contract(db, c.number))
        return WT_ERR_DUPLICATE;
    wt_status st = wtp_grow((void **)&db->contracts, &db->capcontracts, db->ncontracts + 1,
                            sizeof *db->contracts);
    if (st == WT_OK)
        db->contracts[db->ncontracts++] = c;
    return st;
}

/* id, contract, date, amount, method, cancelled */
wt_status wtp_contract_payment_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 6)
        return WT_ERR_PARSE;
    wt_contract_payment p = {0};
    if (wtp_parse_u32(f[0], &p.id) != WT_OK || !p.id ||
        wt_contract_normalize_no(f[1], p.contract) != WT_OK ||
        wt_date_parse(f[2], &p.date) != WT_OK || wtp_parse_i64(f[3], &p.amount) != WT_OK ||
        p.amount <= 0 || !WT_SET(p.method, f[4]) || wtp_parse_bool(f[5], &p.cancelled) != WT_OK)
        return WT_ERR_PARSE;
    if (!wt_db_contract(db, p.contract))
        return WT_ERR_PARSE; /* a payment for a contract that is not there */
    wt_status st = wtp_grow((void **)&db->contract_payments, &db->capcontract_payments,
                            db->ncontract_payments + 1, sizeof *db->contract_payments);
    if (st == WT_OK)
        db->contract_payments[db->ncontract_payments++] = p;
    return st;
}

/* ------------------------------------------------------------------ save */

wt_status wtp_save_contracts(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-contracts", WT_FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->ncontracts; i++) {
        const wt_contract *c = &db->contracts[i];
        char cust[16], created[11] = "", start[11], end[11], fee[24], lab[24], parts[24],
            cancelled_on[11] = "";
        snprintf(cust, sizeof cust, "%u", (unsigned)c->customer_no);
        if (wt_date_is_set(c->created))
            wt_date_format(c->created, created);
        wt_date_format(c->start, start);
        wt_date_format(c->end, end);
        snprintf(fee, sizeof fee, "%lld", (long long)c->fee);
        snprintf(lab, sizeof lab, "%lld", (long long)c->labour_bp);
        snprintf(parts, sizeof parts, "%lld", (long long)c->parts_bp);
        if (c->cancelled)
            wt_date_format(c->cancelled_on, cancelled_on);
        const char *row[] = {c->number, cust,  c->description,
                             created,   start, end,
                             fee,       lab,   parts,
                             c->cancelled ? "1" : "0", cancelled_on, c->notes};
        st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
    }
    return st;
}

wt_status wtp_save_contract_payments(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-contract-payments", WT_FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->ncontract_payments; i++) {
        const wt_contract_payment *p = &db->contract_payments[i];
        char id[16], date[11], amount[24];
        snprintf(id, sizeof id, "%u", (unsigned)p->id);
        wt_date_format(p->date, date);
        snprintf(amount, sizeof amount, "%lld", (long long)p->amount);
        const char *row[] = {id, p->contract, date, amount, p->method,
                             p->cancelled ? "1" : "0"};
        st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
    }
    return st;
}

/* ------------------------------------------------------------- contracts */

wt_contract *wt_db_contract(wt_db *db, const char *number)
{
    char no[WT_CONTRACT_NO_LEN + 1];
    if (wt_contract_normalize_no(number, no) != WT_OK)
        return NULL;
    for (size_t i = 0; i < db->ncontracts; i++)
        if (strcmp(db->contracts[i].number, no) == 0)
            return &db->contracts[i];
    return NULL;
}

bool wt_db_customer_has_contracts(const wt_db *db, uint32_t customer)
{
    for (size_t i = 0; i < db->ncontracts; i++)
        if (db->contracts[i].customer_no == customer)
            return true;
    return false;
}

wt_status wt_db_add_contract(wt_db *db, wt_contract *c)
{
    unsigned long max = 0;
    for (size_t i = 0; i < db->ncontracts; i++) {
        unsigned long n = strtoul(db->contracts[i].number + 1, NULL, 10);
        if (n > max)
            max = n;
    }
    if (max >= 9999999)
        return WT_ERR_INVALID;
    snprintf(c->number, sizeof c->number, "C%07lu", max + 1);
    if (!wt_date_is_set(c->created))
        c->created = wt_date_today();
    c->cancelled = false;
    c->cancelled_on = (wt_date){0, 0, 0};
    wt_status st = wt_contract_validate(c);
    if (st != WT_OK)
        return st;
    if (!wt_db_customer(db, c->customer_no))
        return WT_ERR_NOT_FOUND;
    if ((st = wtp_grow((void **)&db->contracts, &db->capcontracts, db->ncontracts + 1,
                       sizeof *db->contracts)) != WT_OK)
        return st;
    db->contracts[db->ncontracts++] = *c;
    return WT_OK;
}

wt_status wt_db_update_contract(wt_db *db, const wt_contract *c)
{
    wt_contract *cur = wt_db_contract(db, c->number);
    if (!cur)
        return WT_ERR_NOT_FOUND;
    if (cur->cancelled)
        return WT_ERR_CONFLICT;
    wt_contract copy = *c;
    copy.created = cur->created;
    copy.cancelled = false;
    copy.cancelled_on = (wt_date){0, 0, 0};
    wt_status st = wt_contract_validate(&copy);
    if (st != WT_OK)
        return st;
    if (!wt_db_customer(db, copy.customer_no))
        return WT_ERR_NOT_FOUND;
    if (copy.fee < wt_db_contract_paid(db, cur))
        return WT_ERR_INVALID; /* the fee cannot go below what has been paid */
    *cur = copy;
    return WT_OK;
}

wt_status wt_db_cancel_contract(wt_db *db, const char *number, wt_date day)
{
    wt_contract *c = wt_db_contract(db, number);
    if (!c)
        return WT_ERR_NOT_FOUND;
    if (c->cancelled)
        return WT_ERR_CONFLICT;
    if (!wt_date_valid(day))
        return WT_ERR_INVALID;
    c->cancelled = true;
    c->cancelled_on = day;
    return WT_OK;
}

wt_status wt_db_remove_contract(wt_db *db, const char *number)
{
    wt_contract *c = wt_db_contract(db, number);
    if (!c)
        return WT_ERR_NOT_FOUND;
    for (size_t i = 0; i < db->ncontract_payments; i++)
        if (strcmp(db->contract_payments[i].contract, c->number) == 0)
            return WT_ERR_CONFLICT;
    size_t idx = (size_t)(c - db->contracts);
    memmove(c, c + 1, (db->ncontracts - idx - 1) * sizeof *c);
    db->ncontracts--;
    return WT_OK;
}

/* -------------------------------------------------------------- payments */

wt_cents wt_db_contract_paid(const wt_db *db, const wt_contract *c)
{
    wt_cents sum = 0;
    for (size_t i = 0; i < db->ncontract_payments; i++) {
        const wt_contract_payment *p = &db->contract_payments[i];
        if (!p->cancelled && strcmp(p->contract, c->number) == 0)
            sum += p->amount;
    }
    return sum;
}

wt_cents wt_db_contract_due(const wt_db *db, const wt_contract *c)
{
    if (c->cancelled)
        return 0; /* nothing more is owed on a cancelled contract */
    wt_cents due = c->fee - wt_db_contract_paid(db, c);
    return due > 0 ? due : 0;
}

wt_contract_payment *wt_db_contract_payment(wt_db *db, uint32_t id)
{
    for (size_t i = 0; i < db->ncontract_payments; i++)
        if (db->contract_payments[i].id == id)
            return &db->contract_payments[i];
    return NULL;
}

wt_status wt_db_add_contract_payment(wt_db *db, wt_contract_payment *p)
{
    wt_contract *c = wt_db_contract(db, p->contract);
    if (!c)
        return WT_ERR_NOT_FOUND;
    if (c->cancelled)
        return WT_ERR_CONFLICT;
    WT_SET(p->contract, c->number);
    if (!wt_date_valid(p->date) || p->amount <= 0 || p->amount > wt_db_contract_due(db, c))
        return WT_ERR_INVALID;
    for (const char *s = p->method; *s; s++)
        if (*s == '\t' || *s == '\n' || *s == '\r')
            return WT_ERR_INVALID;
    uint32_t max = 0;
    for (size_t i = 0; i < db->ncontract_payments; i++)
        if (db->contract_payments[i].id > max)
            max = db->contract_payments[i].id;
    p->id = max + 1;
    p->cancelled = false;
    wt_status st = wtp_grow((void **)&db->contract_payments, &db->capcontract_payments,
                            db->ncontract_payments + 1, sizeof *db->contract_payments);
    if (st == WT_OK)
        db->contract_payments[db->ncontract_payments++] = *p;
    return st;
}

wt_status wt_db_cancel_contract_payment(wt_db *db, uint32_t id)
{
    wt_contract_payment *p = wt_db_contract_payment(db, id);
    if (!p)
        return WT_ERR_NOT_FOUND;
    if (p->cancelled)
        return WT_ERR_CONFLICT;
    p->cancelled = true;
    return WT_OK;
}

/* ------------------------------------------------------------- discounts */

const wt_contract *wt_db_contract_for(const wt_db *db, uint32_t customer, wt_date day)
{
    if (!customer || !wt_date_is_set(day))
        return NULL;
    const wt_contract *best = NULL;
    for (size_t i = 0; i < db->ncontracts; i++) {
        const wt_contract *c = &db->contracts[i];
        if (c->customer_no == customer && wt_contract_covers(c, day) &&
            (!best || c->labour_bp + c->parts_bp > best->labour_bp + best->parts_bp))
            best = c;
    }
    return best;
}

void wt_db_apply_contract(const wt_db *db, const wt_ticket *t, wt_charge *c)
{
    if (c->discount_bp || c->kind == WT_CHARGE_PERCENT)
        return;
    const wt_contract *k = wt_db_contract_for(db, t->customer_no, t->received);
    if (k)
        c->discount_bp = c->kind == WT_CHARGE_STOCK ? k->parts_bp : k->labour_bp;
}

/* The amount a line would be without its discount. */
static wt_cents undiscounted(const wt_charge *c)
{
    wt_charge plain = *c;
    plain.discount_bp = 0;
    return wt_charge_amount(&plain);
}

wt_cents wt_db_contract_cost(const wt_db *db, const wt_contract *c)
{
    wt_cents cost = 0;
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (t->customer_no != c->customer_no || !wt_contract_covers(c, t->received))
            continue;
        for (size_t k = 0; k < t->ncharges; k++) {
            const wt_charge *ch = &t->charges[k];
            if (ch->discount_bp && ch->kind != WT_CHARGE_PERCENT)
                cost += undiscounted(ch) - wt_charge_amount(ch);
        }
    }
    return cost;
}
