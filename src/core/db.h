/* Bookr - the data folder: settings, customers and tickets.
 *
 * Files in the data folder (all UTF-8 tab-separated text, see tsv.h):
 *   settings.tsv   key/value settings
 *   customers.tsv  one customer per line
 *   tickets.tsv    one ticket per line
 *   charges.tsv    one charge line per line, keyed by ticket number
 *   stock.tsv      one stock item per line
 *   holders.tsv    account holders (same columns as customers.tsv)
 *   payments.tsv   account payments
 *   counter.tsv    next ticket / sale / customer / stock numbers
 *
 * The whole folder is loaded into memory, changed, then saved. Opening for
 * writing takes a folder-wide lock (data.lock) that is held until close, so
 * two workstations on a share cannot overwrite each other's changes. */
#ifndef WT_DB_H
#define WT_DB_H

#include "account.h"
#include "customer.h"
#include "fsutil.h"
#include "stock.h"
#include "ticket.h"
#include "order.h"
#include "contract.h"
#include "sched.h"
#include "quote.h"
#include "timeclock.h"
#include "security.h"
#include "notify.h"
#include "layby.h"

typedef enum {
    WT_NUMBER_ON_START, /* reserve at start: safe on networks, may leave gaps */
    WT_NUMBER_ON_SAVE   /* allocate on save: sequential, single machine only */
} wt_number_mode;

typedef struct {
    char shop_name[61];
    int64_t tax_rate_bp;          /* 2000 = 20% */
    wt_cents labour_rate;         /* default hourly rate */
    char serial_label[21];        /* "Serial number" (WebLink sname.dat) */
    char collect_label[21];       /* "Collect on" */
    char collected_label[21];     /* "Collected on" */
    wt_number_mode number_mode;
    wt_date_order date_order;     /* for 8-char WebLink dates */
    bool separate_sale_numbers;   /* sales numbered M0000001, M0000002... */
    int64_t markup_bp;            /* standard stock markup; 0 = none */
    bool repairs_at_cost;         /* stock used on repairs charged at cost */
    char currency[5];             /* WebLink currency.dat, e.g. "£" or "$" */
    /* shown at the top of invoices and statements */
    char shop_address[121];       /* one line, e.g. "12 High St, Falkirk FK1 1AA" */
    char shop_phone[25];
    char shop_email[81];
    char tax_number[31];          /* e.g. a VAT registration number */
    /* booking slips on a receipt (POS) printer */
    char receipt_printer[221];    /* Windows printer name; "" = none */
    int receipt_width;            /* characters per line: 48 = 80 mm, 32 = 58 mm */
    bool receipt_auto;            /* print a slip when a new ticket is saved */
    int receipt_copies;           /* 1-5, e.g. 2 = customer's and shop's copy */
    int quote_days;               /* quotations are valid for this many days (0 = no limit) */
    bool receipt_cut;             /* cut the paper after each slip */
    char receipt_footer[241];     /* terms printed at the bottom */
    /* the work scheduler's day, in minutes since midnight, and its slots */
    int day_start, day_end;
    int slot_minutes;             /* 15, 30 or 60 */
    char contract_text[241];      /* terms printed on service contracts */
    bool report_csv;              /* also save each report as a .csv file */
    char notify_subject[WT_TEMPLATE_MAX]; /* email subject */
    char notify_ready[WT_TEMPLATE_MAX];   /* "ready to collect" message */
    char notify_update[WT_TEMPLATE_MAX];  /* repair update message */
    char notify_country[6];               /* calling code for WhatsApp, e.g. 44 */
    /* the shop's email account (the password is kept per PC: smtp.h) */
    char smtp_host[81];
    int smtp_port;
    int smtp_security;                    /* wt_smtp_security */
    char smtp_user[81];
    char smtp_from[81];
    bool backup_prompt;           /* offer a backup when the program closes */
    char backup_folder[241];      /* where backups go, e.g. a flash drive */
    /* uploading the WebLink files to the shop website (the password is per PC) */
    char ftp_host[121];
    int ftp_port;
    char ftp_user[81];
    char ftp_folder[241];         /* folder on the server, e.g. /public_html/repairs */
    bool ftp_auto;                /* upload after every change */
    bool ftp_tls;                 /* FTPS: encrypt the password and the files */
    /* the network ticket view: other PCs open http://this-pc:port in a browser */
    bool lan_on;
    int lan_port;
    char lan_hash[WT_HASH_TEXT_MAX]; /* hash of its password; "" = none */
    /* a QR code on booking slips that opens the WebLink repair status page */
    bool receipt_qr;
    bool receipt_image;           /* draw the text as a picture: every accent and the euro sign */
    char weblink_url[201];        /* the status page, e.g. https://shop.example/repairs/ */
    bool checklist;               /* use the booking-in checklist */
    bool backup_auto;             /* a backup by itself, once a day (wt_backup_auto) */
    bool clear_passwords;         /* forget a device's password once it is collected */
    bool weblink_protect;         /* WebLink files the web server won't show (weblink.h) */
} wt_settings;

