/* Bookr web - the whole program as web pages, served by bookr-web.exe from
 * the same data folder as Bookr.exe. Every page is plain HTML with forms;
 * nothing needs JavaScript. */
#ifndef WT_WEB_H
#define WT_WEB_H

#include "db.h"
#include "strutil.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WT_VERSION "0.17.0"

typedef struct {
    char *key, *val;
} web_kv;

typedef struct {
    /* the request */
    char method[8];
    char path[256];
    web_kv *params; /* query string and form body, in order */
    size_t nparams;
    char host[128];
    char session[65]; /* the session cookie, or "" */
    bool post;
    bool light;       /* light colours (cookie) */
    const char *dir;  /* the data folder */

    /* set by the handler */
    int status;
    const char *ctype;
    wt_buf head;      /* extra response headers */
    wt_buf body;
    const char *err;  /* shown at the top of the page */
    const char *ok;   /* shown at the top of the page */
} web_req;

/* ---- the request ---- */
const char *P(const web_req *r, const char *name);   /* NULL if absent */
const char *PV(const web_req *r, const char *name, const char *dflt);
bool PB(const web_req *r, const char *name);         /* a ticked checkbox */
size_t P_all(const web_req *r, const char *name, const char **out, size_t max);
void P_set(web_req *r, const char *name, const char *val); /* add or replace */

/* ---- writing the response ---- */
void out(web_req *r, const char *fmt, ...);
void outs(web_req *r, const char *s);
const char *E(const char *s);    /* HTML-escaped, in a rotating buffer */
const char *U(const char *s);    /* URL-encoded, in a rotating buffer */
const char *M(wt_cents v);       /* "12.50" */
const char *MC(const web_req *r, wt_cents v, const wt_db *db); /* "£12.50" */
const char *D(wt_date d);        /* "2026-12-11", or "" */
const char *T(int minutes);      /* "14:30", or "" */
const char *F(const char *fmt, ...); /* formatted, in a rotating buffer */

void redirect(web_req *r, const char *fmt, ...);
void web_error_page(web_req *r, int status, const char *fmt, ...);
void serve_file(web_req *r, const char *path, const char *ctype, const char *download_name);

/* ---- pages ---- */
void page_begin(web_req *r, const wt_db *db, const char *title);
void page_end(web_req *r);
/* the form field's value: what was posted, or dflt */
const char *FV(const web_req *r, const char *name, const char *dflt);
void f_text(web_req *r, const char *label, const char *name, const char *val, size_t max,
            const char *extra);
void f_area(web_req *r, const char *label, const char *name, const char *val, size_t max);
void f_check(web_req *r, const char *label, const char *name, bool on);
void f_select_begin(web_req *r, const char *label, const char *name);
void f_option(web_req *r, const char *value, const char *label, bool selected);
void f_select_end(web_req *r);
void f_hidden(web_req *r, const char *name, const char *val);
void form_begin(web_req *r, const char *action);
void form_end(web_req *r, const char *button);
void button_form(web_req *r, const char *action, const char *label, const char *confirm,
                 const char *cls);
void customer_select(web_req *r, const wt_db *db, const char *name, uint32_t selected,
                     bool allow_walk_in, bool allow_new);
void employee_select(web_req *r, const wt_db *db, const char *name, uint32_t selected,
                     const char *none_label);
void method_select(web_req *r, const char *name, const char *selected, bool with_account);

/* ---- the data ---- */
bool db_read(web_req *r, wt_db *db);
bool db_write(web_req *r, wt_db *db);
bool db_commit(web_req *r, wt_db *db); /* saves and closes; error page on failure */
/* The setup password is needed for area and this browser isn't logged on:
 * shows the log-on page, closes db and returns false. */
bool need_setup(web_req *r, wt_db *db, wt_area area);
bool web_logged_on(const web_req *r);
void web_log_on(web_req *r);
void web_log_off(web_req *r);
/* a file in the data folder's sub folder (made), malloc'd */
char *data_file(const wt_db *db, const char *sub, const char *name);

/* parsing form values; false (and r->err set) if not valid */
bool parse_money(web_req *r, const char *what, const char *s, wt_cents *out, bool required);
bool parse_int(web_req *r, const char *what, const char *s, int64_t *out, int64_t min,
               int64_t max);
bool parse_date(web_req *r, const char *what, const char *s, wt_date *out, bool required);
bool parse_time(web_req *r, const char *what, const char *s, int *out, bool required);
bool parse_uint(const char *s, uint32_t *out);
bool set_field(web_req *r, const char *what, char *dst, size_t size, const char *val);
#define SETF(r, what, field, val) set_field((r), (what), (field), sizeof(field), (val))
const char *status_text(wt_status st);

/* ---- the modules ---- */
typedef void (*web_handler)(web_req *r);
typedef struct {
    const char *path;
    web_handler fn;
} web_route;

void route_home(web_req *r);
void route_logon(web_req *r);
void route_theme(web_req *r);
/* tickets.c */
void route_tickets(web_req *r);
void route_ticket(web_req *r);
void route_ticket_new(web_req *r);
void route_slip(web_req *r);
void route_notify(web_req *r);
/* customers.c */
void route_customers(web_req *r);
void route_customer(web_req *r);
/* stock.c */
void route_stock(web_req *r);
void route_stock_item(web_req *r);
void route_sell(web_req *r);
void route_laybys(web_req *r);
void route_layby(web_req *r);
/* quotes.c */
void route_quotes(web_req *r);
void route_quote(web_req *r);
/* orders.c */
void route_suppliers(web_req *r);
void route_supplier(web_req *r);
void route_orders(web_req *r);
void route_order(web_req *r);
/* accounts.c */
void route_accounts(web_req *r);
void route_holder(web_req *r);
void route_payment(web_req *r);
void route_invoice(web_req *r);
void route_statement(web_req *r);
void route_contracts(web_req *r);
void route_contract(web_req *r);
void route_reports(web_req *r);
/* staff.c */
void route_schedule(web_req *r);
void route_period(web_req *r);
void route_employees(web_req *r);
void route_employee(web_req *r);
void route_holidays(web_req *r);
void route_clock(web_req *r);
void route_clock_entry(web_req *r);
/* setup.c */
void route_setup(web_req *r);
void route_passwords(web_req *r);
void route_email(web_req *r);
void route_backup(web_req *r);
void route_import(web_req *r);
void route_reset(web_req *r);

/* the charges editor shared by tickets and quotations (tickets.c) */
void charges_table(web_req *r, const wt_db *db, const wt_ticket *t, const char *action,
                   bool editable);
void charges_forms(web_req *r, const wt_db *db, const char *action);
/* Add the charge the form describes; false with r->err set */
bool charges_apply(web_req *r, wt_db *db, wt_ticket *t, wt_quote *q);

#endif
