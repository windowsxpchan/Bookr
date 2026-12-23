/* Bookr - the activity log: who changed what on each ticket, and when.
 *
 * Nobody writes to the log by hand. When the data folder is opened for a
 * change, a copy of every ticket and payment is kept; when it is saved, each
 * ticket is compared with its copy and one line per change is added to
 * activity.tsv, with one for each time the customer was notified. So every change is logged however it was made: in Bookr, the
 * network ticket view, the phone app or bookr-cli.
 *
 * activity.tsv: date, time, ticket, who, what, field, old, new. "what" says
 * which kind of change a line is; field, old and new depend on it (see
 * activity.c). Lines are kept in English codes and turned into words by
 * wt_activity_text in the language of the PC showing them. */
#ifndef WT_ACTIVITY_H
#define WT_ACTIVITY_H

#include "db.h"

#define WT_ACTIVITY_WHO 48

typedef struct {
    wt_date date;
    int time; /* minutes since midnight */
    char ticket[WT_TICKET_NO_LEN + 1];
    char who[WT_ACTIVITY_WHO];
    char what[16];
    char field[24];
    char *old_value; /* owned */
    char *new_value; /* owned */
} wt_activity;

/* Who is making the changes saved next: written on each log line, such as
 * "BENCH-PC" or "Sam (network)". Empty stays "Bookr". */
void wt_db_set_actor(wt_db *db, const char *who);
/* This PC's name, the one a folder opened for writing starts with as its
 * actor. */
void wt_computer_name(char *out, size_t size);

/* Keep the copy that changes are compared with. wt_db_open calls it for a
 * folder opened for writing; nothing else needs to. */
wt_status wtp_activity_snapshot(wt_db *db);
/* Compare with the copy and add the changes to the log (after a save). */
wt_status wtp_activity_record(wt_db *db);
void wtp_activity_free(wt_db *db);

/* The log lines of one ticket (every ticket when ticket is NULL or ""),
 * oldest first. Free with wt_activity_free. A missing log is empty. */
wt_status wt_activity_load(const char *dir, const char *ticket, wt_activity **out, size_t *n);
void wt_activity_free(wt_activity *list, size_t n);

/* The home screen's and network view's counters, for the day given:
 * tickets in progress, tickets booked in that day, tickets whose work was marked complete
 * that day (by the log; still complete now), and the ticket booked in last
 * (NULL when there are none). Sales are left out. */
typedef struct {
    int in_progress, booked_today, completed_today;
    const wt_ticket *last;
} wt_ticket_counts;
void wt_ticket_counts_get(const wt_db *db, const char *dir, wt_date today, wt_ticket_counts *out);
/* a was booked in after b (by date, then time, then number) */
bool wt_ticket_booked_later(const wt_ticket *a, const wt_ticket *b);

/* One line in words, in the language in use: "Status: Waiting for parts ->
 * Work complete", "Note added: ...". */
void wt_activity_text(const wt_activity *a, const wt_settings *s, char *out, size_t size);

#endif