#define WT_SETTING_VALUE_MAX 256 /* longest setting value, with its NUL */

void wt_settings_defaults(wt_settings *s);

/* Set a setting from its text form, as stored in settings.tsv. */
wt_status wt_settings_set(wt_settings *s, const char *key, const char *value);

/* Iterate settings as key/value text: returns false past the end. */
bool wt_settings_get(const wt_settings *s, size_t index, const char **key,
                     char value[WT_SETTING_VALUE_MAX]);

typedef struct {
    char *dir;
    wt_lock lock; /* held while open for writing */
    wt_settings settings;

    wt_customer *customers;
    size_t ncustomers, capcustomers;

    wt_ticket *tickets;
    size_t ntickets, captickets;

    wt_stock_item *stock;
    size_t nstock, capstock;

    wt_account_holder *holders;
    size_t nholders, capholders;

    wt_quote *quotes;
    size_t nquotes, capquotes;

    wt_payment *payments;
    size_t npayments, cappayments;

    wt_supplier *suppliers;
    size_t nsuppliers, capsuppliers;

    wt_order *orders;
    size_t norders, caporders;

    wt_employee *employees;
    size_t nemployees, capemployees;
    wt_holiday *holidays;
    size_t nholidays, capholidays;
    wt_break *breaks;
    size_t nbreaks, capbreaks;
    wt_period *periods;
    size_t nperiods, capperiods;

    wt_contract *contracts;
    size_t ncontracts, capcontracts;
    wt_contract_payment *contract_payments;
    size_t ncontract_payments, capcontract_payments;

    wt_clock *clocks;
    size_t nclocks, capclocks;

    char setup_hash[WT_HASH_TEXT_MAX]; /* "" = no setup password */
    unsigned protect;                  /* 1u << wt_area */

    wt_notification *notes;
    size_t nnotes, capnotes;

    wt_layby *laybys;
    size_t nlaybys, caplaybys;
    wt_layby_payment *layby_payments;
    size_t nlayby_payments, caplayby_payments;

    /* the activity log (activity.h): who saves the next change, and a copy of
     * the tickets and payments as opened, to compare with when saved */
    char actor[48];
    wt_ticket *log_tickets;
    size_t nlog_tickets;
    wt_payment *log_payments;
    size_t nlog_payments;
    bool log_snapshot;
    uint32_t log_note; /* the last notification when the copy was taken */
    bool log_cleared; /* the tickets were cleared: start the log afresh */
} wt_db;

/* Create the folder (if needed) and write default settings when absent. */
wt_status wt_db_init_dir(const char *dir);

typedef struct {
    const char *file; /* data file that failed to load, if any */
    size_t line;      /* line in that file (0 if not line-specific) */
} wt_db_error;

