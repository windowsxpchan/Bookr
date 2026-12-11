/* Bookr - invoices, account statements and quotations as printable HTML pages.
 *
 * The pages are self-contained (no scripts, no external files) and laid out
 * for A4/Letter paper: open one in a web browser and print it, or attach it
 * to an email. */
#ifndef WT_INVOICE_H
#define WT_INVOICE_H

#include "db.h"
#include "report.h"

/* An invoice for one or more tickets, all owed by the same account (posted to
 * it, or still open for it: an open ticket is invoiced at its current
 * total). Combined invoices show each ticket, then the total due.
 * WT_ERR_CONFLICT if the tickets belong to different accounts. */
wt_status wt_invoice_write(const wt_db *db, const char *const *ticket_nos, size_t n,
                           wt_date today, const char *path);

/* The monthly statement of an account: balance brought forward, tickets
 * posted and payments received during the month, and the balance owed. */
wt_status wt_statement_write(const wt_db *db, wt_account a, int year, int month,
                             wt_date today, const char *path);

/* Statement figures, also used by the programs to show them on screen. */
typedef struct {
    wt_cents opening;  /* owed at the start of the month */
    wt_cents posted;   /* tickets posted during the month */
    wt_cents received; /* payments received during the month */
    wt_cents closing;  /* opening + posted - received */
} wt_statement_totals;

wt_statement_totals wt_statement_figures(const wt_db *db, wt_account a, int year, int month);

/* A quotation, addressed to its customer, with its lines and total. */
wt_status wt_quote_write(const wt_db *db, const wt_quote *q, const char *path);

/* A stock order to send to the supplier: their codes, quantities and costs. */
wt_status wt_order_write(const wt_db *db, const wt_order *o, const char *path);

/* An employee's work for a day, with breaks; details adds each ticket's work
 * required and notes. */
/* A report as a printable page. */
wt_status wt_report_write_html(const wt_db *db, const wt_report *r, const char *path);

/* A lay-by: the item, its price, the payments made and the balance. */
wt_status wt_layby_write(const wt_db *db, const wt_layby *l, const char *path);

/* A service contract: its terms, discounts, fee and what has been paid, with
 * the contract text from the settings and a signature line. */
wt_status wt_contract_write(const wt_db *db, const wt_contract *c, const char *path);
wt_status wt_worksheet_write(const wt_db *db, uint32_t employee, wt_date date, bool details,
                             const char *path);

#endif
