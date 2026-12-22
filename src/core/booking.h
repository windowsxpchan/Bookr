/* Bookr - what the shop and the customer agree on a repair: the booking-in
 * checklist (what worked and what didn't when the device was handed over) and
 * the customer's approval of the estimate.
 *
 * Both are optional. The checklist is one letter for each item, in the order
 * of wt_check_items, kept in wt_ticket.checklist; new items go at the end so
 * the ones already saved keep their meaning. */
#ifndef WT_BOOKING_H
#define WT_BOOKING_H

#include "db.h"

/* ---- the booking-in checklist ---- */

extern const char *const wt_check_items[WT_CHECK_COUNT];

typedef enum {
    WT_CHECK_BLANK = 0, /* '-' nothing recorded */
    WT_CHECK_WORKS,     /* 'y' */
    WT_CHECK_FAULT,     /* 'n' */
    WT_CHECK_UNTESTED,  /* 'x' couldn't be tested, or the device doesn't have it */
    WT_CHECK_ANSWERS
} wt_check_answer;

const char *wt_check_answer_label(wt_check_answer a); /* English; "" for blank */

wt_check_answer wt_check_get(const char *checklist, size_t item);
/* checklist has room for WT_CHECK_COUNT + 1. All blank is stored as "". */
void wt_check_set(char *checklist, size_t item, wt_check_answer a);
bool wt_check_valid(const char *checklist);
/* Anything recorded: an answer or the condition. */
bool wt_check_any(const wt_ticket *t);

/* The items with that answer as words: "Buttons, Flash" (translated). */
void wt_check_list(const char *checklist, wt_check_answer a, char *out, size_t size);

/* ---- the customer's approval of the estimate ---- */

#define WT_APPROVAL_METHODS 5
extern const char *const wt_approval_methods[WT_APPROVAL_METHODS]; /* "In person", "Phone"... */

/* Record the customer's answer (or, with WT_APPROVAL_WAITING, that they have
 * been asked). The price must be more than 0, and an answer needs a name.
 * WT_APPROVAL_NONE clears it. The status follows while the work isn't
 * complete: "Waiting for approval", "Estimate declined" (which completes the
 * work: see wt_ticket_set_status), and back to "In progress" once approved. */
wt_status wt_ticket_set_approval(wt_ticket *t, wt_approval state, wt_cents amount,
                                 const char *by, const char *method, wt_date date, int time);

/* The approval as a sentence (translated), e.g. "Approved: £89.99 by Ada
 * Lovelace, Phone, 22/12/2026 14:30"; "" when nothing is recorded. */
void wt_approval_text(const wt_ticket *t, const wt_settings *s, char *out, size_t size);

/* The estimate was changed after the customer approved another price. */
bool wt_approval_outdated(const wt_ticket *t);

#endif