/* Load everything in dir. With for_write, the folder lock is taken first
 * (WT_ERR_BUSY if another user holds it). err may be NULL. */
wt_status wt_db_open(wt_db *db, const char *dir, bool for_write, wt_db_error *err);
void wt_db_close(wt_db *db); /* releases the lock */

/* Save every file (each one atomically). Requires for_write. */
wt_status wt_db_save(wt_db *db);

/* Lookups return NULL when absent; pointers stay valid until the next
 * add/remove of that record type. */
wt_customer *wt_db_customer(wt_db *db, uint32_t number);
wt_ticket *wt_db_ticket(wt_db *db, const char *number); /* normalises input */

/* Add a copy. A customer number of 0 means "allocate the next one". */
wt_status wt_db_add_customer(wt_db *db, wt_customer *c);
wt_status wt_db_update_customer(wt_db *db, const wt_customer *c);
/* Refused (WT_ERR_CONFLICT) while the customer has open tickets or quotes, or owes
 * money on account. */
wt_status wt_db_remove_customer(wt_db *db, uint32_t number);
/* Remove customers with no tickets at all; returns how many. */
size_t wt_db_remove_customers_without_tickets(wt_db *db);

/* Takes ownership of t's charges on success. An empty number means
 * "allocate the next one" (an M number for sales when sales are numbered
 * separately); t->number is filled in. Charges already on t are taken as
 * they are: use wt_db_charge_stock afterwards to draw from inventory. */
wt_status wt_db_add_ticket(wt_db *db, wt_ticket *t);

/* Clear the database. tickets: every ticket, with its account payments,
 * notification log, time clock entries and scheduled work. customers:
 * every customer, and so every ticket too, with their quotations,
 * contracts and lay-bys (an open lay-by's stock item goes back into
 * stock). Stock, account holders, suppliers, orders, employees and
 * settings stay. Number counters are left as they are. The caller saves. */
wt_status wt_db_reset(wt_db *db, bool customers, bool tickets);

/* Delete one ticket, with its notices sent, time clock entries and scheduled
 * work. Stock it used from inventory goes back into stock (*restocked: how
 * many). Refused with WT_ERR_CONFLICT while it has an account payment that
 * isn't cancelled. The ticket number is not used again. */
wt_status wt_db_remove_ticket(wt_db *db, const char *number, size_t *restocked);

/* ---- stock ---- */

wt_stock_item *wt_db_stock(wt_db *db, const char *number); /* exact match */

/* Add a copy. An empty number means "allocate the next one". If the price
 * is flexible, a cost is given and a markup is set, the price is filled in
 * from the markup. */
wt_status wt_db_add_stock(wt_db *db, wt_stock_item *s);
wt_status wt_db_update_stock(wt_db *db, const wt_stock_item *s);
/* Past ticket lines keep their own copy of the description and price. */
wt_status wt_db_remove_stock(wt_db *db, const char *number);

typedef void (*wt_stock_fn)(const wt_stock_item *s, void *ctx);
size_t wt_db_find_stock(const wt_db *db, const char *query, wt_stock_fn fn, void *ctx);

/* Resolve user input to one item: an exact stock number, otherwise the
 * single item matching the search. WT_ERR_NOT_FOUND when nothing matches,
 * WT_ERR_DUPLICATE when the search is ambiguous. */
wt_status wt_db_resolve_stock(wt_db *db, const char *query, wt_stock_item **out);

/* Charge qty of an inventory item to a ticket and take it out of stock.
 * price < 0 uses the item's price (its cost on repair tickets when
 * repairs_at_cost is set); a flexible-priced item needs an explicit price.
 * Selling more than is on hand is allowed (the count goes negative). */
wt_status wt_db_charge_stock(wt_db *db, wt_ticket *t, const char *stock_no, int64_t qty,
                             wt_cents price, int64_t discount_bp);

/* Remove a charge line; inventory lines go back into stock (if the item
 * still exists). */
