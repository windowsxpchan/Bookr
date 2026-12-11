/* Bookr - lay-bys (layaways): a customer pays for a stock item in
 * instalments, and it is released to them once it is paid for.
 *
 * The item comes out of stock when the lay-by starts, so it can't be sold
 * twice; cancelling the lay-by puts it back. Payments can be cancelled
 * until the item is released. A lay-by can only be cancelled once its
 * payments are cancelled (refund them first), and released only once it is
 * paid in full. */
#ifndef WT_LAYBY_H
#define WT_LAYBY_H

#include "date.h"
#include "money.h"
#include "stock.h"

#include <stdbool.h>
#include <stdint.h>

#define WT_LAYBY_NO_LEN 8 /* L0000001 */

typedef struct {
    char number[WT_LAYBY_NO_LEN + 1];
    uint32_t customer_no;
    char stock_no[WT_STOCK_NO_LEN + 1];
    char description[61]; /* from the stock item; can be changed */
    char serial[31];      /* of the item set aside, if it has one */
    wt_date created;
    wt_cents price;       /* agreed price, a lay-by surcharge included */
    bool released;
    wt_date released_on;
    bool cancelled;
    wt_date cancelled_on;
} wt_layby;

typedef struct {
    uint32_t id;
    char layby[WT_LAYBY_NO_LEN + 1];
    wt_date date;
    wt_cents amount; /* > 0 */
    char method[21];
    bool cancelled;
} wt_layby_payment;

typedef enum { WT_LAYBY_OPEN, WT_LAYBY_RELEASED, WT_LAYBY_CANCELLED } wt_layby_state;

wt_status wt_layby_validate(const wt_layby *l);
wt_layby_state wt_layby_state_of(const wt_layby *l);
const char *wt_layby_state_name(wt_layby_state s); /* "Open", "Released", "Cancelled" */

/* "12", "l12", "L0000012" -> "L0000012". */
wt_status wt_layby_normalize_no(const char *in, char out[WT_LAYBY_NO_LEN + 1]);

#endif
