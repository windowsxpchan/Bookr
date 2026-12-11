/* Bookr - the employee time clock in the data folder: timeclock.tsv. */
#include "db_priv.h"

#include "strutil.h"
#include "tsv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* number, employee, ticket, labour, rate, on date, on time, off date,
 * off time, labour added */
wt_status wtp_clock_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 10)
        return WT_ERR_PARSE;
    wt_clock c = {0};
    c.off_time = -1;
    if (wtp_parse_u32(f[0], &c.number) != WT_OK || !c.number ||
        wtp_parse_u32(f[1], &c.employee) != WT_OK ||
        wt_ticket_normalize_no(f[2], c.ticket_no) != WT_OK || !WT_SET(c.labour, f[3]) ||
        wtp_parse_i64(f[4], &c.rate) != WT_OK || wt_date_parse(f[5], &c.on_date) != WT_OK ||
        wt_time_parse(f[6], &c.on_time) != WT_OK || wt_date_parse(f[7], &c.off_date) != WT_OK ||
        (f[8][0] && wt_time_parse(f[8], &c.off_time) != WT_OK) ||
        wtp_parse_bool(f[9], &c.labour_added) != WT_OK || wt_clock_validate(&c) != WT_OK)
        return WT_ERR_PARSE;
    if (wt_db_clock(db, c.number))
        return WT_ERR_DUPLICATE;
    wt_status st = wtp_grow((void **)&db->clocks, &db->capclocks, db->nclocks + 1,
                            sizeof *db->clocks);
    if (st == WT_OK)
        db->clocks[db->nclocks++] = c;
    return st;
}

wt_status wtp_save_clocks(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-timeclock", WT_FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->nclocks; i++) {
        const wt_clock *c = &db->clocks[i];
        char no[16], emp[16], rate[24], ond[11], ont[6], offd[11] = "", offt[6] = "";
        snprintf(no, sizeof no, "%u", (unsigned)c->number);
        snprintf(emp, sizeof emp, "%u", (unsigned)c->employee);
        snprintf(rate, sizeof rate, "%lld", (long long)c->rate);
        wt_date_format(c->on_date, ond);
        wt_time_format(c->on_time, ont);
        if (!wt_clock_is_on(c)) {
            wt_date_format(c->off_date, offd);
            wt_time_format(c->off_time, offt);
        }
        const char *row[] = {no, emp, c->ticket_no, c->labour, rate, ond, ont, offd, offt,
                             c->labour_added ? "1" : "0"};
        st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
    }
    return st;
}

wt_clock *wt_db_clock(wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->nclocks; i++)
        if (db->clocks[i].number == number)
            return &db->clocks[i];
    return NULL;
}

wt_clock *wt_db_clocked_on(wt_db *db, uint32_t employee)
{
    for (size_t i = 0; i < db->nclocks; i++)
        if (db->clocks[i].employee == employee && wt_clock_is_on(&db->clocks[i]))
            return &db->clocks[i];
    return NULL;
}

bool wt_db_employee_has_clocks(const wt_db *db, uint32_t employee)
{
    for (size_t i = 0; i < db->nclocks; i++)
        if (db->clocks[i].employee == employee)
            return true;
    return false;
}

wt_status wt_db_clock_on(wt_db *db, wt_clock *c)
{
    c->off_date = (wt_date){0, 0, 0};
    c->off_time = -1;
    c->labour_added = false;
    if (wt_clock_validate(c) != WT_OK)
        return WT_ERR_INVALID;
    const wt_ticket *t = wt_db_ticket(db, c->ticket_no);
    if (!wt_db_employee(db, c->employee) || !t)
        return WT_ERR_NOT_FOUND;
    if (t->closed)
        return WT_ERR_CONFLICT;
    if (wt_db_clocked_on(db, c->employee))
        return WT_ERR_DUPLICATE;
    WT_SET(c->ticket_no, t->number);
    uint32_t max = 0;
    for (size_t i = 0; i < db->nclocks; i++)
        if (db->clocks[i].number > max)
            max = db->clocks[i].number;
    c->number = max + 1;
    wt_status st = wtp_grow((void **)&db->clocks, &db->capclocks, db->nclocks + 1,
                            sizeof *db->clocks);
    if (st == WT_OK)
        db->clocks[db->nclocks++] = *c;
    return st;
}

wt_status wt_db_clock_off(wt_db *db, uint32_t employee, wt_date date, int time,
                          uint32_t *number)
{
    wt_clock *c = wt_db_clocked_on(db, employee);
    if (!c)
        return WT_ERR_NOT_FOUND;
    wt_clock tmp = *c;
    tmp.off_date = date;
    tmp.off_time = time;
    if (wt_clock_validate(&tmp) != WT_OK)
        return WT_ERR_INVALID;
    *c = tmp;
    if (number)
        *number = c->number;
    return WT_OK;
}

wt_status wt_db_update_clock(wt_db *db, const wt_clock *c)
{
    wt_clock *old = wt_db_clock(db, c->number);
    if (!old)
        return WT_ERR_NOT_FOUND;
    if (old->labour_added)
        return WT_ERR_CONFLICT;
    wt_clock tmp = *c;
    tmp.labour_added = false;
    if (wt_clock_validate(&tmp) != WT_OK)
        return WT_ERR_INVALID;
    const wt_ticket *t = wt_db_ticket(db, tmp.ticket_no);
    if (!t || !wt_db_employee(db, tmp.employee))
        return WT_ERR_NOT_FOUND;
    WT_SET(tmp.ticket_no, t->number);
    if (wt_clock_is_on(&tmp)) {
        const wt_clock *on = wt_db_clocked_on(db, tmp.employee);
        if (on && on->number != tmp.number)
            return WT_ERR_DUPLICATE;
    }
    *old = tmp;
    return WT_OK;
}

wt_status wt_db_remove_clock(wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->nclocks; i++) {
        if (db->clocks[i].number == number) {
            memmove(&db->clocks[i], &db->clocks[i + 1],
                    (db->nclocks - i - 1) * sizeof *db->clocks);
            db->nclocks--;
            return WT_OK;
        }
    }
    return WT_ERR_NOT_FOUND;
}

wt_status wt_db_clock_to_labour(wt_db *db, uint32_t number)
{
    wt_clock *k = wt_db_clock(db, number);
    if (!k)
        return WT_ERR_NOT_FOUND;
    if (wt_clock_is_on(k) || k->labour_added)
        return WT_ERR_DUPLICATE;
    wt_ticket *t = wt_db_ticket(db, k->ticket_no);
    const wt_employee *e = wt_db_employee(db, k->employee);
    if (!t || !e)
        return WT_ERR_NOT_FOUND;
    if (t->closed)
        return WT_ERR_CONFLICT;
    long minutes = wt_clock_minutes(k, k->off_date, k->off_time);
    if (minutes <= 0)
        return WT_ERR_INVALID;
    wt_charge c = {0};
    c.kind = WT_CHARGE_LABOUR_HOURLY;
    c.quantity = minutes;
    c.unit = k->rate;
    c.taxable = true;
    WT_SET(c.description, k->labour);
    wt_db_apply_contract(db, t, &c);
    WT_SET(c.employee, e->name);
    wt_status st = wt_ticket_add_charge(t, &c);
    if (st == WT_OK)
        k->labour_added = true;
    return st;
}