wt_status wt_db_remove_charge(wt_db *db, wt_ticket *t, size_t index);

bool wt_db_customer_has_open_tickets(const wt_db *db, uint32_t number);

/* Search helpers: call fn for every match, in file order. */
typedef void (*wt_customer_fn)(const wt_customer *c, void *ctx);
typedef void (*wt_ticket_fn)(const wt_ticket *t, void *ctx);
size_t wt_db_find_customers(const wt_db *db, const char *query, wt_customer_fn fn, void *ctx);
/* Matches ticket fields and also the owning customer's name. */
size_t wt_db_find_tickets(const wt_db *db, const char *query, wt_ticket_fn fn, void *ctx);

/* ---- quotations ---- */

wt_quote *wt_db_quote(wt_db *db, const char *number); /* "12", "Q12", "Q0000012" */
/* Takes ownership of q's charges on success. An empty number means "allocate
 * the next one"; an unset date means today. The customer must exist. */
wt_status wt_db_add_quote(wt_db *db, wt_quote *q);
/* Price an inventory item on a quote without taking it from stock (same
 * price rules as wt_db_charge_stock). WT_ERR_CONFLICT once converted. */
wt_status wt_db_quote_stock(wt_db *db, wt_quote *q, const char *stock_no, int64_t qty,
                            wt_cents price, int64_t discount_bp);
wt_status wt_db_remove_quote(wt_db *db, const char *number);
/* Make a work ticket from a quote, received today: its fields and lines are
 * copied, and stock lines whose item still exists come out of inventory at
 * the quoted price. The quote records the ticket number (ticket_no may be
 * NULL). WT_ERR_CONFLICT if already converted. */
wt_status wt_db_convert_quote(wt_db *db, wt_quote *q, wt_date today,
                              char ticket_no[WT_TICKET_NO_LEN + 1]);
typedef void (*wt_quote_fn)(const wt_quote *q, void *ctx);
/* Matches the quote number, description, make, model or customer name. */
size_t wt_db_find_quotes(const wt_db *db, const char *query, wt_quote_fn fn, void *ctx);
bool wt_db_customer_has_quotes(const wt_db *db, uint32_t number);

/* ---- accounts ---- */

wt_account_holder *wt_db_holder(wt_db *db, uint32_t number);
/* Add a copy; number 0 means "allocate the next one" (filled in). */
wt_status wt_db_add_holder(wt_db *db, wt_account_holder *h);
wt_status wt_db_update_holder(wt_db *db, const wt_account_holder *h);
/* Refused (WT_ERR_CONFLICT) while the holder is owed money. */
wt_status wt_db_remove_holder(wt_db *db, uint32_t number);
typedef void (*wt_holder_fn)(const wt_account_holder *h, void *ctx);
size_t wt_db_find_holders(const wt_db *db, const char *query, wt_holder_fn fn, void *ctx);

/* The customer or holder record behind an account, or NULL. */
const wt_customer *wt_db_account_record(const wt_db *db, wt_account a);

/* Close a ticket. With WT_POST_TO_ACCOUNT the balance goes on the account of
 * holder (0 = the customer's own; a walk-in sale needs a holder). */
wt_status wt_db_close_ticket(wt_db *db, wt_ticket *t, const char *method, wt_cents discount,
                             uint32_t holder, wt_date today);
/* Refused (WT_ERR_CONFLICT) once account payments have been taken for it:
 * cancel them first. */
wt_status wt_db_reopen_ticket(wt_db *db, wt_ticket *t);

/* Paid so far on a ticket (cancelled payments excluded). */
wt_cents wt_db_ticket_paid(const wt_db *db, const char *ticket_no);
/* Still owed on a ticket: its balance less payments, for a closed ticket
 * posted to an account; otherwise 0. */
wt_cents wt_db_ticket_due(const wt_db *db, const wt_ticket *t);
/* Everything owed on an account. */
wt_cents wt_db_account_balance(const wt_db *db, wt_account a);

