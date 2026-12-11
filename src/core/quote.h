/* Bookr - quotations.
 *
 * A quotation is priced like a work ticket (labour, stock, parts and
 * percentage lines) but never touches inventory. It can be printed, saved,
 * declined, or converted into a work ticket: stock lines then come out of
 * inventory at the quoted price. Quotations are numbered Q0000001, ... */
#ifndef WT_QUOTE_H
#define WT_QUOTE_H

#include "ticket.h"

typedef struct {
    /* number, customer_no, received (the date quoted), equipment,
       description, work_required, notes, discount and charges; the other
       ticket fields are unused. Stock lines keep their stock number with
       inventory = false. */
    wt_ticket t;
    wt_date valid_until;                  /* unset = no expiry date */
    char ticket_no[WT_TICKET_NO_LEN + 1]; /* the ticket made from it, once converted */
    bool declined;                        /* the customer said no */
} wt_quote;

typedef enum {
    WT_QUOTE_OPEN,
    WT_QUOTE_EXPIRED, /* open, but past its valid-until date */
    WT_QUOTE_DECLINED,
    WT_QUOTE_CONVERTED
} wt_quote_state;

void wt_quote_init(wt_quote *q);
void wt_quote_free(wt_quote *q);

/* "12", "Q12" and "q0000012" all become "Q0000012". */
wt_status wt_quote_normalize_no(const char *in, char out[WT_TICKET_NO_LEN + 1]);

wt_status wt_quote_validate(const wt_quote *q);

wt_quote_state wt_quote_state_of(const wt_quote *q, wt_date today);
const char *wt_quote_state_name(wt_quote_state s); /* "Open", "Expired", ... */

#endif
