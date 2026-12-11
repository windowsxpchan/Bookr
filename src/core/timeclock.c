/* Bookr - the employee time clock. */
#include "timeclock.h"

#include <stdio.h>

bool wt_clock_is_on(const wt_clock *c)
{
    return !wt_date_is_set(c->off_date);
}

static long stamp(wt_date d, int t)
{
    return wt_date_diff_days((wt_date){2000, 1, 1}, d) * 1440L + t;
}

wt_status wt_clock_validate(const wt_clock *c)
{
    if (!c->employee || !c->ticket_no[0] || !c->labour[0] || c->rate < 0 ||
        !wt_date_valid(c->on_date) || c->on_time < 0 || c->on_time >= 1440)
        return WT_ERR_INVALID;
    if (wt_clock_is_on(c))
        return c->labour_added ? WT_ERR_INVALID : WT_OK;
    if (!wt_date_valid(c->off_date) || c->off_time < 0 || c->off_time >= 1440 ||
        stamp(c->off_date, c->off_time) < stamp(c->on_date, c->on_time))
        return WT_ERR_INVALID;
    return WT_OK;
}

long wt_clock_minutes(const wt_clock *c, wt_date now_date, int now_time)
{
    long end = wt_clock_is_on(c) ? stamp(now_date, now_time) : stamp(c->off_date, c->off_time);
    long m = end - stamp(c->on_date, c->on_time);
    return m > 0 ? m : 0;
}

void wt_minutes_format(long minutes, char out[24])
{
    if (minutes < 0)
        minutes = 0;
    snprintf(out, 24, "%ldh %02ldm", minutes / 60, minutes % 60);
}
