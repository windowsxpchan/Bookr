/* Bookr - the work scheduler in the data folder: employees.tsv,
 * holidays.tsv, breaks.tsv and schedule.tsv. */
#include "db_priv.h"

#include "strutil.h"
#include "tsv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------- helpers */

static wt_status parse_time_field(const char *s, int *out)
{
    int m;
    if (strcmp(s, "24:00") == 0) {
        *out = WT_DAY_MINUTES;
        return WT_OK;
    }
    if (wt_time_parse(s, &m) != WT_OK || m < 0)
        return WT_ERR_PARSE;
    *out = m;
    return WT_OK;
}

static void format_time_field(int m, char out[6])
{
    if (m >= WT_DAY_MINUTES)
        memcpy(out, "24:00", 6);
    else
        wt_time_format(m, out);
}

static wt_status parse_optional_date(const char *s, wt_date *out)
{
    if (!s[0]) {
        *out = (wt_date){0, 0, 0};
        return WT_OK;
    }
    return wt_date_parse(s, out);
}

#define NEXT_NUMBER(arr, n)                                                                    \
    do {                                                                                       \
        uint32_t max_ = 0;                                                                     \
        for (size_t i_ = 0; i_ < (n); i_++)                                                    \
            if ((arr)[i_].number > max_)                                                       \
                max_ = (arr)[i_].number;                                                       \
        next = max_ + 1;                                                                       \
    } while (0)

/* ------------------------------------------------------------------ load */

/* number, name, commission (bp), days off */
wt_status wtp_employee_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 4)
        return WT_ERR_PARSE;
    wt_employee e = {0};
    if (wtp_parse_u32(f[0], &e.number) != WT_OK || !WT_SET(e.name, f[1]) ||
        wtp_parse_i64(f[2], &e.commission_bp) != WT_OK ||
        wt_days_parse(f[3], &e.off_days) != WT_OK || wt_employee_validate(&e) != WT_OK)
        return WT_ERR_PARSE;
    if (wt_db_employee(db, e.number))
        return WT_ERR_DUPLICATE;
    wt_status st = wtp_grow((void **)&db->employees, &db->capemployees, db->nemployees + 1,
                            sizeof *db->employees);
    if (st == WT_OK)
        db->employees[db->nemployees++] = e;
    return st;
}

/* number, employee (0 = everyone), from, to, note */
wt_status wtp_holiday_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 5)
        return WT_ERR_PARSE;
    wt_holiday h = {0};
    if (wtp_parse_u32(f[0], &h.number) != WT_OK || wtp_parse_u32(f[1], &h.employee) != WT_OK ||
        wt_date_parse(f[2], &h.from) != WT_OK || wt_date_parse(f[3], &h.to) != WT_OK ||
        !WT_SET(h.note, f[4]) || wt_holiday_validate(&h) != WT_OK)
        return WT_ERR_PARSE;
    wt_status st = wtp_grow((void **)&db->holidays, &db->capholidays, db->nholidays + 1,
                            sizeof *db->holidays);
    if (st == WT_OK)
        db->holidays[db->nholidays++] = h;
    return st;
}

/* number, employee (0 = everyone), date ("" = every day), start, end,
 * description */
wt_status wtp_break_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 6)
        return WT_ERR_PARSE;
    wt_break b = {0};
    if (wtp_parse_u32(f[0], &b.number) != WT_OK || wtp_parse_u32(f[1], &b.employee) != WT_OK ||
        parse_optional_date(f[2], &b.date) != WT_OK ||
        parse_time_field(f[3], &b.start) != WT_OK || parse_time_field(f[4], &b.end) != WT_OK ||
        !WT_SET(b.description, f[5]) || wt_break_validate(&b) != WT_OK)
        return WT_ERR_PARSE;
    wt_status st =
        wtp_grow((void **)&db->breaks, &db->capbreaks, db->nbreaks + 1, sizeof *db->breaks);
    if (st == WT_OK)
        db->breaks[db->nbreaks++] = b;
    return st;
}

/* number, employee, date, start, end, ticket, notes */
wt_status wtp_period_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 7)
        return WT_ERR_PARSE;
    wt_period p = {0};
    if (wtp_parse_u32(f[0], &p.number) != WT_OK || wtp_parse_u32(f[1], &p.employee) != WT_OK ||
        wt_date_parse(f[2], &p.date) != WT_OK || parse_time_field(f[3], &p.start) != WT_OK ||
        parse_time_field(f[4], &p.end) != WT_OK || !WT_SET(p.ticket_no, f[5]) ||
        !WT_SET(p.notes, f[6]) || wt_period_validate(&p) != WT_OK)
        return WT_ERR_PARSE;
    wt_status st =
        wtp_grow((void **)&db->periods, &db->capperiods, db->nperiods + 1, sizeof *db->periods);
    if (st == WT_OK)
        db->periods[db->nperiods++] = p;
    return st;
}