/* Record a payment against one ticket (p->id is filled in). The ticket must
 * be posted to p->account, and the amount between 0.01 and what is due. */
wt_status wt_db_add_payment(wt_db *db, wt_payment *p);
wt_payment *wt_db_payment(wt_db *db, uint32_t id);
wt_status wt_db_cancel_payment(wt_db *db, uint32_t id);


/* ---- stock orders ---- */

wt_supplier *wt_db_supplier(wt_db *db, uint32_t number);
/* Add a copy; number 0 means "allocate the next one" (filled in). */
wt_status wt_db_add_supplier(wt_db *db, wt_supplier *s);
wt_status wt_db_update_supplier(wt_db *db, const wt_supplier *s);
/* Refused (WT_ERR_CONFLICT) while orders to the supplier are kept. */
wt_status wt_db_remove_supplier(wt_db *db, uint32_t number);
typedef void (*wt_supplier_fn)(const wt_supplier *s, void *ctx);
size_t wt_db_find_suppliers(const wt_db *db, const char *query, wt_supplier_fn fn, void *ctx);

wt_order *wt_db_order(wt_db *db, const char *number);
/* Start an order to a supplier (o->number and created are filled in when
 * blank). Takes ownership of any lines. */
wt_status wt_db_add_order(wt_db *db, wt_order *o);
/* Refused (WT_ERR_CONFLICT) once anything on it has been received. */
wt_status wt_db_remove_order(wt_db *db, const char *number);

/* Add a stock item to an order. qty <= 0: the item's order quantity (or 1);
 * cost < 0: its cost price; code NULL: the code used on the last order to
 * this supplier, or the stock number. One line per item (WT_ERR_DUPLICATE). */
wt_status wt_db_order_add_item(wt_db *db, wt_order *o, const char *stock_no, int64_t qty,
                               wt_cents cost, const char *code);
/* Change a line: qty may not go below what has been received. */
wt_status wt_db_order_set_line(wt_db *db, wt_order *o, size_t index, int64_t qty,
                               wt_cents cost, const char *code);
/* Refused (WT_ERR_CONFLICT) once some of the line has been received. */
wt_status wt_db_order_remove_line(wt_db *db, wt_order *o, size_t index);

/* Receive qty of a line (qty <= 0: all that is outstanding) at cost (< 0:
 * the line's cost). Adds to the stock on hand, sets the item's cost, and
 * its sales price by the rule. WT_ERR_NOT_FOUND if the stock item has
 * been removed; WT_ERR_INVALID if more than is outstanding. */
wt_status wt_db_order_receive(wt_db *db, wt_order *o, size_t index, int64_t qty,
                              wt_cents cost, wt_price_rule price, wt_date today);
/* Receive everything outstanding, at the line costs. Returns the number of
 * lines received in *count; lines whose item was removed are skipped. */
wt_status wt_db_order_receive_all(wt_db *db, wt_order *o, wt_price_rule price, wt_date today,
                                  size_t *count);

/* The code the supplier used for the item on the latest order to them, or
 * NULL. */
const char *wt_db_last_supplier_code(const wt_db *db, uint32_t supplier_no,
                                     const char *stock_no);
typedef void (*wt_order_fn)(const wt_order *o, void *ctx);
/* Orders matching a number, a supplier name or an item on them. */
size_t wt_db_find_orders(const wt_db *db, const char *query, wt_order_fn fn, void *ctx);


/* ---- the work scheduler (db_sched.c) ---- */

/* Add: the number is given (highest + 1) and written back. Remove an employee:
 * WT_ERR_CONFLICT while work is booked for them or they have time clock entries. */
wt_employee *wt_db_employee(wt_db *db, uint32_t number);
const wt_employee *wt_db_employee_named(const wt_db *db, const char *name);
wt_status wt_db_add_employee(wt_db *db, wt_employee *e);
wt_status wt_db_update_employee(wt_db *db, const wt_employee *e);
wt_status wt_db_remove_employee(wt_db *db, uint32_t number);

