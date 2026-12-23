/* Bookr - work tickets and their charges. */
#ifndef WT_TICKET_H
#define WT_TICKET_H

#include "date.h"
#include "money.h"

#define WT_TICKET_NO_LEN 8 /* ticket numbers are exactly 8 alphanumerics */
#define WT_LONG_TEXT 1000  /* notes / work required; WebLink allows 999 */

typedef enum {
    WT_CHARGE_LABOUR_HOURLY = 0, /* quantity = minutes, unit = rate per hour */
    WT_CHARGE_LABOUR_FLAT = 1,   /* standard labour: unit = fixed amount    */
    WT_CHARGE_STOCK = 2,         /* quantity = units, unit = price each     */
    WT_CHARGE_PERCENT = 3        /* quantity = basis points of the basis    */
} wt_charge_kind;

typedef struct {
    wt_charge_kind kind;
    char description[61];
    char stock_no[15];
    char employee[31];
    int64_t quantity;
    wt_cents unit;
    int64_t discount_bp;     /* per-line discount (stock and labour lines) */
    bool taxable;
    bool percent_incl_stock; /* percent basis: labour only, or labour + stock */
    bool inventory;          /* stock line taken from inventory (stock_no);
                                false = non-inventory part */
} wt_charge;

#define WT_CHECK_COUNT 18 /* items on the booking-in checklist (booking.h) */

/* What the customer said about the estimate (booking.h). */
typedef enum {
    WT_APPROVAL_NONE = 0, /* nothing recorded */
    WT_APPROVAL_WAITING,  /* asked, no answer yet */
    WT_APPROVAL_APPROVED,
    WT_APPROVAL_DECLINED
} wt_approval;

#define WT_WALK_IN 0u /* customer_no of a walk-in merchandise sale */

/* Payment method that puts the balance on an account instead of taking it. */
#define WT_POST_TO_ACCOUNT "Post to account"

typedef struct {
    char number[WT_TICKET_NO_LEN + 1];
    uint32_t customer_no; /* WT_WALK_IN allowed only on sales */
    bool sale;            /* merchandise sale rather than a repair */
    wt_date received;
    int received_time;    /* minutes since midnight it was booked in, -1 = not known */

    char manufacturer[31];
    char model[31];
    char serial[21];
    char device_password[41]; /* the customer's password or PIN for the device */
    char description[41]; /* brief description of the work (required) */
    char work_required[WT_LONG_TEXT];
    char notes[WT_LONG_TEXT];
    char status[41];      /* e.g. "Waiting for parts", "Work complete" */
    bool priority;
    bool completed;       /* work done, waiting for collection */

    wt_date collect_date; /* unset = collection not specified */
    int collect_time;     /* minutes since midnight, -1 = unset */
    bool collected;

    wt_cents estimate;    /* estimated cost told to the customer at booking-in; 0 = none */
    wt_cents deposit;
    char deposit_method[21];

    /* what worked when it was booked in: a letter an item, "" = not used */
    char checklist[WT_CHECK_COUNT + 1];
    char condition[121];     /* existing damage, e.g. "Cracked back, scratched frame" */

    wt_approval approval;    /* the customer's answer to the estimate, */
    wt_cents approval_amount; /* the price they were given, */
    char approval_by[61];    /* who answered, */
    char approval_method[21]; /* how, */
    wt_date approval_date;   /* and when */
    int approval_time;       /* minutes since midnight, -1 = not known */

    bool closed;
    wt_date closed_on;       /* when it was closed (statements date postings by it) */
    char payment_method[21];
    wt_cents discount;
    uint32_t account_holder; /* "Post to account": 0 = the customer's own account,
                                otherwise the account holder who pays */

    wt_charge *charges;
    size_t ncharges;
    size_t capcharges;
} wt_ticket;

typedef struct {
    wt_cents labour;   /* hourly + flat labour lines */
    wt_cents stock;    /* stock lines after per-line discounts */
    wt_cents percent;  /* percentage charges */
    wt_cents subtotal; /* labour + stock + percent */
    wt_cents tax;
    wt_cents discount; /* ticket-level discount */
    wt_cents total;    /* subtotal + tax - discount */
    wt_cents deposit;
    wt_cents balance;  /* total - deposit */
} wt_totals;

void wt_ticket_init(wt_ticket *t);
void wt_ticket_free(wt_ticket *t);
wt_status wt_ticket_copy(wt_ticket *dst, const wt_ticket *src);

wt_status wt_ticket_validate(const wt_ticket *t);

/* Normalise user input to an 8-character ticket number: all-digit input is
 * zero-padded ("178" -> "00000178"), letters are upper-cased. */
wt_status wt_ticket_normalize_no(const char *in, char out[WT_TICKET_NO_LEN + 1]);

wt_status wt_ticket_add_charge(wt_ticket *t, const wt_charge *c);
wt_status wt_ticket_remove_charge(wt_ticket *t, size_t index);

/* Amount of one non-percentage line, before tax. */
wt_cents wt_charge_amount(const wt_charge *c);

wt_totals wt_ticket_totals(const wt_ticket *t, int64_t tax_rate_bp);

/* Amount of line i before tax, percentage lines included (as in the totals). */
wt_cents wt_ticket_line_amount(const wt_ticket *t, size_t i);

/* Ticket lookup used by "find ticket": matches the ticket number (with or
 * without leading zeros), or the start of the brief description or the
 * manufacturer. Customer-name matching is done by the database layer. */
bool wt_ticket_matches(const wt_ticket *t, const char *query);

/* An open ticket whose repair isn't going ahead ("Beyond Economical Repair" or
 * "Estimate declined"): shown in red in the ticket lists. */
bool wt_ticket_stopped(const wt_ticket *t);

/* An open ticket with the status "In progress" whose work isn't complete. */
bool wt_ticket_in_progress(const wt_ticket *t);

/* Those two statuses also mean the work is complete: nothing more will be
 * done, and the item waits to be collected. */
bool wt_status_stopped(const char *status);

/* Set the status. One of those two marks the work complete, and changing from
 * one of them to anything else takes that back. False if it is too long. */
bool wt_ticket_set_status(wt_ticket *t, const char *status);

/* True for a closed ticket paid by WT_POST_TO_ACCOUNT (any letter case). */
bool wt_ticket_on_account(const wt_ticket *t);

/* Same, for a payment method name typed by the user. */
bool wt_is_account_method(const char *method);

/* Append text to the notes on a new line. Fails if it would not fit. */
wt_status wt_ticket_append_note(wt_ticket *t, const char *text);

#endif
