/* Bookr - helpers shared by the db*.c files. Not part of the library's
 * public interface. */
#ifndef WT_DB_PRIV_H
#define WT_DB_PRIV_H

#include "db.h"

#include <stdio.h>

#define WT_FORMAT_VERSION 1

wt_status wtp_parse_i64(const char *s, int64_t *out);
wt_status wtp_parse_u32(const char *s, uint32_t *out);
wt_status wtp_parse_bool(const char *s, bool *out);
wt_status wtp_grow(void **arr, size_t *cap, size_t need, size_t elem);
wt_status wtp_parse_person(const char *const *f, size_t n, wt_customer *c);
wt_status wtp_save_people(FILE *fp, const char *name, const wt_customer *list, size_t n);
wt_status wtp_save_file(const wt_db *db, const char *name,
                        wt_status (*writer)(FILE *, const wt_db *));

/* db_orders.c: rows of suppliers.tsv, orders.tsv and order_lines.tsv
 * (lines after their orders), and writers for the three files. */
wt_status wtp_supplier_row(const char *const *f, size_t n, size_t line, void *ctx);
wt_status wtp_order_row(const char *const *f, size_t n, size_t line, void *ctx);
wt_status wtp_order_line_row(const char *const *f, size_t n, size_t line, void *ctx);
wt_status wtp_save_suppliers(FILE *fp, const wt_db *db);
wt_status wtp_save_orders(FILE *fp, const wt_db *db);
wt_status wtp_save_order_lines(FILE *fp, const wt_db *db);

/* db_sched.c: employees.tsv, holidays.tsv, breaks.tsv and schedule.tsv */
wt_status wtp_employee_row(const char *const *f, size_t n, size_t line, void *ctx);
wt_status wtp_holiday_row(const char *const *f, size_t n, size_t line, void *ctx);
wt_status wtp_break_row(const char *const *f, size_t n, size_t line, void *ctx);
wt_status wtp_period_row(const char *const *f, size_t n, size_t line, void *ctx);
wt_status wtp_save_employees(FILE *fp, const wt_db *db);
wt_status wtp_save_holidays(FILE *fp, const wt_db *db);
wt_status wtp_save_breaks(FILE *fp, const wt_db *db);
wt_status wtp_save_periods(FILE *fp, const wt_db *db);

/* db_contracts.c: contracts.tsv and contract_payments.tsv */
wt_status wtp_contract_row(const char *const *f, size_t n, size_t line, void *ctx);
wt_status wtp_contract_payment_row(const char *const *f, size_t n, size_t line, void *ctx);
wt_status wtp_save_contracts(FILE *fp, const wt_db *db);
wt_status wtp_save_contract_payments(FILE *fp, const wt_db *db);


/* db_timeclock.c: timeclock.tsv */
wt_status wtp_clock_row(const char *const *f, size_t n, size_t line, void *ctx);
wt_status wtp_save_clocks(FILE *fp, const wt_db *db);


/* db_security.c: security.tsv */
wt_status wtp_security_row(const char *const *f, size_t n, size_t line, void *ctx);
wt_status wtp_save_security(FILE *fp, const wt_db *db);


/* db_notify.c: notifications.tsv */
wt_status wtp_note_row(const char *const *f, size_t n, size_t line, void *ctx);
wt_status wtp_save_notes(FILE *fp, const wt_db *db);


/* db_layby.c */
wt_status wtp_layby_row(const char *const *f, size_t n, size_t line, void *ctx);
wt_status wtp_layby_payment_row(const char *const *f, size_t n, size_t line, void *ctx);
wt_status wtp_save_laybys(FILE *fp, const wt_db *db);
wt_status wtp_save_layby_payments(FILE *fp, const wt_db *db);

#endif
