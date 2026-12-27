/* Bookr - WebLink export.
 *
 * Writes the files the original WebLink PHP pages (query.php / result.php)
 * read, so existing web pages keep working:
 *
 *   upload.dat  one fixed-width record per ticket:
 *               notes length (3) | ticket no (8) | received (8) | total (10) |
 *               customer name (30) | description (40) | serial (20) |
 *               status (20) | collect date (8) | collect time (8) |
 *               phone last 4 (4) | collect label (20) | notes |
 *               [ "E" estimated cost (10), only when one is set ] |
 *               [ "M" manufacturer (30) | model (30), only when either is set ] | CRLF
 *   sname.dat   the label used for serial numbers (max 20 bytes)
 *
 * and for the stock pages (stock.php / stock_1.php / stock_2.php):
 *
 *   webstock.dat one fixed-width record per item marked "web":
 *               stock no (14) | description (30) | unit (16) | price (10) |
 *               quantity (8) | category (20) | LF
 *               (exactly one byte between records: the PHP reads one)
 *               A flexible price is left blank. Negative stock shows as 0.
 *   currency.dat the currency symbol (max 4 bytes)
 *
 * Fields are space padded; text is cut on UTF-8 boundaries. */
#ifndef WT_WEBLINK_H
#define WT_WEBLINK_H

#include "db.h"

#include <stdio.h>

wt_status wt_weblink_write_record(FILE *fp, const wt_db *db, const wt_ticket *t);
wt_status wt_weblink_write_stock_record(FILE *fp, const wt_stock_item *s);

/* The names of the four files: upload.dat, sname.dat, webstock.dat and
 * currency.dat. Anyone who knows the address can download those from a website,
 * customers' names and all, unless the server is told to block them. Protected
 * ones (the weblink_protect setting) end in .php and open with a line of PHP
 * that sends nothing; the pages from Bookr 0.27 on read both kinds. */
#define WT_WEBLINK_FILE_COUNT 4
const char *const *wt_weblink_names(bool protect);

/* Write the files into out_dir, and remove the other kind from it. */
wt_status wt_weblink_export(const wt_db *db, const char *out_dir);

#endif
