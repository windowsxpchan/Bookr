/* Bookr - service contracts.
 *
 * A service contract is an agreement with a customer for a period: they pay
 * a fee (at once or in payments) and their repairs during the period are
 * discounted, by one percentage on labour and another on parts. Lines added
 * to their tickets booked in during the contract get the discount
 * automatically. A contract's "cost" is the discount the customer has had
 * through it. Contracts are cancelled rather than deleted, unless nothing
 * has been paid on them. */
#ifndef WT_CONTRACT_H
#define WT_CONTRACT_H

#include "date.h"
#include "money.h"

#include <stdbool.h>
#include <stdint.h>

#define WT_CONTRACT_NO_LEN 8 /* C0000001 */

typedef struct {
    char number[WT_CONTRACT_NO_LEN + 1];
    uint32_t customer_no;
    char description[61];  /* e.g. "Annual laptop care plan" */
    wt_date created;
    wt_date start, end;    /* inclusive */
    wt_cents fee;          /* the price of the contract */
    int64_t labour_bp;     /* discount on labour, basis points */
    int64_t parts_bp;      /* discount on stock and parts */
    bool cancelled;
    wt_date cancelled_on;  /* cancelled from this day: it covers repairs booked in before it */
    char notes[241];
} wt_contract;

/* A payment towards a contract's fee. Cancelled payments are kept, marked,
 * and count for nothing. */
typedef struct {
    uint32_t id;
    char contract[WT_CONTRACT_NO_LEN + 1];
    wt_date date;
    wt_cents amount; /* > 0 */
    char method[21];
    bool cancelled;
} wt_contract_payment;

typedef enum {
    WT_CONTRACT_FUTURE,  /* starts later */
    WT_CONTRACT_ACTIVE,
    WT_CONTRACT_EXPIRED,
    WT_CONTRACT_CANCELLED
} wt_contract_state;

wt_status wt_contract_validate(const wt_contract *c);
wt_contract_state wt_contract_state_on(const wt_contract *c, wt_date day);
const char *wt_contract_state_name(wt_contract_state s);
/* Does the contract cover repairs booked in on this day? */
bool wt_contract_covers(const wt_contract *c, wt_date day);

/* "12", "c12", "C0000012" -> "C0000012". */
wt_status wt_contract_normalize_no(const char *in, char out[WT_CONTRACT_NO_LEN + 1]);

#endif