wt_status wt_db_add_holiday(wt_db *db, wt_holiday *h);
wt_status wt_db_update_holiday(wt_db *db, const wt_holiday *h);
wt_status wt_db_remove_holiday(wt_db *db, uint32_t number);
wt_holiday *wt_db_holiday(wt_db *db, uint32_t number);

wt_status wt_db_add_break(wt_db *db, wt_break *b);
wt_status wt_db_update_break(wt_db *db, const wt_break *b);
wt_status wt_db_remove_break(wt_db *db, uint32_t number);
wt_break *wt_db_break(wt_db *db, uint32_t number);

/* Why an employee cannot work at a time on a date: NULL if they can. The
 * reason is a day off, a holiday, a break, or other work booked (period
 * number skip is left out of that, for moving a period). */
const char *wt_db_unavailable(const wt_db *db, uint32_t employee, wt_date date, int start,
                              int end, uint32_t skip, char why[160]);

/* Book work. WT_ERR_NOT_FOUND: no such employee or ticket; WT_ERR_CONFLICT:
 * not available (wt_db_unavailable says why). */
wt_period *wt_db_period(wt_db *db, uint32_t number);
wt_status wt_db_add_period(wt_db *db, wt_period *p);
wt_status wt_db_update_period(wt_db *db, const wt_period *p);
wt_status wt_db_remove_period(wt_db *db, uint32_t number);
/* The period's time as an hourly labour line on its ticket, in the
 * employee's name, at the standard labour rate. */
wt_status wt_db_period_to_labour(wt_db *db, uint32_t number);
/* Is more work booked for the ticket after this date? */
bool wt_db_ticket_has_later_work(const wt_db *db, const char *ticket_no, wt_date date);


/* ---- lay-bys (db_layby.c; see layby.h) ---- */

wt_layby *wt_db_layby(wt_db *db, const char *number); /* normalises */
/* Start one: takes the item (if any) out of stock and records first_payment
 * (0 for none). Fills in number, description and created. */
wt_status wt_db_add_layby(wt_db *db, wt_layby *l, wt_cents first_payment, const char *method);
/* WT_ERR_CONFLICT: released or cancelled; WT_ERR_INVALID: more than is due. */
wt_status wt_db_add_layby_payment(wt_db *db, wt_layby_payment *p);
wt_layby_payment *wt_db_layby_payment(wt_db *db, uint32_t id);
/* WT_ERR_CONFLICT once the item is released. */
wt_status wt_db_cancel_layby_payment(wt_db *db, uint32_t id);
/* WT_ERR_CONFLICT while anything is still due. */
wt_status wt_db_release_layby(wt_db *db, const char *number);
/* WT_ERR_CONFLICT while payments stand; puts the item back in stock. */
wt_status wt_db_cancel_layby(wt_db *db, const char *number);
wt_cents wt_db_layby_paid(const wt_db *db, const wt_layby *l);
wt_cents wt_db_layby_due(const wt_db *db, const wt_layby *l); /* 0 once cancelled */
bool wt_db_customer_has_laybys(const wt_db *db, uint32_t customer);

/* ---- customer notifications (db_notify.c; see notify.h) ---- */

wt_status wt_db_log_notification(wt_db *db, const char *ticket_no, wt_note_kind kind,
                                 wt_note_method method);
/* The latest notification for a ticket, or NULL. */
const wt_notification *wt_db_last_notification(const wt_db *db, const char *ticket_no);
/* The message for a ticket from the kind's template. */
wt_status wt_db_note_message(const wt_db *db, const char *ticket_no, wt_note_kind kind,
                             char *out, size_t size);

/* ---- passwords (db_security.c; see security.h) ---- */

