/* Bookr - the booking-in checklist and estimate approval (see booking.h). */
#include "booking.h"

#include "i18n.h"
#include "strutil.h"

#include <stdio.h>
#include <string.h>

/* New items go at the end (and WT_CHECK_COUNT up): tickets store answers by
 * position. */
const char *const wt_check_items[WT_CHECK_COUNT] = {
    TR_NOOP("Powers on"),
    TR_NOOP("Screen and touch"),
    TR_NOOP("Buttons"),
    TR_NOOP("Charging"),
    TR_NOOP("Wireless charging and NFC"),
    TR_NOOP("Front camera"),
    TR_NOOP("Rear camera"),
    TR_NOOP("Flash"),
    TR_NOOP("Face ID and Touch ID"),
    TR_NOOP("Microphones"),
    TR_NOOP("Earpiece"),
    TR_NOOP("Loudspeaker"),
    TR_NOOP("Earphones"),
    TR_NOOP("Mobile signal"),
    TR_NOOP("Wi-Fi"),
    TR_NOOP("GPS"),
    TR_NOOP("Sensors"),
    TR_NOOP("Vibration"),
};

static const char k_letters[WT_CHECK_ANSWERS + 1] = "-ynx";

const char *wt_check_answer_label(wt_check_answer a)
{
    static const char *const labels[] = {"", TR_NOOP("Works"), TR_NOOP("Fault"),
                                         TR_NOOP("Not tested")};
    return a < WT_CHECK_ANSWERS ? labels[a] : "";
}

wt_check_answer wt_check_get(const char *checklist, size_t item)
{
    if (item >= strlen(checklist))
        return WT_CHECK_BLANK;
    const char *p = strchr(k_letters, checklist[item]);
    return p ? (wt_check_answer)(p - k_letters) : WT_CHECK_BLANK;
}

void wt_check_set(char *checklist, size_t item, wt_check_answer a)
{
    if (item >= WT_CHECK_COUNT || a >= WT_CHECK_ANSWERS)
        return;
    size_t n = strlen(checklist);
    while (n < WT_CHECK_COUNT)
        checklist[n++] = '-';
    checklist[n] = '\0';
    checklist[item] = k_letters[a];
    if (strspn(checklist, "-") == n)
        checklist[0] = '\0';
}

bool wt_check_valid(const char *checklist)
{
    return strlen(checklist) <= WT_CHECK_COUNT &&
           strspn(checklist, k_letters) == strlen(checklist);
}

bool wt_check_any(const wt_ticket *t)
{
    return t->checklist[0] || t->condition[0];
}

void wt_check_list(const char *checklist, wt_check_answer a, char *out, size_t size)
{
    size_t len = 0;
    out[0] = '\0';
    for (size_t i = 0; i < WT_CHECK_COUNT; i++) {
        if (wt_check_get(checklist, i) != a)
            continue;
        int n = snprintf(out + len, size - len, "%s%s", len ? ", " : "", TR(wt_check_items[i]));
        if (n < 0 || (size_t)n >= size - len) {
            out[len] = '\0'; /* no half words */
            return;
        }
        len += (size_t)n;
    }
}

/* -------------------------------------------------------------- approval */

const char *const wt_approval_methods[WT_APPROVAL_METHODS] = {
    TR_NOOP("In person"), TR_NOOP("Phone"), TR_NOOP("Text message"), TR_NOOP("WhatsApp"),
    TR_NOOP("Email")};

wt_status wt_ticket_set_approval(wt_ticket *t, wt_approval state, wt_cents amount,
                                 const char *by, const char *method, wt_date date, int time)
{
    static const char waiting[] = "Waiting for approval", declined[] = "Estimate declined";
    /* complete only because they declined: a new answer still changes it */
    bool follow = !t->completed || wt_strcasecmp(t->status, declined) == 0;
    bool was_asked = wt_strcasecmp(t->status, waiting) == 0 ||
                     wt_strcasecmp(t->status, declined) == 0;
    if (state == WT_APPROVAL_NONE) {
        t->approval = WT_APPROVAL_NONE;
        t->approval_amount = 0;
        t->approval_by[0] = t->approval_method[0] = '\0';
        t->approval_date = (wt_date){0, 0, 0};
        t->approval_time = -1;
        if (was_asked && follow)
            wt_ticket_set_status(t, "In progress");
        return WT_OK;
    }
    bool answer = state == WT_APPROVAL_APPROVED || state == WT_APPROVAL_DECLINED;
    if ((!answer && state != WT_APPROVAL_WAITING) || amount <= 0 || !wt_date_valid(date) ||
        time < -1 || time >= 24 * 60 || (answer && wt_is_blank(by)) ||
        strlen(by) >= sizeof t->approval_by || strlen(method) >= sizeof t->approval_method)
        return WT_ERR_INVALID;
    t->approval = state;
    t->approval_amount = amount;
    WT_SET(t->approval_by, by);
    WT_SET(t->approval_method, method);
    t->approval_date = date;
    t->approval_time = time;
    if (follow) {
        if (state == WT_APPROVAL_WAITING)
            wt_ticket_set_status(t, waiting);
        else if (state == WT_APPROVAL_DECLINED)
            wt_ticket_set_status(t, declined);
        else if (was_asked)
            wt_ticket_set_status(t, "In progress");
    }
    return WT_OK;
}

void wt_approval_text(const wt_ticket *t, const wt_settings *s, char *out, size_t size)
{
    out[0] = '\0';
    if (t->approval == WT_APPROVAL_NONE)
        return;
    char m[24], price[40], when[24], tm[6] = "", d[11];
    wt_format_fixed2(t->approval_amount, m);
    snprintf(price, sizeof price, "%s%s", s->currency, m);
    if (s->date_order == WT_DATE_MDY)
        snprintf(d, sizeof d, "%02u/%02u/%04u", t->approval_date.month % 100u,
                 t->approval_date.day % 100u, t->approval_date.year % 10000u);
    else
        snprintf(d, sizeof d, "%02u/%02u/%04u", t->approval_date.day % 100u,
                 t->approval_date.month % 100u, t->approval_date.year % 10000u);
    if (t->approval_time >= 0)
        wt_time_format(t->approval_time, tm);
    snprintf(when, sizeof when, "%s%s%s", d, tm[0] ? " " : "", tm);
    if (t->approval == WT_APPROVAL_WAITING) {
        snprintf(out, size, TR("Waiting for an answer: %s, asked %s"), price, when);
        return;
    }
    snprintf(out, size,
             t->approval == WT_APPROVAL_APPROVED ? TR("Approved: %s by %s, %s%s%s")
                                                 : TR("Declined: %s by %s, %s%s%s"),
             price, t->approval_by, TR(t->approval_method), t->approval_method[0] ? ", " : "",
             when);
}

bool wt_approval_outdated(const wt_ticket *t)
{
    return t->approval == WT_APPROVAL_APPROVED && t->estimate != t->approval_amount;
}