/* ------------------------------------------------------------------ save */

wt_status wtp_save_employees(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-employees", WT_FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->nemployees; i++) {
        const wt_employee *e = &db->employees[i];
        char num[16], com[24], days[28];
        snprintf(num, sizeof num, "%u", (unsigned)e->number);
        snprintf(com, sizeof com, "%lld", (long long)e->commission_bp);
        wt_days_format(e->off_days, days);
        const char *row[] = {num, e->name, com, days};
        st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
    }
    return st;
}

wt_status wtp_save_holidays(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-holidays", WT_FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->nholidays; i++) {
        const wt_holiday *h = &db->holidays[i];
        char num[16], emp[16], from[11], to[11];
        snprintf(num, sizeof num, "%u", (unsigned)h->number);
        snprintf(emp, sizeof emp, "%u", (unsigned)h->employee);
        wt_date_format(h->from, from);
        wt_date_format(h->to, to);
        const char *row[] = {num, emp, from, to, h->note};
        st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
    }
    return st;
}

wt_status wtp_save_breaks(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-breaks", WT_FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->nbreaks; i++) {
        const wt_break *b = &db->breaks[i];
        char num[16], emp[16], date[11] = "", start[6], end[6];
        snprintf(num, sizeof num, "%u", (unsigned)b->number);
        snprintf(emp, sizeof emp, "%u", (unsigned)b->employee);
        if (wt_date_is_set(b->date))
            wt_date_format(b->date, date);
        format_time_field(b->start, start);
        format_time_field(b->end, end);
        const char *row[] = {num, emp, date, start, end, b->description};
        st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
    }
    return st;
}

wt_status wtp_save_periods(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-schedule", WT_FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->nperiods; i++) {
        const wt_period *p = &db->periods[i];
        char num[16], emp[16], date[11], start[6], end[6];
        snprintf(num, sizeof num, "%u", (unsigned)p->number);
        snprintf(emp, sizeof emp, "%u", (unsigned)p->employee);
        wt_date_format(p->date, date);
        format_time_field(p->start, start);
        format_time_field(p->end, end);
        const char *row[] = {num, emp, date, start, end, p->ticket_no, p->notes};
        st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
    }
    return st;
}

/* ------------------------------------------------------------- employees */

wt_employee *wt_db_employee(wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->nemployees; i++)
        if (db->employees[i].number == number)
            return &db->employees[i];
    return NULL;
}

const wt_employee *wt_db_employee_named(const wt_db *db, const char *name)
{
    for (size_t i = 0; i < db->nemployees; i++)
        if (strlen(db->employees[i].name) == strlen(name) &&
            wt_istarts_with(db->employees[i].name, name))
            return &db->employees[i];
    return NULL;
}

wt_status wt_db_add_employee(wt_db *db, wt_employee *e)
{
    uint32_t next;
    NEXT_NUMBER(db->employees, db->nemployees);
    e->number = next;
    wt_status st = wt_employee_validate(e);
    if (st != WT_OK)
        return st;
    if (wt_db_employee_named(db, e->name))
        return WT_ERR_DUPLICATE;
    if ((st = wtp_grow((void **)&db->employees, &db->capemployees, db->nemployees + 1,
                       sizeof *db->employees)) != WT_OK)
        return st;
    db->employees[db->nemployees++] = *e;
    return WT_OK;
}

wt_status wt_db_update_employee(wt_db *db, const wt_employee *e)
{
    wt_employee *cur = wt_db_employee(db, e->number);
    if (!cur)
        return WT_ERR_NOT_FOUND;
    wt_status st = wt_employee_validate(e);
    if (st != WT_OK)
        return st;
    const wt_employee *same = wt_db_employee_named(db, e->name);
    if (same && same->number != e->number)
        return WT_ERR_DUPLICATE;
    *cur = *e;
    return WT_OK;
}

wt_status wt_db_remove_employee(wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->nperiods; i++)
        if (db->periods[i].employee == number)
            return WT_ERR_CONFLICT;
    if (wt_db_employee_has_clocks(db, number))
        return WT_ERR_CONFLICT;
    for (size_t i = 0; i < db->nemployees; i++) {
        if (db->employees[i].number == number) {
            memmove(&db->employees[i], &db->employees[i + 1],
                    (db->nemployees - i - 1) * sizeof *db->employees);
            db->nemployees--;
            /* their own holidays and breaks go with them */
            size_t k = 0;
            for (size_t j = 0; j < db->nholidays; j++)
                if (db->holidays[j].employee != number)
                    db->holidays[k++] = db->holidays[j];
            db->nholidays = k;
            k = 0;
            for (size_t j = 0; j < db->nbreaks; j++)
                if (db->breaks[j].employee != number)
                    db->breaks[k++] = db->breaks[j];
            db->nbreaks = k;
            return WT_OK;
        }
    }
    return WT_ERR_NOT_FOUND;
}