bool wt_db_has_setup_password(const wt_db *db);
bool wt_db_check_setup_password(const wt_db *db, const char *pw);
/* pw NULL or "" removes it. */
wt_status wt_db_set_setup_password(wt_db *db, const char *pw);
/* Does using this area need the setup password? */
bool wt_db_needs_setup(const wt_db *db, wt_area area);


/* ---- the employee time clock (db_timeclock.c) ---- */

wt_clock *wt_db_clock(wt_db *db, uint32_t number);
/* The employee's open entry, or NULL when they are not clocked on. */
wt_clock *wt_db_clocked_on(wt_db *db, uint32_t employee);
bool wt_db_employee_has_clocks(const wt_db *db, uint32_t employee);
/* Clock on: set employee, ticket_no, labour, rate, on_date and on_time; the
 * number is given and written back. WT_ERR_NOT_FOUND: no such employee or
 * ticket; WT_ERR_CONFLICT: the ticket is closed; WT_ERR_DUPLICATE: already
 * clocked on to another job. */
wt_status wt_db_clock_on(wt_db *db, wt_clock *c);
/* WT_ERR_NOT_FOUND: not clocked on; WT_ERR_INVALID: before the clock-on. */
wt_status wt_db_clock_off(wt_db *db, uint32_t employee, wt_date date, int time,
                          uint32_t *number);
/* Correct an entry. WT_ERR_CONFLICT once its labour is on the ticket. */
wt_status wt_db_update_clock(wt_db *db, const wt_clock *c);
wt_status wt_db_remove_clock(wt_db *db, uint32_t number);
/* A clocked-off entry's time as an hourly labour line on its ticket, in the
 * employee's name, at the entry's rate. WT_ERR_DUPLICATE: still clocked on,
 * or already added; WT_ERR_CONFLICT: the ticket is closed; WT_ERR_INVALID: no
 * time worked. */
wt_status wt_db_clock_to_labour(wt_db *db, uint32_t number);


/* ---- service contracts (db_contracts.c) ---- */

/* "1", "C1" or "C0000001". */
wt_contract *wt_db_contract(wt_db *db, const char *number);
/* Number given (C0000001...) and written back; created = today if unset. */
wt_status wt_db_add_contract(wt_db *db, wt_contract *c);
/* WT_ERR_CONFLICT once cancelled. */
wt_status wt_db_update_contract(wt_db *db, const wt_contract *c);
/* Cancel from a day: repairs booked in on it or later are not covered. */
wt_status wt_db_cancel_contract(wt_db *db, const char *number, wt_date day);
/* Only while nothing has been paid on it (WT_ERR_CONFLICT otherwise). */
wt_status wt_db_remove_contract(wt_db *db, const char *number);
bool wt_db_customer_has_contracts(const wt_db *db, uint32_t customer);

/* Paid so far (cancelled payments excluded) and still owed (0 once
 * the contract is cancelled). */
wt_cents wt_db_contract_paid(const wt_db *db, const wt_contract *c);
wt_cents wt_db_contract_due(const wt_db *db, const wt_contract *c);
/* The discount the customer has had through it, on their repairs booked in
 * while it covered them. */
wt_cents wt_db_contract_cost(const wt_db *db, const wt_contract *c);

/* A payment: p->id is given. Amount 0.01 up to what is due; not on a
 * cancelled contract. */
wt_status wt_db_add_contract_payment(wt_db *db, wt_contract_payment *p);
wt_status wt_db_cancel_contract_payment(wt_db *db, uint32_t id);
wt_contract_payment *wt_db_contract_payment(wt_db *db, uint32_t id);

/* The contract covering a customer's repair booked in on a day, or NULL. */
const wt_contract *wt_db_contract_for(const wt_db *db, uint32_t customer, wt_date day);
/* Give a new line on t its contract discount (labour or parts), if t's
 * customer had a contract when t was booked in and the line has none yet. */
void wt_db_apply_contract(const wt_db *db, const wt_ticket *t, wt_charge *c);

#endif
