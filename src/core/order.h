/* Bookr - stock orders to suppliers.
 *
 * An order goes to one supplier and lists stock items with the quantity
 * ordered, the cost price and the supplier's own code for the item. Items
 * are received one line at a time or all at once; receiving adds them to
 * the stock on hand and can update the item's cost and sales price. */
#ifndef WT_ORDER_H
#define WT_ORDER_H

#include "customer.h"
#include "date.h"
#include "money.h"
#include "stock.h"

#define WT_ORDER_NO_LEN 8 /* P0000001 */

/* Suppliers have the same fields as customers and account holders: name,
 * contact, address, phone, mobile (unused) and email. */
typedef wt_customer wt_supplier;

typedef struct {
    char stock_no[WT_STOCK_NO_LEN + 1];
    char description[31];   /* copied from the stock item */
    char supplier_code[21]; /* the supplier's number for the item */
    int64_t qty;            /* ordered, >= 1 */
    int64_t received;       /* 0..qty */
    wt_cents cost;          /* per unit */
    wt_date received_on;    /* last delivery of this line */
} wt_order_line;

typedef struct {
    char number[WT_ORDER_NO_LEN + 1];
    uint32_t supplier_no;
    wt_date created;
    char notes[121];
    wt_order_line *lines;
    size_t nlines, caplines;
} wt_order;

typedef enum {
    WT_ORDER_EMPTY,    /* no lines yet */
    WT_ORDER_OPEN,     /* nothing received */
    WT_ORDER_PART,     /* some received */
    WT_ORDER_COMPLETE, /* everything received */
} wt_order_state;

void wt_order_init(wt_order *o);
void wt_order_free(wt_order *o);
wt_status wt_order_validate(const wt_order *o);
wt_status wt_order_line_validate(const wt_order_line *l);
wt_order_state wt_order_state_of(const wt_order *o);
const char *wt_order_state_name(wt_order_state s);
wt_cents wt_order_total(const wt_order *o); /* sum of qty * cost */

/* "12", "p12", "P0000012" -> "P0000012". */
wt_status wt_order_normalize_no(const char *in, char out[WT_ORDER_NO_LEN + 1]);

/* How receiving sets the stock item's sales price. */
typedef enum {
    WT_PRICE_KEEP,   /* leave the sales price as it is */
    WT_PRICE_SET,    /* value = the new price in cents */
    WT_PRICE_MARKUP, /* value = markup on the cost in basis points */
} wt_price_rule_kind;

typedef struct {
    wt_price_rule_kind kind;
    int64_t value;
} wt_price_rule;

#endif
