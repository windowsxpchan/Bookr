/* Bookr - the employee time clock. An employee clocks on to a work
 * ticket for a type of labour, and clocks off when the job is done; the time
 * can then go on the ticket as labour, in the employee's name.
 *
 * An employee is clocked on to one job at a time. Each entry has a number of
 * its own (the highest in use + 1). */
#ifndef WT_TIMECLOCK_H
#define WT_TIMECLOCK_H

#include "date.h"
#include "money.h"
#include "ticket.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t number;
    uint32_t employee;
    char ticket_no[WT_TICKET_NO_LEN + 1];
    char labour[41]; /* the type of labour: the labour line's description */
    wt_cents rate;   /* per hour */
    wt_date on_date;
    int on_time;      /* minutes since midnight */
    wt_date off_date; /* unset while clocked on */
    int off_time;     /* -1 while clocked on */
    bool labour_added;
} wt_clock;

wt_status wt_clock_validate(const wt_clock *c);
bool wt_clock_is_on(const wt_clock *c);

/* Minutes worked: to the clock-off, or to (now_date, now_time) while still
 * clocked on. Never negative. */
long wt_clock_minutes(const wt_clock *c, wt_date now_date, int now_time);

/* "2h 05m" style. */
void wt_minutes_format(long minutes, char out[24]);

#endif
