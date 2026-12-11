/* Bookr - the work scheduler: employees, their days off, holidays and
 * breaks, and the periods of work booked for them against tickets.
 *
 * Times are minutes since midnight. Each record has a number of its own,
 * given when it is added (the highest in use + 1, under the folder lock). */
#ifndef WT_SCHED_H
#define WT_SCHED_H

#include "date.h"
#include "ticket.h"

#include <stdbool.h>
#include <stdint.h>

#define WT_DAY_MINUTES 1440

/* The days of the week, Monday = 0 ... Sunday = 6. */
int wt_date_weekday(wt_date d);
const char *wt_weekday_name(int day); /* "Mon" ... "Sun" */
const char *wt_weekday_long(int day); /* "Monday" ... "Sunday" */

typedef struct {
    uint32_t number;
    char name[31];
    int64_t commission_bp; /* commission on labour, in basis points */
    unsigned off_days;     /* never works on: bit 0 = Monday ... bit 6 = Sunday */
} wt_employee;

typedef struct {
    uint32_t number;
    uint32_t employee; /* 0 = everyone (the shop is closed) */
    wt_date from, to;  /* inclusive */
    char note[41];
} wt_holiday;

typedef struct {
    uint32_t number;
    uint32_t employee; /* 0 = everyone */
    wt_date date;      /* unset = every day (e.g. the lunch hour) */
    int start, end;
    char description[41];
} wt_break;

typedef struct {
    uint32_t number;
    uint32_t employee;
    wt_date date;
    int start, end;
    char ticket_no[WT_TICKET_NO_LEN + 1]; /* "" = not for a ticket */
    char notes[81];
} wt_period;

wt_status wt_employee_validate(const wt_employee *e);
wt_status wt_holiday_validate(const wt_holiday *h);
wt_status wt_break_validate(const wt_break *b);
wt_status wt_period_validate(const wt_period *p);

/* "Mon,Sat" style lists of days <-> the off_days bits. */
wt_status wt_days_parse(const char *s, unsigned *out);
void wt_days_format(unsigned days, char out[28]);

/* Does [a1, a2) overlap [b1, b2)? */
bool wt_times_overlap(int a1, int a2, int b1, int b2);

#endif
