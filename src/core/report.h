/* Bookr - reports.
 *
 * A report is one table: a title, the period it covers, named columns and
 * rows of text cells, with an optional totals row. Reports are built from
 * the data in a wt_db by the functions in the catalogue (wt_reports), then
 * written out as a printable HTML page (invoice.c), a CSV file for a
 * spreadsheet, or plain text for the command line. */
#ifndef WT_REPORT_H
#define WT_REPORT_H

#include "db.h"

#include <stdio.h>

#define WT_REPORT_MAXCOLS 12

typedef enum {
    WT_COL_TEXT = 0,
    WT_COL_NUMBER, /* right-aligned: amounts, counts, hours */
    WT_COL_DATE    /* cells are YYYY-MM-DD; pages show them in the date order set */
} wt_col_kind;

typedef struct {
    char title[81];
    char subtitle[161]; /* the period and options, e.g. "01/01/2026 to 31/01/2026" */
    size_t ncols;
    char col_name[WT_REPORT_MAXCOLS][32];
    wt_col_kind col_kind[WT_REPORT_MAXCOLS];
    char **cells; /* nrows * ncols strings */
    size_t nrows, caprows;
    char **total; /* ncols strings, or NULL for no totals row */
    char note[241]; /* shown under the table, e.g. "Average 3.5 days" */
} wt_report;

/* Columns as "Ticket|@Received|Customer|#Total": a leading '#' marks a
 * number column, '@' a date column. */
wt_status wt_report_init(wt_report *r, const char *title, const char *columns);
void wt_report_free(wt_report *r);
/* One row of r->ncols cells (NULL cells are blank). */
wt_status wt_report_add_row(wt_report *r, const char *const *cells);
wt_status wt_report_set_total(wt_report *r, const char *const *cells);
const char *wt_report_cell(const wt_report *r, size_t row, size_t col);

/* Comma-separated values, with a UTF-8 byte order mark so spreadsheet
 * programs read currency signs and accents correctly. */
wt_status wt_report_write_csv(const wt_report *r, const char *path);
/* Lined-up columns for the command line. */
void wt_report_print_text(const wt_report *r, FILE *fp);

/* ---- the catalogue ---- */

enum {
    WT_RP_PERIOD = 1,   /* from/to dates */
    WT_RP_CUSTOMER = 2, /* one customer (required) */
    WT_RP_OPTION = 4,   /* a choice from the report's options */
    WT_RP_SEARCH = 8,   /* search text, e.g. a serial number (required) */
    WT_RP_EMPLOYEE = 16, /* one employee, or 0 for everyone */
    WT_RP_TICKET = 32    /* the search text is a ticket number (required) */
};

typedef struct {
    wt_date from, to; /* unset = open-ended */
    uint32_t customer;
    int option;       /* 0-based index into the report's options */
    char search[41];
    uint32_t employee;
} wt_report_args;

typedef struct {
    const char *id;      /* command-line name, e.g. "receipts" */
    const char *group;   /* "Accounts", "Tickets"... */
    const char *name;    /* "Receipts by payment method" */
    unsigned params;     /* WT_RP_* */
    const char *options; /* option labels separated by '|', or NULL */
    const char *about;   /* one-line description */
    wt_status (*run)(const wt_db *db, const wt_report_args *a, wt_report *r);
} wt_report_def;

const wt_report_def *wt_reports(size_t *count);
const wt_report_def *wt_report_find(const char *id);
/* Option label i of a report (into out), or false past the last. */
bool wt_report_option(const wt_report_def *d, int i, char *out, size_t size);

/* Build a report: checks the arguments the report needs (WT_ERR_INVALID
 * when a customer or search text is missing, or the period is backwards),
 * fills in the subtitle, and runs it. Free r afterwards, on success or not. */
wt_status wt_report_run(const wt_db *db, const wt_report_def *d, const wt_report_args *a,
                        wt_report *r);

#endif
