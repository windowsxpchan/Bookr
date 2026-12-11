/* Bookr - scheduler records: validation and small helpers. */
#include "sched.h"

#include "strutil.h"

#include <ctype.h>
#include <string.h>

static const char *const DAYS[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
static const char *const LONG_DAYS[7] = {"Monday", "Tuesday",  "Wednesday", "Thursday",
                                         "Friday", "Saturday", "Sunday"};

/* Days since a fixed point (0000-03-01, proleptic Gregorian). */
static long day_number(wt_date d)
{
    long y = d.year, m = d.month;
    if (m <= 2) {
        y -= 1;
        m += 12;
    }
    return 365 * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d.day;
}

int wt_date_weekday(wt_date d)
{
    long diff = (day_number(d) - day_number((wt_date){2000, 1, 3})) % 7; /* a Monday */
    return (int)(diff < 0 ? diff + 7 : diff);
}

const char *wt_weekday_name(int day)
{
    return day >= 0 && day < 7 ? DAYS[day] : "?";
}

const char *wt_weekday_long(int day)
{
    return day >= 0 && day < 7 ? LONG_DAYS[day] : "?";
}

static bool text_ok(const char *s)
{
    for (; *s; s++)
        if (*s == '\t' || *s == '\n' || *s == '\r')
            return false;
    return true;
}

static bool times_ok(int start, int end)
{
    return start >= 0 && end <= WT_DAY_MINUTES && start < end;
}

wt_status wt_employee_validate(const wt_employee *e)
{
    if (!e->name[0] || !text_ok(e->name) || e->commission_bp < 0 ||
        e->commission_bp > 10000 || e->off_days > 0x7F || e->off_days == 0x7F)
        return WT_ERR_INVALID;
    return WT_OK;
}

wt_status wt_holiday_validate(const wt_holiday *h)
{
    if (!wt_date_valid(h->from) || !wt_date_valid(h->to) ||
        wt_date_compare(h->from, h->to) > 0 || !text_ok(h->note))
        return WT_ERR_INVALID;
    return WT_OK;
}

wt_status wt_break_validate(const wt_break *b)
{
    if ((wt_date_is_set(b->date) && !wt_date_valid(b->date)) || !times_ok(b->start, b->end) ||
        !text_ok(b->description))
        return WT_ERR_INVALID;
    return WT_OK;
}

wt_status wt_period_validate(const wt_period *p)
{
    if (!p->employee || !wt_date_valid(p->date) || !times_ok(p->start, p->end) ||
        !text_ok(p->notes) || !text_ok(p->ticket_no))
        return WT_ERR_INVALID;
    return WT_OK;
}

wt_status wt_days_parse(const char *s, unsigned *out)
{
    unsigned bits = 0;
    while (*s) {
        while (*s == ',' || *s == ' ')
            s++;
        if (!*s)
            break;
        char word[16];
        size_t n = 0;
        while (*s && *s != ',' && *s != ' ' && n < sizeof word - 1)
            word[n++] = (char)tolower((unsigned char)*s++);
        word[n] = 0;
        if (n < 3)
            return WT_ERR_INVALID;
        int found = -1;
        for (int d = 0; d < 7; d++) {
            char low[4] = {(char)tolower((unsigned char)DAYS[d][0]), DAYS[d][1], DAYS[d][2], 0};
            if (strncmp(word, low, 3) == 0)
                found = d;
        }
        if (found < 0)
            return WT_ERR_INVALID;
        bits |= 1u << found;
    }
    *out = bits;
    return WT_OK;
}

void wt_days_format(unsigned days, char out[28])
{
    out[0] = 0;
    for (int d = 0; d < 7; d++) {
        if (days & (1u << d)) {
            if (out[0])
                strcat(out, ",");
            strcat(out, DAYS[d]);
        }
    }
}

bool wt_times_overlap(int a1, int a2, int b1, int b2)
{
    return a1 < b2 && b1 < a2;
}
