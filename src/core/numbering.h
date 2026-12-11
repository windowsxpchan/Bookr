/* Bookr - ticket and customer number allocation.
 *
 * counter.tsv in the data folder holds the next ticket and customer numbers.
 * It is read, incremented and rewritten under its own lock so that several
 * workstations sharing one data folder never hand out the same number. */
#ifndef WT_NUMBERING_H
#define WT_NUMBERING_H

#include "ticket.h"

#include "stock.h"

wt_status wt_next_ticket_no(const char *dir, char out[WT_TICKET_NO_LEN + 1]);
wt_status wt_next_sale_no(const char *dir, char out[WT_TICKET_NO_LEN + 1]); /* M0000001 */
wt_status wt_next_quote_no(const char *dir, char out[WT_TICKET_NO_LEN + 1]); /* Q0000001 */
wt_status wt_next_order_no(const char *dir, char out[WT_TICKET_NO_LEN + 1]); /* P0000001 */
wt_status wt_next_customer_no(const char *dir, uint32_t *out);
wt_status wt_next_stock_no(const char *dir, char out[WT_STOCK_NO_LEN + 1]); /* 000001 */

/* Make sure the counters are past numbers already in use (after imports or
 * hand-picked numbers). 0 leaves a counter alone. */
wt_status wt_counter_bump(const char *dir, uint32_t min_ticket, uint32_t min_customer);

#endif