/* ------------------------------------------------------ holidays, breaks */

wt_holiday *wt_db_holiday(wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->nholidays; i++)
        if (db->holidays[i].number == number)
            return &db->holidays[i];
    return NULL;
}

wt_status wt_db_add_holiday(wt_db *db, wt_holiday *h)
{
    uint32_t next;
    NEXT_NUMBER(db->holidays, db->nholidays);
    h->number = next;
    wt_status st = wt_holiday_validate(h);
    if (st != WT_OK)
        return st;
    if (h->employee && !wt_db_employee(db, h->employee))
        return WT_ERR_NOT_FOUND;
    if ((st = wtp_grow((void **)&db->holidays, &db->capholidays, db->nholidays + 1,
                       sizeof *db->holidays)) != WT_OK)
        return st;
    db->holidays[db->nholidays++] = *h;
    return WT_OK;
}

wt_status wt_db_update_holiday(wt_db *db, const wt_holiday *h)
{
    wt_holiday *cur = wt_db_holiday(db, h->number);
    if (!cur)
        return WT_ERR_NOT_FOUND;
    wt_status st = wt_holiday_validate(h);
    if (st != WT_OK)
        return st;
    if (h->employee && !wt_db_employee(db, h->employee))
        return WT_ERR_NOT_FOUND;
    *cur = *h;
    return WT_OK;
}

wt_status wt_db_remove_holiday(wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->nholidays; i++) {
        if (db->holidays[i].number == number) {
            memmove(&db->holidays[i], &db->holidays[i + 1],
                    (db->nholidays - i - 1) * sizeof *db->holidays);
            db->nholidays--;
            return WT_OK;
        }
    }
    return WT_ERR_NOT_FOUND;
}

wt_break *wt_db_break(wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->nbreaks; i++)
        if (db->breaks[i].number == number)
            return &db->breaks[i];
    return NULL;
}

wt_status wt_db_add_break(wt_db *db, wt_break *b)
{
    uint32_t next;
    NEXT_NUMBER(db->breaks, db->nbreaks);
    b->number = next;
    wt_status st = wt_break_validate(b);
    if (st != WT_OK)
        return st;
    if (b->employee && !wt_db_employee(db, b->employee))
        return WT_ERR_NOT_FOUND;
    if ((st = wtp_grow((void **)&db->breaks, &db->capbreaks, db->nbreaks + 1,
                       sizeof *db->breaks)) != WT_OK)
        return st;
    db->breaks[db->nbreaks++] = *b;
    return WT_OK;
}

wt_status wt_db_update_break(wt_db *db, const wt_break *b)
{
    wt_break *cur = wt_db_break(db, b->number);
    if (!cur)
        return WT_ERR_NOT_FOUND;
    wt_status st = wt_break_validate(b);
    if (st != WT_OK)
        return st;
    if (b->employee && !wt_db_employee(db, b->employee))
        return WT_ERR_NOT_FOUND;
    *cur = *b;
    return WT_OK;
}

wt_status wt_db_remove_break(wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->nbreaks; i++) {
        if (db->breaks[i].number == number) {
            memmove(&db->breaks[i], &db->breaks[i + 1],
                    (db->nbreaks - i - 1) * sizeof *db->breaks);
            db->nbreaks--;
            return WT_OK;
        }
    }
    return WT_ERR_NOT_FOUND;
}

/* --------------------------------------------------------- availability */

