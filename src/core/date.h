/* Bookr - calendar dates and times of day. */
#ifndef WT_DATE_H
#define WT_DATE_H

#include "wt_common.h"

typedef struct {
    int year;  /* 0 = unset */
    int month; /* 1-12 */
    int day;   /* 1-31 */
} wt_date;

typedef enum { WT_DATE_DMY, WT_DATE_MDY } wt_date_order;

bool wt_date_is_set(wt_date d);
bool wt_date_valid(wt_date d);
wt_date wt_date_today(void);

/* <0, 0 or >0 as a is before, the same as or after b (unset sorts first). */
int wt_date_compare(wt_date a, wt_date b);
/* A valid date moved by days (negative goes back). */
wt_date wt_date_add_days(wt_date d, int days);

/* ISO "YYYY-MM-DD"; empty string parses to an unset date. */
wt_status wt_date_parse(const char *s, wt_date *out);
void wt_date_format(wt_date d, char out[11]);

/* 8-character "dd/mm/yy" or "mm/dd/yy" used by the WebLink upload file. */
void wt_date_format_short(wt_date d, wt_date_order order, char out[9]);

/* Days from a to b (negative when b is before a). Both must be valid. */
long wt_date_diff_days(wt_date a, wt_date b);

/* The time of day now, in minutes since midnight. */
int wt_time_now(void);

/* "HH:MM" <-> minutes since midnight. -1 = unset. */
wt_status wt_time_parse(const char *s, int *minutes);
void wt_time_format(int minutes, char out[6]);

#endif
