/* Bookr - stock (inventory) items. */
#ifndef WT_STOCK_H
#define WT_STOCK_H

#include "money.h"

#define WT_STOCK_NO_LEN 14       /* fits a UPC/EAN code; WebLink field width */
#define WT_PRICE_FLEXIBLE (-1)   /* no fixed sales price: set at time of sale */

typedef struct {
    char number[WT_STOCK_NO_LEN + 1];
    char description[31];
    char unit[17];        /* "litre", "set"; blank for single items */
    char category[21];    /* "hoses", "tyres", ... */
    wt_cents cost;        /* cost price */
    wt_cents price;       /* sales price, or WT_PRICE_FLEXIBLE */
    int64_t quantity;     /* on hand; may go negative if oversold */
    int64_t reorder_level;/* "stock low" lists items at or below this */
    int64_t order_qty;    /* how many to order at a time; 0 = not set */
    bool taxable;
    bool web;             /* listed in the WebLink stock pages */
} wt_stock_item;

void wt_stock_init(wt_stock_item *s); /* taxable, web, flexible price */
wt_status wt_stock_validate(const wt_stock_item *s);

/* Stock numbers: 1-14 printable ASCII characters, no spaces (they are
 * space-padded in webstock.dat and used as image file names). */
bool wt_stock_number_valid(const char *number);

/* Matches the start of the stock number, or part of the description or
 * category, case-insensitively. */
bool wt_stock_matches(const wt_stock_item *s, const char *query);

/* Sales price from cost and a standard markup in basis points
 * (cost 10.00, markup 5000 = 50% -> 15.00). */
wt_cents wt_stock_markup_price(wt_cents cost, int64_t markup_bp);

#endif