const char *wt_db_unavailable(const wt_db *db, uint32_t employee, wt_date date, int start,
                              int end, uint32_t skip, char why[160])
{
    const wt_employee *e = NULL;
    for (size_t i = 0; i < db->nemployees; i++)
        if (db->employees[i].number == employee)
            e = &db->employees[i];
    if (!e) {
        snprintf(why, 160, "There is no employee %u.", (unsigned)employee);
        return why;
    }
    int wd = wt_date_weekday(date);
    if (e->off_days & (1u << wd)) {
        snprintf(why, 160, "%s does not work on %ss.", e->name, wt_weekday_long(wd));
        return why;
    }
    for (size_t i = 0; i < db->nholidays; i++) {
        const wt_holiday *h = &db->holidays[i];
        if ((h->employee == 0 || h->employee == employee) &&
            wt_date_compare(date, h->from) >= 0 && wt_date_compare(date, h->to) <= 0) {
            if (h->employee == 0)
                snprintf(why, 160, "The shop is closed that day%s%s.", h->note[0] ? ": " : "",
                         h->note);
            else
                snprintf(why, 160, "%s is on holiday that day%s%s.", e->name,
                         h->note[0] ? ": " : "", h->note);
            return why;
        }
    }
    for (size_t i = 0; i < db->nbreaks; i++) {
        const wt_break *b = &db->breaks[i];
        if ((b->employee == 0 || b->employee == employee) &&
            (!wt_date_is_set(b->date) || wt_date_compare(b->date, date) == 0) &&
            wt_times_overlap(start, end, b->start, b->end)) {
            char s[6], t[6];
            format_time_field(b->start, s);
            format_time_field(b->end, t);
            snprintf(why, 160, "That overlaps a break, %s-%s%s%s.", s, t,
                     b->description[0] ? ": " : "", b->description);
            return why;
        }
    }
    for (size_t i = 0; i < db->nperiods; i++) {
        const wt_period *p = &db->periods[i];
        if (p->number != skip && p->employee == employee && wt_date_compare(p->date, date) == 0 &&
            wt_times_overlap(start, end, p->start, p->end)) {
            char s[6], t[6];
            format_time_field(p->start, s);
            format_time_field(p->end, t);
            snprintf(why, 160, "%s already has work booked %s-%s%s%s.", e->name, s, t,
                     p->ticket_no[0] ? " on ticket " : "", p->ticket_no);
            return why;
        }
    }
    return NULL;
}

/* --------------------------------------------------------------- periods */

wt_period *wt_db_period(wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->nperiods; i++)
        if (db->periods[i].number == number)
            return &db->periods[i];
    return NULL;
}

/* Check a period about to be stored; tickets are kept by their normal form. */
static wt_status check_period(wt_db *db, wt_period *p, uint32_t skip)
{
    wt_status st = wt_period_validate(p);
    if (st != WT_OK)
        return st;
    if (!wt_db_employee(db, p->employee))
        return WT_ERR_NOT_FOUND;
    if (p->ticket_no[0]) {
        const wt_ticket *t = wt_db_ticket(db, p->ticket_no);
        if (!t)
            return WT_ERR_NOT_FOUND;
        WT_SET(p->ticket_no, t->number);
    }
    char why[160];
    if (wt_db_unavailable(db, p->employee, p->date, p->start, p->end, skip, why))
        return WT_ERR_CONFLICT;
    return WT_OK;
}

wt_status wt_db_add_period(wt_db *db, wt_period *p)
{
    uint32_t next;
    NEXT_NUMBER(db->periods, db->nperiods);
    p->number = next;
    wt_status st = check_period(db, p, 0);
    if (st != WT_OK)
        return st;
    if ((st = wtp_grow((void **)&db->periods, &db->capperiods, db->nperiods + 1,
                       sizeof *db->periods)) != WT_OK)
        return st;
    db->periods[db->nperiods++] = *p;
    return WT_OK;
}

wt_status wt_db_update_period(wt_db *db, const wt_period *p)
{
    wt_period *cur = wt_db_period(db, p->number);
    if (!cur)
        return WT_ERR_NOT_FOUND;
    wt_period copy = *p;
    wt_status st = check_period(db, &copy, p->number);
    if (st == WT_OK)
        *cur = copy;
    return st;
}

wt_status wt_db_remove_period(wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->nperiods; i++) {
        if (db->periods[i].number == number) {
            memmove(&db->periods[i], &db->periods[i + 1],
                    (db->nperiods - i - 1) * sizeof *db->periods);
            db->nperiods--;
            return WT_OK;
        }
    }
    return WT_ERR_NOT_FOUND;
}

wt_status wt_db_period_to_labour(wt_db *db, uint32_t number)
{
    const wt_period *p = wt_db_period(db, number);
    if (!p || !p->ticket_no[0])
        return WT_ERR_NOT_FOUND;
    wt_ticket *t = wt_db_ticket(db, p->ticket_no);
    const wt_employee *e = wt_db_employee(db, p->employee);
    if (!t || !e)
        return WT_ERR_NOT_FOUND;
    if (t->closed)
        return WT_ERR_CONFLICT;
    wt_charge c = {0};
    c.kind = WT_CHARGE_LABOUR_HOURLY;
    c.quantity = p->end - p->start;
    c.unit = db->settings.labour_rate;
    c.taxable = true;
    snprintf(c.description, sizeof c.description, "%s", p->notes[0] ? p->notes : "Labour");
    wt_db_apply_contract(db, t, &c);
    WT_SET(c.employee, e->name);
    return wt_ticket_add_charge(t, &c);
}

bool wt_db_ticket_has_later_work(const wt_db *db, const char *ticket_no, wt_date date)
{
    for (size_t i = 0; i < db->nperiods; i++)
        if (strcmp(db->periods[i].ticket_no, ticket_no) == 0 &&
            wt_date_compare(db->periods[i].date, date) > 0)
            return true;
    return false;
}
