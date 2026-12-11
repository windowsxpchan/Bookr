/* Bookr - accounts: tickets closed as "Post to account" are owed by an
 * account until paid, in full or in parts.
 *
 * An account is either a customer's own account or an account holder's: a
 * third party who pays for some repairs, such as a manufacturer paying for
 * warranty work. Account holders have the same details as customers. */
#ifndef WT_ACCOUNT_H
#define WT_ACCOUNT_H

#include "customer.h"
#include "ticket.h"

typedef enum { WT_ACCOUNT_CUSTOMER = 0, WT_ACCOUNT_HOLDER = 1 } wt_account_kind;

typedef struct {
    wt_account_kind kind;
    uint32_t number; /* customer or account holder number */
} wt_account;

typedef wt_customer wt_account_holder; /* same fields (mobile unused) */

/* A payment received against one ticket on an account. Cancelled payments
 * are kept, marked, and count for nothing. */
typedef struct {
    uint32_t id; /* unique, > 0 */
    wt_date date;
    int time; /* minutes since midnight, -1 = unset */
    wt_account account;
    char ticket[WT_TICKET_NO_LEN + 1];
    wt_cents amount; /* > 0 */
    char method[21];
    bool cancelled;
} wt_payment;

/* The account a ticket is owed by once closed as "Post to account". */
static inline wt_account wt_ticket_account(const wt_ticket *t)
{
    wt_account a = {WT_ACCOUNT_CUSTOMER, t->customer_no};
    if (t->account_holder) {
        a.kind = WT_ACCOUNT_HOLDER;
        a.number = t->account_holder;
    }
    return a;
}

static inline bool wt_account_eq(wt_account a, wt_account b)
{
    return a.kind == b.kind && a.number == b.number;
}

#endif
