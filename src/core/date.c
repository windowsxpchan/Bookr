#include "date.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static bool is_leap(int y)
{
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

bool wt_date_is_set(wt_date d)
{
    return d.year != 0;
}

bool wt_date_valid(wt_date d)
{
    static const int mdays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (d.year < 1900 || d.year > 9999 || d.month < 1 || d.month > 12 || d.day < 1)
        return false;
    int max = mdays[d.month - 1] + (d.month == 2 && is_leap(d.year));
    return d.day <= max;
}

wt_date wt_date_today(void)
{
    time_t now = time(NULL);
    struct tm tm;
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    return (wt_date){tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday};
}

wt_status wt_date_parse(const char *s, wt_date *out)
{
    if (!*s) {
        *out = (wt_date){0, 0, 0};
        return WT_OK;
    }
    wt_date d;
    char tail;
    if (strlen(s) != 10 || sscanf(s, "%4d-%2d-%2d%c", &d.year, &d.month, &d.day, &tail) != 3)
        return WT_ERR_INVALID;
    if (!wt_date_valid(d))
        return WT_ERR_INVALID;
    *out = d;
    return WT_OK;
}

void wt_date_format(wt_date d, char out[11])
{
    if (!wt_date_is_set(d)) {
        out[0] = '\0';
        return;
    }
    snprintf(out, 11, "%04d-%02d-%02d", d.year % 10000, d.month % 100, d.day % 100);
}

void wt_date_format_short(wt_date d, wt_date_order order, char out[9])
{
    if (!wt_date_is_set(d)) {
        memset(out, ' ', 8);
        out[8] = '\0';
        return;
    }
    int a = order == WT_DATE_DMY ? d.day : d.month;
    int b = order == WT_DATE_DMY ? d.month : d.day;
    snprintf(out, 9, "%02d/%02d/%02d", a % 100, b % 100, d.year % 100);
}

wt_status wt_time_parse(const char *s, int *minutes)
{
    if (!*s) {
        *minutes = -1;
        return WT_OK;
    }
    int h, m;
    char tail;
    if (sscanf(s, "%2d:%2d%c", &h, &m, &tail) != 2 || h < 0 || h > 23 || m < 0 || m > 59)
        return WT_ERR_INVALID;
    *minutes = h * 60 + m;
    return WT_OK;
}

void wt_time_format(int minutes, char out[6])
{
    if (minutes < 0) {
        out[0] = '\0';
        return;
    }
    snprintf(out, 6, "%02d:%02d", (minutes / 60) % 24, minutes % 60);
}

int wt_date_compare(wt_date a, wt_date b)
{
    if (a.year != b.year)
        return a.year < b.year ? -1 : 1;
    if (a.month != b.month)
        return a.month < b.month ? -1 : 1;
    return a.day < b.day ? -1 : a.day > b.day;
}

/* Days since 1970-01-01 and back (H. Hinnant's civil-date algorithms). */
static long days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

wt_date wt_date_add_days(wt_date d, int days)
{
    long z = days_from_civil(d.year, d.month, d.day) + days + 719468;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    long doe = z - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long mp = (5 * doy + 2) / 153;
    int day = (int)(doy - (153 * mp + 2) / 5 + 1);
    int month = (int)(mp < 10 ? mp + 3 : mp - 9);
    int year = (int)(yoe + era * 400 + (month <= 2));
    return (wt_date){year, month, day};
}

long wt_date_diff_days(wt_date a, wt_date b)
{
    return days_from_civil(b.year, b.month, b.day) - days_from_civil(a.year, a.month, a.day);
}

int wt_time_now(void)
{
    time_t now = time(NULL);
    struct tm tm;
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    return tm.tm_hour * 60 + tm.tm_min;
}
