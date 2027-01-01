/* Bookr unit tests. Self-contained: run wt_tests, exit code 0 = pass. */
#include "activity.h"
#include "db.h"
#include "sha256.h"
#include "backup.h"
#include "booking.h"
#include "smtp.h"
#include "fsutil.h"
#include "invoice.h"
#include "numbering.h"
#include "receipt.h"
#include "strutil.h"
#include "tiles.h"
#include "tsv.h"
#include "weblink.h"
#include "import_old.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

static int g_failures, g_checks;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        g_checks++;                                                                    \
        if (!(cond)) {                                                                 \
            g_failures++;                                                              \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                              \
    } while (0)

#define CHECK_EQ_I(a, b) CHECK((long long)(a) == (long long)(b))
#define CHECK_STR(a, b) CHECK(strcmp((a), (b)) == 0)

/* ------------------------------------------------------------- helpers */

static char g_tmp[512];

static void make_tmp_dir(const char *tag)
{
    const char *base = getenv("TEMP");
    if (!base)
        base = getenv("TMPDIR");
    if (!base)
        base = "/tmp";
    snprintf(g_tmp, sizeof g_tmp, "%s/wt_test_%s_%ld_%d", base, tag, (long)time(NULL), rand());
    wt_mkdir(g_tmp);
}

static void rm_file(const char *dir, const char *name)
{
    char *p = wt_path_join(dir, name);
    if (p) {
        remove(p);
        free(p);
    }
}

static void cleanup_tmp_dir(void)
{
    const char *files[] = {"settings.tsv", "activity.tsv", "customers.tsv", "tickets.tsv", "charges.tsv",
                           "counter.tsv", "t.tsv", "upload.dat", "sname.dat",
                           "stock.tsv", "webstock.dat", "currency.dat",
                           "holders.tsv", "payments.tsv", "data.lock", "inv.html", "st.html", "quotes.tsv",
                           "quote_charges.tsv", "suppliers.tsv", "orders.tsv",
                           "order_lines.tsv", "order.html", "employees.tsv", "holidays.tsv",
                           "breaks.tsv", "schedule.tsv", "worksheet.html", "contracts.tsv",
                           "contract_payments.tsv", "contract.html", "r.csv", "timeclock.tsv", "security.tsv", "notifications.tsv", "laybys.tsv", "layby_payments.tsv", "layby.html",
                           "report.html"};
    for (size_t i = 0; i < WT_ARRAY_LEN(files); i++)
        rm_file(g_tmp, files[i]);
#ifdef _WIN32
    _rmdir(g_tmp); /* remove() does not delete folders on Windows */
#else
    rmdir(g_tmp);
#endif
}

/* --------------------------------------------------------------- tests */

static void test_strutil(void)
{
    char buf[6];
    CHECK(wt_strcpy(buf, sizeof buf, "hello"));
    CHECK(!wt_strcpy(buf, sizeof buf, "hello!"));
    CHECK_STR(buf, "hello");
    /* "caf\xC3\xA9s" must not be cut inside the 2-byte e-acute */
    char b5[5];
    CHECK(!wt_strcpy(b5, sizeof b5, "caf\xC3\xA9s"));
    CHECK_STR(b5, "caf");

    char t[] = "  padded \t\n";
    CHECK_STR(wt_trim(t), "padded");
    CHECK(wt_icontains("Main Street", "STREET"));
    CHECK(!wt_icontains("Main", "Mains"));
    CHECK(wt_istarts_with("Samsung", "sam"));

    char tail[5];
    CHECK(wt_last_digits("+44 (0)20 7946-0958", 4, tail));
    CHECK_STR(tail, "0958");
    CHECK(!wt_last_digits("12a", 4, tail));
}

static void test_money(void)
{
    int64_t v;
    CHECK(wt_parse_fixed2("12", &v) == WT_OK && v == 1200);
    CHECK(wt_parse_fixed2("12.5", &v) == WT_OK && v == 1250);
    CHECK(wt_parse_fixed2("0.07", &v) == WT_OK && v == 7);
    CHECK(wt_parse_fixed2("-3.10", &v) == WT_OK && v == -310);
    CHECK(wt_parse_fixed2(".5", &v) == WT_OK && v == 50);
    CHECK(wt_parse_fixed2("1.005", &v) == WT_ERR_INVALID);
    CHECK(wt_parse_fixed2("abc", &v) == WT_ERR_INVALID);
    CHECK(wt_parse_fixed2("", &v) == WT_ERR_INVALID);
    CHECK(wt_parse_fixed2(".", &v) == WT_ERR_INVALID);
    CHECK(wt_parse_fixed2("99999999999999999999", &v) == WT_ERR_INVALID);

    char out[24];
    wt_format_fixed2(123456, out);
    CHECK_STR(out, "1234.56");
    wt_format_fixed2(-5, out);
    CHECK_STR(out, "-0.05");

    CHECK_EQ_I(wt_mul_div_round(5, 1, 2), 3);   /* 2.5 -> 3 */
    CHECK_EQ_I(wt_mul_div_round(-5, 1, 2), -3); /* half away from zero */
    CHECK_EQ_I(wt_apply_bp(1999, 2000), 400);   /* 20% of 19.99 = 3.998 */
}

static void test_dates(void)
{
    wt_date d;
    CHECK(wt_date_parse("2024-02-29", &d) == WT_OK);
    CHECK(wt_date_parse("2023-02-29", &d) == WT_ERR_INVALID);
    CHECK(wt_date_parse("2024-13-01", &d) == WT_ERR_INVALID);
    CHECK(wt_date_parse("2024-1-1", &d) == WT_ERR_INVALID);
    CHECK(wt_date_parse("", &d) == WT_OK && !wt_date_is_set(d));

    char s[11], sh[9];
    wt_date_parse("2026-12-10", &d);
    wt_date_format(d, s);
    CHECK_STR(s, "2026-12-10");
    wt_date_format_short(d, WT_DATE_DMY, sh);
    CHECK_STR(sh, "10/12/26");
    wt_date_format_short(d, WT_DATE_MDY, sh);
    CHECK_STR(sh, "12/10/26");
    wt_date_format_short((wt_date){0, 0, 0}, WT_DATE_DMY, sh);
    CHECK_STR(sh, "        ");

    int m;
    CHECK(wt_time_parse("14:30", &m) == WT_OK && m == 870);
    CHECK(wt_time_parse("24:00", &m) == WT_ERR_INVALID);
    char ts[6];
    wt_time_format(870, ts);
    CHECK_STR(ts, "14:30");
}

static void test_ticket_numbers(void)
{
    char n[9];
    CHECK(wt_ticket_normalize_no("178", n) == WT_OK);
    CHECK_STR(n, "00000178");
    CHECK(wt_ticket_normalize_no("m0000001", n) == WT_OK);
    CHECK_STR(n, "M0000001");
    CHECK(wt_ticket_normalize_no("M1", n) == WT_ERR_INVALID); /* custom must be 8 */
    CHECK(wt_ticket_normalize_no("123456789", n) == WT_ERR_INVALID);
    CHECK(wt_ticket_normalize_no("12-4", n) == WT_ERR_INVALID);
    CHECK(wt_ticket_normalize_no("", n) == WT_ERR_INVALID);
}

static void test_totals(void)
{
    wt_ticket t;
    wt_ticket_init(&t);

    /* 1h30 at 40.00/h = 60.00 labour */
    wt_charge c1 = {.kind = WT_CHARGE_LABOUR_HOURLY, .quantity = 90, .unit = 4000, .taxable = true};
    WT_SET(c1.description, "Labour");
    /* 2 x 15.00 less 10% = 27.00 stock */
    wt_charge c2 = {.kind = WT_CHARGE_STOCK, .quantity = 2, .unit = 1500, .discount_bp = 1000,
                    .taxable = true};
    WT_SET(c2.description, "Fan");
    /* 5% shop supplies on labour only = 3.00, not taxed */
    wt_charge c3 = {.kind = WT_CHARGE_PERCENT, .quantity = 500, .taxable = false};
    WT_SET(c3.description, "Shop supplies");
    /* flat 10.00 untaxed */
    wt_charge c4 = {.kind = WT_CHARGE_LABOUR_FLAT, .quantity = 1, .unit = 1000, .taxable = false};
    WT_SET(c4.description, "Diagnostic");

    CHECK(wt_ticket_add_charge(&t, &c1) == WT_OK);
    CHECK(wt_ticket_add_charge(&t, &c2) == WT_OK);
    CHECK(wt_ticket_add_charge(&t, &c3) == WT_OK);
    CHECK(wt_ticket_add_charge(&t, &c4) == WT_OK);

    t.deposit = 2000;
    t.discount = 100;
    wt_totals r = wt_ticket_totals(&t, 2000); /* 20% tax */
    CHECK_EQ_I(r.labour, 7000);   /* 60 + 10 */
    CHECK_EQ_I(r.stock, 2700);
    CHECK_EQ_I(r.percent, 350);   /* 5% of 70.00 labour */
    CHECK_EQ_I(r.subtotal, 10050);
    CHECK_EQ_I(r.tax, 1740);      /* 20% of (60 + 27) */
    CHECK_EQ_I(r.total, 11690);   /* 100.50 + 17.40 - 1.00 */
    CHECK_EQ_I(r.balance, 9690);

    /* invalid charges rejected */
    wt_charge bad = {.kind = WT_CHARGE_STOCK, .quantity = 0, .unit = 100};
    WT_SET(bad.description, "x");
    CHECK(wt_ticket_add_charge(&t, &bad) == WT_ERR_INVALID);
    wt_charge nodesc = {.kind = WT_CHARGE_LABOUR_FLAT, .quantity = 1, .unit = 100};
    CHECK(wt_ticket_add_charge(&t, &nodesc) == WT_ERR_INVALID);

    CHECK(wt_ticket_remove_charge(&t, 1) == WT_OK);
    CHECK_EQ_I(t.ncharges, 3);
    CHECK_STR(t.charges[1].description, "Shop supplies");
    CHECK(wt_ticket_remove_charge(&t, 3) == WT_ERR_NOT_FOUND);

    CHECK(wt_ticket_append_note(&t, "first") == WT_OK);
    CHECK(wt_ticket_append_note(&t, "second") == WT_OK);
    CHECK_STR(t.notes, "first\nsecond");
    wt_ticket_free(&t);
}

typedef struct {
    int rows;
    char last[3][64];
} tsv_capture;

static wt_status capture_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    tsv_capture *cap = ctx;
    cap->rows++;
    for (size_t i = 0; i < n && i < 3; i++)
        wt_strcpy(cap->last[i], sizeof cap->last[i], f[i]);
    return WT_OK;
}

static void test_tsv_roundtrip(void)
{
    make_tmp_dir("tsv");
    char *path = wt_path_join(g_tmp, "t.tsv");
    wt_atomic_file af;
    CHECK(wt_atomic_open(&af, path) == WT_OK);
    const char *row[] = {"a\tb", "line1\nline2\r", "back\\slash"};
    CHECK(wt_tsv_write_header(af.fp, "test", 1) == WT_OK);
    CHECK(wt_tsv_write_row(af.fp, row, 3) == WT_OK);
    CHECK(wt_atomic_commit(&af) == WT_OK);

    tsv_capture cap = {0};
    CHECK(wt_tsv_read(path, capture_row, &cap) == WT_OK);
    CHECK_EQ_I(cap.rows, 1);
    CHECK_STR(cap.last[0], "a\tb");
    CHECK_STR(cap.last[1], "line1\nline2\r");
    CHECK_STR(cap.last[2], "back\\slash");

    /* missing file reads as empty */
    char *missing = wt_path_join(g_tmp, "nope.tsv");
    cap.rows = 0;
    CHECK(wt_tsv_read(missing, capture_row, &cap) == WT_OK && cap.rows == 0);
    free(missing);

    /* bad escape is a parse error */
    FILE *fp = fopen(path, "wb");
    fputs("ok\tbad\\q\n", fp);
    fclose(fp);
    CHECK(wt_tsv_read(path, capture_row, &cap) == WT_ERR_PARSE);
    free(path);
    cleanup_tmp_dir();
}

static void test_numbering(void)
{
    make_tmp_dir("num");
    char n1[9], n2[9];
    CHECK(wt_next_ticket_no(g_tmp, n1) == WT_OK);
    CHECK(wt_next_ticket_no(g_tmp, n2) == WT_OK);
    CHECK_STR(n1, "00000001");
    CHECK_STR(n2, "00000002");
    CHECK(wt_counter_bump(g_tmp, 500, 0) == WT_OK);
    CHECK(wt_next_ticket_no(g_tmp, n1) == WT_OK);
    CHECK_STR(n1, "00000501");
    CHECK(wt_counter_bump(g_tmp, 10, 0) == WT_OK); /* never moves backwards */
    CHECK(wt_next_ticket_no(g_tmp, n1) == WT_OK);
    CHECK_STR(n1, "00000502");

    /* a held lock makes allocation report busy */
    char *counter = wt_path_join(g_tmp, "counter.tsv");
    wt_lock lk;
    CHECK(wt_lock_acquire(&lk, counter, 0) == WT_OK);
    CHECK(wt_next_ticket_no(g_tmp, n1) == WT_ERR_BUSY); /* gives up after ~5 s */
    wt_lock_release(&lk);
#ifdef _WIN32
    /* a lock file left behind by a crash (nobody has it open) is taken over */
    char *stale = wt_path_join(g_tmp, "counter.tsv.lock");
    FILE *sf = wt_fopen(stale, "wb");
    CHECK(sf != NULL);
    if (sf)
        fclose(sf);
    CHECK(wt_next_ticket_no(g_tmp, n1) == WT_OK);
    CHECK(!wt_file_exists(stale));
    free(stale);
#endif
    free(counter);
    cleanup_tmp_dir();
}

static void test_db_roundtrip(void)
{
    make_tmp_dir("db");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);

    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK(wt_settings_set(&db.settings, "tax_rate", "20") == WT_OK);
    CHECK(wt_settings_set(&db.settings, "date_order", "xyz") == WT_ERR_INVALID);
    CHECK(wt_settings_set(&db.settings, "nope", "1") == WT_ERR_NOT_FOUND);

    wt_customer c = {0};
    WT_SET(c.name, "Ada Lovelace");
    WT_SET(c.address1, "12 Analytical Row");
    WT_SET(c.postcode, "AB1 2CD");
    WT_SET(c.phone, "01234 567890");
    WT_SET(c.email, "ada@engine.example");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    CHECK_EQ_I(c.number, 1);

    wt_customer dup = c;
    CHECK(wt_db_add_customer(&db, &dup) == WT_ERR_DUPLICATE);
    wt_customer noname = {0};
    CHECK(wt_db_add_customer(&db, &noname) == WT_ERR_INVALID);

    wt_ticket t;
    wt_ticket_init(&t);
    t.customer_no = c.number;
    wt_date_parse("2026-12-01", &t.received);
    WT_SET(t.description, "Laptop won't boot");
    WT_SET(t.manufacturer, "Lenovo");
    WT_SET(t.serial, "SN-ABC-123");
    WT_SET(t.notes, "Customer says:\n\"it beeps\"\tthree times");
    wt_date_parse("2026-12-05", &t.collect_date);
    t.collect_time = 9 * 60;
    wt_charge ch = {.kind = WT_CHARGE_LABOUR_HOURLY, .quantity = 60, .unit = 5000, .taxable = true};
    WT_SET(ch.description, "Bench time");
    CHECK(wt_ticket_add_charge(&t, &ch) == WT_OK);
    CHECK(wt_db_add_ticket(&db, &t) == WT_OK);
    CHECK_STR(t.number, "00000001");
    CHECK(t.charges == NULL); /* ownership moved into the db */

    wt_ticket t2;
    wt_ticket_init(&t2);
    t2.customer_no = 99;
    t2.received = t.received;
    WT_SET(t2.description, "x");
    CHECK(wt_db_add_ticket(&db, &t2) == WT_ERR_NOT_FOUND); /* no such customer */
    t2.customer_no = 1;
    WT_SET(t2.number, "1");
    CHECK(wt_db_add_ticket(&db, &t2) == WT_ERR_DUPLICATE);

    CHECK(wt_db_remove_customer(&db, 1) == WT_ERR_CONFLICT); /* open ticket */
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);

    /* read-only open sees everything, cannot save */
    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    CHECK_EQ_I(db.settings.tax_rate_bp, 2000);
    CHECK_EQ_I(db.ncustomers, 1);
    CHECK_EQ_I(db.ntickets, 1);
    wt_ticket *rt = wt_db_ticket(&db, "1");
    CHECK(rt != NULL);
    if (rt) {
        CHECK_STR(rt->notes, "Customer says:\n\"it beeps\"\tthree times");
        CHECK_EQ_I(rt->ncharges, 1);
        CHECK_EQ_I(rt->collect_time, 540);
        CHECK_EQ_I(wt_ticket_totals(rt, db.settings.tax_rate_bp).total, 6000);
    }
    CHECK_EQ_I(wt_db_find_customers(&db, "7890", NULL, NULL), 1);  /* last 4 of phone */
    CHECK_EQ_I(wt_db_find_customers(&db, "ab1", NULL, NULL), 1);   /* postcode */
    CHECK_EQ_I(wt_db_find_customers(&db, "ab", NULL, NULL), 0);    /* too short for address */
    CHECK_EQ_I(wt_db_find_customers(&db, "love", NULL, NULL), 1);  /* name */
    CHECK_EQ_I(wt_db_find_customers(&db, "engine.ex", NULL, NULL), 1); /* email */
    CHECK_EQ_I(wt_db_find_tickets(&db, "lap", NULL, NULL), 1);     /* description */
    CHECK_EQ_I(wt_db_find_tickets(&db, "lenovo", NULL, NULL), 1);  /* make */
    CHECK_EQ_I(wt_db_find_tickets(&db, "Ada", NULL, NULL), 1);     /* customer name */
    CHECK_EQ_I(wt_db_find_tickets(&db, "won't", NULL, NULL), 0);   /* not a prefix */
    CHECK(wt_db_save(&db) == WT_ERR_CONFLICT);

    /* WebLink record layout */
    if (rt) {
        /* without a make and model: those are checked below */
        wt_ticket plain = *rt;
        plain.manufacturer[0] = plain.model[0] = 0;
        char *up = wt_path_join(g_tmp, "upload.dat");
        FILE *fp = fopen(up, "wb+");
        CHECK(wt_weblink_write_record(fp, &db, &plain) == WT_OK);
        long size = ftell(fp);
        rewind(fp);
        char rec[512] = {0};
        size_t got = fread(rec, 1, sizeof rec - 1, fp);
        fclose(fp);
        free(up);
        /* 179 fixed bytes + notes (37, newline/tab flattened) + CRLF */
        CHECK_EQ_I(size, 179 + 37 + 2);
        CHECK_EQ_I(got, (size_t)size);
        CHECK(strncmp(rec, "037", 3) == 0);
        CHECK(strncmp(rec + 3, "00000001", 8) == 0);
        CHECK(strncmp(rec + 11, "01/12/26", 8) == 0);
        CHECK(strncmp(rec + 19, "     60.00", 10) == 0);
        CHECK(strncmp(rec + 29, "Ada Lovelace", 12) == 0);
        CHECK(strncmp(rec + 99, "SN-ABC-123", 10) == 0);
        CHECK(strncmp(rec + 139, "05/12/26", 8) == 0);
        CHECK(strncmp(rec + 147, "09:00   ", 8) == 0);
        CHECK(strncmp(rec + 155, "7890", 4) == 0);
        CHECK(strncmp(rec + 159, "Collect on", 10) == 0);
        CHECK(memcmp(rec + 179, "Customer says: \"it beeps\" three times\r\n", 39) == 0);
        /* a closed ticket is exported as Closed or Collected */
        wt_ticket closed = plain;
        closed.closed = true;
        closed.collected = false;
        char *up2 = wt_path_join(g_tmp, "upload2.dat");
        FILE *fp2 = fopen(up2, "wb+");
        CHECK(wt_weblink_write_record(fp2, &db, &closed) == WT_OK);
        closed.collected = true;
        CHECK(wt_weblink_write_record(fp2, &db, &closed) == WT_OK);
        rewind(fp2);
        char two[1024] = {0};
        fread(two, 1, sizeof two - 1, fp2);
        fclose(fp2);
        remove(up2);
        free(up2);
        CHECK(strncmp(two + 119, "Closed              ", 20) == 0);
        CHECK(strncmp(two + 218 + 119, "Collected           ", 20) == 0);
        /* an estimated cost follows the notes */
        wt_ticket est = plain;
        est.estimate = 8500;
        char *up3 = wt_path_join(g_tmp, "upload3.dat");
        FILE *fp3 = fopen(up3, "wb+");
        CHECK(wt_weblink_write_record(fp3, &db, &est) == WT_OK);
        CHECK_EQ_I(ftell(fp3), 179 + 37 + 11 + 2);
        rewind(fp3);
        char three[512] = {0};
        fread(three, 1, sizeof three - 1, fp3);
        fclose(fp3);
        remove(up3);
        free(up3);
        CHECK(memcmp(three + 179 + 37, "E     85.00\r\n", 13) == 0);
        /* then the make and model */
        WT_SET(est.manufacturer, "Apple");
        WT_SET(est.model, "iPhone 12");
        char *up4 = wt_path_join(g_tmp, "upload4.dat");
        FILE *fp4 = fopen(up4, "wb+");
        CHECK(wt_weblink_write_record(fp4, &db, &est) == WT_OK);
        CHECK_EQ_I(ftell(fp4), 179 + 37 + 11 + 61 + 2);
        rewind(fp4);
        char four[512] = {0};
        fread(four, 1, sizeof four - 1, fp4);
        fclose(fp4);
        remove(up4);
        free(up4);
        CHECK(memcmp(four + 179 + 37 + 11, "MApple", 6) == 0);
        CHECK(memcmp(four + 179 + 37 + 11 + 31, "iPhone 12", 9) == 0);
        CHECK(memcmp(four + 179 + 37 + 11 + 61, "\r\n", 2) == 0);
    }
    wt_db_close(&db);

    /* corrupt line is reported with its file and line number */
    char *tp = wt_path_join(g_tmp, "tickets.tsv");
    FILE *fp = fopen(tp, "ab");
    fputs("garbage\n", fp);
    fclose(fp);
    free(tp);
    wt_db_error err;
    CHECK(wt_db_open(&db, g_tmp, false, &err) == WT_ERR_PARSE);
    CHECK(err.file && strcmp(err.file, "tickets.tsv") == 0);
    CHECK_EQ_I(err.line, 3);

    rm_file(g_tmp, "data.lock");
    cleanup_tmp_dir();
}

/* Files saved by early Windows builds hold ANSI (Latin-1) bytes, not UTF-8. */
static void test_legacy_encoding(void)
{
    make_tmp_dir("enc");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    char *path = wt_path_join(g_tmp, "settings.tsv");
    FILE *fp = wt_fopen(path, "wb");
    CHECK(fp != NULL);
    if (fp) {
        fputs("# bookr-settings v1\ncurrency\t\xA3\nshop_name\tCaf\xC3\xA9 Z\xC3\xB6\n", fp);
        fclose(fp);
    }
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    CHECK_STR(db.settings.currency, "\xC2\xA3");             /* pound sign repaired */
    CHECK_STR(db.settings.shop_name, "Caf\xC3\xA9 Z\xC3\xB6"); /* valid line kept as is */
    wt_db_close(&db);
    free(path);
    cleanup_tmp_dir();
}

static void test_stock_items(void)
{
    wt_stock_item s;
    wt_stock_init(&s);
    CHECK(s.price == WT_PRICE_FLEXIBLE && s.taxable && s.web);
    CHECK(wt_stock_validate(&s) == WT_ERR_INVALID); /* no number/description */
    WT_SET(s.number, "5012345678900");
    WT_SET(s.description, "Coolant 5L");
    WT_SET(s.category, "Coolants");
    CHECK(wt_stock_validate(&s) == WT_OK);

    CHECK(wt_stock_number_valid("ABC-123"));
    CHECK(!wt_stock_number_valid("has space"));
    CHECK(!wt_stock_number_valid("a/b"));
    CHECK(!wt_stock_number_valid("123456789012345")); /* 15 chars */
    CHECK(!wt_stock_number_valid(""));

    CHECK(wt_stock_matches(&s, "50123"));   /* number prefix */
    CHECK(!wt_stock_matches(&s, "2345"));   /* not a prefix of the number */
    CHECK(wt_stock_matches(&s, "coolant")); /* description */
    CHECK(wt_stock_matches(&s, "ants"));    /* category */

    CHECK_EQ_I(wt_stock_markup_price(1000, 5000), 1500);
    CHECK_EQ_I(wt_stock_markup_price(333, 3333), 444); /* 3.33 + 1.11 */
}

static bool file_contains(const char *path, const char *needle)
{
    FILE *fp = wt_fopen(path, "rb");
    if (!fp)
        return false;
    static char buf[65536];
    size_t n = fread(buf, 1, sizeof buf - 1, fp);
    fclose(fp);
    buf[n] = 0;
    return strstr(buf, needle) != NULL;
}

static void test_stock_db(void)
{
    make_tmp_dir("stock");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    db.settings.markup_bp = 5000; /* 50% */

    /* auto numbering + price from markup */
    wt_stock_item fan;
    wt_stock_init(&fan);
    WT_SET(fan.description, "Cooling fan");
    WT_SET(fan.category, "Parts");
    fan.cost = 1000;
    fan.quantity = 5;
    fan.reorder_level = 2;
    CHECK(wt_db_add_stock(&db, &fan) == WT_OK);
    CHECK_STR(fan.number, "000001");
    CHECK_EQ_I(fan.price, 1500);

    /* custom number, flexible price (no cost -> markup does not apply) */
    wt_stock_item cable;
    wt_stock_init(&cable);
    WT_SET(cable.number, "CAB-1");
    WT_SET(cable.description, "Cable, sold by the metre");
    WT_SET(cable.unit, "metre");
    cable.quantity = 100;
    cable.taxable = false;
    CHECK(wt_db_add_stock(&db, &cable) == WT_OK);
    CHECK(cable.price == WT_PRICE_FLEXIBLE);
    wt_stock_item dup = cable;
    CHECK(wt_db_add_stock(&db, &dup) == WT_ERR_DUPLICATE);

    /* resolve: exact, unique search, ambiguous, none */
    wt_stock_item *it;
    CHECK(wt_db_resolve_stock(&db, "CAB-1", &it) == WT_OK && it && strcmp(it->number, "CAB-1") == 0);
    CHECK(wt_db_resolve_stock(&db, "fan", &it) == WT_OK && it && strcmp(it->number, "000001") == 0);
    CHECK(wt_db_resolve_stock(&db, "c", &it) == WT_ERR_DUPLICATE); /* "Cooling", "Cable" */
    CHECK(wt_db_resolve_stock(&db, "zzz", &it) == WT_ERR_NOT_FOUND);

    /* a repair ticket draws from inventory */
    wt_customer c = {0};
    WT_SET(c.name, "Grace Hopper");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    wt_ticket t;
    wt_ticket_init(&t);
    t.customer_no = c.number;
    t.received = wt_date_today();
    WT_SET(t.description, "Overheating");
    CHECK(wt_db_add_ticket(&db, &t) == WT_OK);
    wt_ticket *rt = wt_db_ticket(&db, t.number);

    CHECK(wt_db_charge_stock(&db, rt, "000001", 2, -1, 1000) == WT_OK); /* 10% off */
    CHECK_EQ_I(wt_db_stock(&db, "000001")->quantity, 3);
    CHECK_EQ_I(rt->charges[0].unit, 1500);
    CHECK(rt->charges[0].inventory && rt->charges[0].taxable);
    CHECK_EQ_I(wt_charge_amount(&rt->charges[0]), 2700);

    /* flexible price needs an explicit one; tax flag copied from the item */
    CHECK(wt_db_charge_stock(&db, rt, "CAB-1", 3, -1, 0) == WT_ERR_INVALID);
    CHECK(wt_db_charge_stock(&db, rt, "CAB-1", 3, 250, 0) == WT_OK);
    CHECK(!rt->charges[1].taxable);
    CHECK_EQ_I(wt_db_stock(&db, "CAB-1")->quantity, 97);
    CHECK(wt_db_charge_stock(&db, rt, "NOPE", 1, 100, 0) == WT_ERR_NOT_FOUND);
    CHECK(wt_db_charge_stock(&db, rt, "CAB-1", 0, 100, 0) == WT_ERR_INVALID);

    /* repairs at cost */
    db.settings.repairs_at_cost = true;
    CHECK(wt_db_charge_stock(&db, rt, "000001", 1, -1, 0) == WT_OK);
    CHECK_EQ_I(rt->charges[2].unit, 1000);
    db.settings.repairs_at_cost = false;

    /* removing an inventory line puts it back; non-inventory lines don't */
    CHECK(wt_db_remove_charge(&db, rt, 2) == WT_OK);
    CHECK_EQ_I(wt_db_stock(&db, "000001")->quantity, 3);
    wt_charge part = {.kind = WT_CHARGE_STOCK, .quantity = 1, .unit = 999};
    WT_SET(part.description, "Special order screen");
    WT_SET(part.stock_no, "000001"); /* same number, but not from inventory */
    CHECK(wt_ticket_add_charge(rt, &part) == WT_OK);
    CHECK(wt_db_remove_charge(&db, rt, rt->ncharges - 1) == WT_OK);
    CHECK_EQ_I(wt_db_stock(&db, "000001")->quantity, 3);

    /* overselling goes negative rather than failing */
    CHECK(wt_db_charge_stock(&db, rt, "000001", 5, -1, 0) == WT_OK);
    CHECK_EQ_I(wt_db_stock(&db, "000001")->quantity, -2);
    CHECK(wt_db_remove_charge(&db, rt, rt->ncharges - 1) == WT_OK);

    /* walk-in sale with separate M numbering */
    db.settings.separate_sale_numbers = true;
    wt_ticket sale;
    wt_ticket_init(&sale);
    sale.sale = true;
    sale.customer_no = WT_WALK_IN;
    sale.received = wt_date_today();
    WT_SET(sale.description, "Merchandise sale");
    CHECK(wt_db_charge_stock(&db, &sale, "000001", 1, -1, 0) == WT_OK);
    CHECK(wt_db_add_ticket(&db, &sale) == WT_OK);
    CHECK_STR(sale.number, "M0000001");
    CHECK_EQ_I(wt_db_stock(&db, "000001")->quantity, 2);

    /* walk-in is only for sales */
    wt_ticket bad;
    wt_ticket_init(&bad);
    bad.customer_no = WT_WALK_IN;
    bad.received = wt_date_today();
    WT_SET(bad.description, "x");
    CHECK(wt_db_add_ticket(&db, &bad) == WT_ERR_NOT_FOUND);

    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);

    /* everything survives a reload */
    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    CHECK_EQ_I(db.nstock, 2);
    CHECK_EQ_I(wt_db_stock(&db, "000001")->quantity, 2);
    CHECK(wt_db_stock(&db, "CAB-1")->price == WT_PRICE_FLEXIBLE);
    CHECK(!wt_db_stock(&db, "CAB-1")->taxable);
    wt_ticket *ls = wt_db_ticket(&db, "M0000001");
    CHECK(ls && ls->sale && ls->customer_no == WT_WALK_IN && ls->ncharges == 1);
    rt = wt_db_ticket(&db, t.number);
    CHECK(rt && rt->ncharges == 2 && rt->charges[0].inventory && rt->charges[1].inventory);
    CHECK_EQ_I(db.settings.markup_bp, 5000);
    CHECK(db.settings.separate_sale_numbers);

    /* webstock.dat record layout, as read by stock_1.php / stock_2.php */
    char *ws = wt_path_join(g_tmp, "webstock.dat");
    FILE *fp = fopen(ws, "wb+");
    CHECK(wt_weblink_write_stock_record(fp, wt_db_stock(&db, "000001")) == WT_OK);
    CHECK(wt_weblink_write_stock_record(fp, wt_db_stock(&db, "CAB-1")) == WT_OK);
    long size = ftell(fp);
    rewind(fp);
    char rec[256] = {0};
    size_t got = fread(rec, 1, sizeof rec - 1, fp);
    fclose(fp);
    free(ws);
    CHECK_EQ_I(size, 2 * 99); /* 14+30+16+10+8+20 + LF */
    CHECK_EQ_I(got, (size_t)size);
    CHECK(strncmp(rec, "000001        Cooling fan", 25) == 0);
    CHECK(strncmp(rec + 60, "15.00     2       Parts", 23) == 0);
    CHECK(rec[98] == '\n');
    CHECK(strncmp(rec + 99 + 44, "metre", 5) == 0);
    CHECK(strncmp(rec + 99 + 60, "          97      ", 18) == 0); /* blank price */

    /* a new shop's files are protected: a line of PHP first, then the same data */
    CHECK(db.settings.weblink_protect);
    CHECK(wt_weblink_export(&db, g_tmp) == WT_OK);
    char *cu = wt_path_join(g_tmp, "currency.dat.php");
    CHECK(file_contains(cu, "<?php http_response_code(404); exit; __halt_compiler(); ?>\n\xC2\xA3"));
    free(cu);
    cu = wt_path_join(g_tmp, "currency.dat");
    CHECK(!wt_file_exists(cu));
    free(cu);

    /* the full export writes all four files, and removes the protected ones */
    CHECK(wt_settings_set(&db.settings, "weblink_protect", "no") == WT_OK);
    CHECK(wt_weblink_export(&db, g_tmp) == WT_OK);
    for (size_t i = 0; i < WT_WEBLINK_FILE_COUNT; i++) {
        char *a = wt_path_join(g_tmp, wt_weblink_names(false)[i]);
        char *b = wt_path_join(g_tmp, wt_weblink_names(true)[i]);
        CHECK(wt_file_exists(a) && !wt_file_exists(b));
        free(a);
        free(b);
    }
    cu = wt_path_join(g_tmp, "currency.dat");
    fp = fopen(cu, "rb");
    char cur[8] = {0};
    CHECK(fp && fread(cur, 1, sizeof cur - 1, fp) == 2);
    if (fp)
        fclose(fp);
    CHECK_STR(cur, "\xC2\xA3");
    free(cu);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

/* A ticket for customer cust with one flat, taxable charge of amount cents. */
static void add_flat_ticket(wt_db *db, uint32_t cust, wt_cents amount, const char *desc,
                            char number[WT_TICKET_NO_LEN + 1])
{
    wt_ticket t;
    wt_ticket_init(&t);
    t.customer_no = cust;
    t.received = (wt_date){2026, 11, 2};
    WT_SET(t.description, desc);
    wt_charge ch = {.kind = WT_CHARGE_LABOUR_FLAT, .quantity = 1, .unit = amount, .taxable = true};
    WT_SET(ch.description, "Repair");
    CHECK(wt_ticket_add_charge(&t, &ch) == WT_OK);
    CHECK(wt_db_add_ticket(db, &t) == WT_OK);
    wt_strcpy(number, WT_TICKET_NO_LEN + 1, t.number);
    wt_ticket_free(&t);
}

static void test_accounts(void)
{
    make_tmp_dir("acct");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK(wt_settings_set(&db.settings, "tax_rate", "20") == WT_OK);
    CHECK(wt_settings_set(&db.settings, "shop_address", "1 High St <Falkirk>") == WT_OK);

    wt_customer c = {0};
    WT_SET(c.name, "Ada & Co");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    wt_account_holder h = {0};
    WT_SET(h.name, "Maker Warranty");
    CHECK(wt_db_add_holder(&db, &h) == WT_OK);
    CHECK_EQ_I(h.number, 1);
    wt_account_holder h2 = {0};
    CHECK(wt_db_add_holder(&db, &h2) == WT_ERR_INVALID); /* no name */

    char t1[WT_TICKET_NO_LEN + 1], t2[WT_TICKET_NO_LEN + 1], t3[WT_TICKET_NO_LEN + 1];
    add_flat_ticket(&db, c.number, 10000, "Screen", t1); /* 120.00 with tax */
    add_flat_ticket(&db, c.number, 5000, "Battery", t2); /* 60.00 */
    add_flat_ticket(&db, c.number, 2500, "Cleanup", t3); /* 30.00, paid in cash */
    wt_account own = {WT_ACCOUNT_CUSTOMER, c.number}, maker = {WT_ACCOUNT_HOLDER, 1};

    /* closing */
    wt_ticket *a = wt_db_ticket(&db, t1), *b = wt_db_ticket(&db, t2), *x = wt_db_ticket(&db, t3);
    wt_date nov = {2026, 11, 20}, dec = {2026, 12, 3};
    CHECK(wt_db_close_ticket(&db, x, "Cash", 0, 1, nov) == WT_ERR_INVALID); /* holder w/o account */
    CHECK(wt_db_close_ticket(&db, a, "Post to account", 0, 9, nov) == WT_ERR_NOT_FOUND);
    CHECK(!a->closed);
    CHECK(wt_db_close_ticket(&db, a, "post to ACCOUNT", 0, 0, nov) == WT_OK);
    CHECK_STR(a->payment_method, "Post to account"); /* normalised */
    CHECK(wt_ticket_on_account(a));
    CHECK(wt_db_close_ticket(&db, b, "Post to account", 0, 1, dec) == WT_OK);
    CHECK(wt_db_close_ticket(&db, x, "Cash", 0, 0, nov) == WT_OK);
    CHECK(!wt_ticket_on_account(x));
    CHECK_EQ_I(wt_db_ticket_due(&db, x), 0);
    CHECK_EQ_I(wt_db_account_balance(&db, own), 12000);
    CHECK_EQ_I(wt_db_account_balance(&db, maker), 6000);

    /* payments */
    wt_payment p = {.date = dec, .time = -1, .account = own, .amount = 2000};
    WT_SET(p.ticket, t1);
    WT_SET(p.method, "Cheque");
    CHECK(wt_db_add_payment(&db, &p) == WT_OK);
    CHECK_EQ_I(p.id, 1);
    CHECK_EQ_I(wt_db_ticket_due(&db, a), 10000);
    wt_payment too_much = p;
    too_much.amount = 10001;
    CHECK(wt_db_add_payment(&db, &too_much) == WT_ERR_INVALID);
    wt_payment wrong_acct = p;
    wrong_acct.account = maker;
    CHECK(wt_db_add_payment(&db, &wrong_acct) == WT_ERR_CONFLICT);
    wt_payment not_on_acct = p;
    WT_SET(not_on_acct.ticket, t3);
    CHECK(wt_db_add_payment(&db, &not_on_acct) == WT_ERR_CONFLICT);
    wt_payment by_account = p;
    WT_SET(by_account.method, "Post to account");
    CHECK(wt_db_add_payment(&db, &by_account) == WT_ERR_INVALID);
    wt_payment rest = p;
    rest.amount = 10000;
    rest.date = (wt_date){2027, 1, 5};
    CHECK(wt_db_add_payment(&db, &rest) == WT_OK);
    CHECK_EQ_I(wt_db_ticket_due(&db, a), 0);
    CHECK_EQ_I(wt_db_account_balance(&db, own), 0);

    /* reopening and removal rules */
    CHECK(wt_db_reopen_ticket(&db, a) == WT_ERR_CONFLICT);
    CHECK(wt_db_remove_holder(&db, 1) == WT_ERR_CONFLICT);
    CHECK(wt_db_cancel_payment(&db, rest.id) == WT_OK);
    CHECK(wt_db_cancel_payment(&db, rest.id) == WT_ERR_CONFLICT);
    CHECK(wt_db_cancel_payment(&db, 99) == WT_ERR_NOT_FOUND);
    CHECK_EQ_I(wt_db_account_balance(&db, own), 10000);
    CHECK(wt_db_remove_customer(&db, c.number) == WT_ERR_CONFLICT); /* owes money */

    /* statements: November posted 120.00; December 20.00 paid; January
       payment cancelled */
    wt_statement_totals f = wt_statement_figures(&db, own, 2026, 11);
    CHECK_EQ_I(f.opening, 0);
    CHECK_EQ_I(f.posted, 12000);
    CHECK_EQ_I(f.received, 0);
    CHECK_EQ_I(f.closing, 12000);
    f = wt_statement_figures(&db, own, 2026, 12);
    CHECK_EQ_I(f.opening, 12000);
    CHECK_EQ_I(f.received, 2000);
    CHECK_EQ_I(f.closing, 10000);
    f = wt_statement_figures(&db, maker, 2026, 12);
    CHECK_EQ_I(f.posted, 6000);
    CHECK_EQ_I(f.closing, 6000);

    /* save and load again */
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    CHECK_EQ_I(db.nholders, 1);
    CHECK_STR(db.holders[0].name, "Maker Warranty");
    CHECK_EQ_I(db.npayments, 2);
    CHECK(db.payments[1].cancelled);
    CHECK_STR(db.payments[0].method, "Cheque");
    b = wt_db_ticket(&db, t2);
    CHECK(b && b->account_holder == 1 && b->closed_on.month == 12);
    CHECK_EQ_I(wt_db_account_balance(&db, own), 10000);
    CHECK_EQ_I(wt_db_account_balance(&db, maker), 6000);
    CHECK_STR(db.settings.shop_address, "1 High St <Falkirk>");

    /* printable pages */
    char *inv = wt_path_join(g_tmp, "inv.html"), *st = wt_path_join(g_tmp, "st.html");
    const char *one[] = {t1};
    CHECK(wt_invoice_write(&db, one, 1, dec, inv) == WT_OK);
    CHECK(file_contains(inv, "Ada &amp; Co"));          /* escaped */
    CHECK(file_contains(inv, "1 High St &lt;Falkirk&gt;"));
    CHECK(file_contains(inv, "Paid on account"));
    CHECK(file_contains(inv, "100.00"));                /* still due */
    const char *mixed[] = {t1, t2};
    CHECK(wt_invoice_write(&db, mixed, 2, dec, inv) == WT_ERR_CONFLICT);
    const char *missing[] = {"77"};
    CHECK(wt_invoice_write(&db, missing, 1, dec, inv) == WT_ERR_NOT_FOUND);
    CHECK(wt_statement_write(&db, own, 2026, 12, dec, st) == WT_OK);
    CHECK(file_contains(st, "Balance brought forward"));
    CHECK(file_contains(st, "December 2026"));
    CHECK(wt_statement_write(&db, own, 2026, 13, dec, st) == WT_ERR_INVALID);
    CHECK(wt_statement_write(&db, (wt_account){WT_ACCOUNT_HOLDER, 5}, 2026, 12, dec, st) ==
          WT_ERR_NOT_FOUND);
    free(inv);
    free(st);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

static void test_ticket_list_columns(void)
{
    /* files written before stage 4 (20 columns) still load; closed tickets
       get a closing date from their collection date */
    make_tmp_dir("old");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    char *path = wt_path_join(g_tmp, "customers.tsv");
    FILE *fp = wt_fopen(path, "wb");
    if (fp) {
        fputs("# bookr-customers v1\n1\tAda\t\t\t\t\t\t\t\t\n", fp);
        fclose(fp);
    }
    free(path);
    path = wt_path_join(g_tmp, "tickets.tsv");
    fp = wt_fopen(path, "wb");
    CHECK(fp != NULL);
    if (fp) {
        fputs("# bookr-tickets v1\n"
              "00000001\t1\t2026-10-01\t\t\tSN\tOld job\t\t\t\t0\t2026-10-04\t-1\t1\t0\t\t1\t"
              "Post to account\t0\t0\n",
              fp);
        fclose(fp);
    }
    free(path);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    wt_ticket *t = wt_db_ticket(&db, "1");
    CHECK(t != NULL);
    if (t) {
        CHECK(t->closed_on.year == 2026 && t->closed_on.month == 10 && t->closed_on.day == 4);
        CHECK(wt_ticket_on_account(t));
        CHECK(!t->completed);
        t->completed = true;
    }
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    t = wt_db_ticket(&db, "1");
    CHECK(t && t->completed && t->closed_on.day == 4);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

/* Longest line of text-mode output, in characters (UTF-8 aware). */
static int longest_line(const wt_buf *b)
{
    int best = 0, cur = 0;
    for (size_t i = 0; i < b->len; i++) {
        unsigned char c = (unsigned char)b->data[i];
        if (c == '\n') {
            cur = 0;
        } else if ((c & 0xC0) != 0x80 && ++cur > best) {
            best = cur;
        }
    }
    return best;
}

static bool buf_has(const wt_buf *b, const void *needle, size_t n)
{
    for (size_t i = 0; i + n <= b->len; i++)
        if (memcmp(b->data + i, needle, n) == 0)
            return true;
    return false;
}

static void test_receipt(void)
{
    char out[32];
    CHECK_EQ_I(wt_to_cp437("\xC2\xA3" "5", out, sizeof out), 2); /* £5 */
    CHECK(out[0] == (char)0x9C && out[1] == '5');
    wt_to_cp437("Zo\xC3\xAB \xC3\x89", out, sizeof out); /* Zoë É */
    CHECK(out[2] == (char)0x89 && out[4] == (char)0x90);
    wt_to_cp437("\xE2\x82\xAC" "9", out, sizeof out); /* euro sign */
    CHECK_STR(out, "EUR9");
    wt_to_cp437("\xC3\x83\xC5\x81\xE2\x80\x9Chi\xE2\x80\x9D\tx", out, sizeof out); /* Ã Ł “hi” TAB */
    CHECK_STR(out, "A?\"hi\" x");
    wt_to_cp437("\xC3", out, sizeof out); /* cut-off sequence */
    CHECK_STR(out, "?");
    CHECK_EQ_I(wt_to_cp437("abcdef", out, 4), 3); /* never overflows */
    CHECK_STR(out, "abc");

    make_tmp_dir("slip");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK(wt_settings_set(&db.settings, "shop_name", "Fone Unlocker Falkirk") == WT_OK);
    CHECK(wt_settings_set(&db.settings, "currency", "\xC2\xA3") == WT_OK);
    CHECK(wt_settings_set(&db.settings, "receipt_width", "48") == WT_OK);
    CHECK(wt_settings_set(&db.settings, "receipt_width", "100") != WT_OK);
    wt_customer c = {0};
    WT_SET(c.name, "Zo\xC3\xAB \xC3\x85ngstr\xC3\xB6m");
    WT_SET(c.phone, "07700 900123");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    char no[WT_TICKET_NO_LEN + 1];
    add_flat_ticket(&db, c.number, 8999,
                    "Supercalifragilisticexpialidociousandthensome-word screen", no);
    wt_ticket *t = wt_db_ticket(&db, no);
    CHECK(t != NULL);
    if (!t) {
        wt_db_close(&db);
        return;
    }
    t->deposit = 2000;
    WT_SET(t->deposit_method, "Cash");

    /* plain-text preview */
    wt_buf b = {0};
    CHECK(wt_receipt_ticket(&db, t, WT_RECEIPT_TEXT, &b) == WT_OK);
    CHECK(buf_has(&b, "WORK TICKET", 11));
    CHECK(buf_has(&b, "Zo\xC3\xAB \xC3\x85ngstr\xC3\xB6m", 13));
    CHECK(buf_has(&b, "-\xC2\xA3" "20.00", 8));
    CHECK(buf_has(&b, "Balance", 7));
    CHECK(!buf_has(&b, "\x1B", 1)); /* no printer commands */
    CHECK(longest_line(&b) <= 48);
    wt_buf_free(&b);

    CHECK(wt_settings_set(&db.settings, "receipt_width", "32") == WT_OK);
    b = (wt_buf){0};
    CHECK(wt_receipt_ticket(&db, t, WT_RECEIPT_TEXT, &b) == WT_OK);
    CHECK(longest_line(&b) <= 32); /* the over-long word is broken too */
    wt_buf_free(&b);

    /* printer commands */
    CHECK(wt_settings_set(&db.settings, "receipt_width", "48") == WT_OK);
    CHECK(wt_settings_set(&db.settings, "receipt_copies", "2") == WT_OK);
    b = (wt_buf){0};
    CHECK(wt_receipt_ticket(&db, t, WT_RECEIPT_ESCPOS, &b) == WT_OK);
    CHECK(b.len > 3 && memcmp(b.data, "\x1B@\x1Bt\0", 5) == 0); /* reset, code page 437 */
    CHECK(buf_has(&b, "\x9C" "89.99", 6));                    /* £ in code page 437 */
    CHECK(buf_has(&b, "CUSTOMER COPY", 13) && buf_has(&b, "SHOP COPY", 9));
    CHECK(buf_has(&b, "\x1Dk\x04", 3));                       /* CODE39 barcode */
    CHECK(b.len > 4 && memcmp(b.data + b.len - 4, "\x1DV\x42\0", 4) == 0); /* cut */
    wt_buf_free(&b);
    CHECK(wt_settings_set(&db.settings, "receipt_copies", "1") == WT_OK);
    CHECK(wt_settings_set(&db.settings, "receipt_cut", "no") == WT_OK);
    b = (wt_buf){0};
    CHECK(wt_receipt_ticket(&db, t, WT_RECEIPT_ESCPOS, &b) == WT_OK);
    CHECK(!buf_has(&b, "\x1DV", 2) && !buf_has(&b, "SHOP COPY", 9));
    wt_buf_free(&b);

    /* QR code to the WebLink status page */
    { wt_settings d; wt_settings_defaults(&d); CHECK(d.receipt_qr && !d.weblink_url[0]); } /* on, no page yet */
    CHECK(!buf_has(&b, "ticket=", 7));
    CHECK(wt_settings_set(&db.settings, "weblink_url", "ftp://x") == WT_ERR_INVALID);
    CHECK(wt_settings_set(&db.settings, "weblink_url", "https://a b") == WT_ERR_INVALID);
    CHECK(wt_settings_set(&db.settings, "weblink_url", "https://shop.example/repairs/") == WT_OK);
    CHECK(wt_settings_set(&db.settings, "receipt_qr", "yes") == WT_OK);
    b = (wt_buf){0};
    CHECK(wt_receipt_ticket(&db, t, WT_RECEIPT_ESCPOS, &b) == WT_OK);
    CHECK(buf_has(&b, "\x1D(k\x04\0" "1A2", 8));               /* QR model 2 */
    CHECK(buf_has(&b, "1P0https://shop.example/repairs/?ticket=", 40));
    CHECK(buf_has(&b, "&tel=0123", 9));
    CHECK(buf_has(&b, "\x1D(k\x03\0" "1Q0", 8));               /* print it */
    CHECK(buf_has(&b, "Scan to track your repair", 25));
    wt_buf_free(&b);
    b = (wt_buf){0};
    CHECK(wt_receipt_ticket(&db, t, WT_RECEIPT_TEXT, &b) == WT_OK);
    CHECK(buf_has(&b, "Track your repair:", 18) && longest_line(&b) <= 48);
    wt_buf_free(&b);
    /* no phone number: the status page couldn't find it, so no code */
    for (size_t i = 0; i < db.ncustomers; i++)
        if (db.customers[i].number == t->customer_no) {
            CHECK(strcmp(db.customers[i].phone, "07700 900123") == 0);
            db.customers[i].phone[0] = 0;
            db.customers[i].mobile[0] = 0;
        }
    b = (wt_buf){0};
    CHECK(wt_receipt_ticket(&db, t, WT_RECEIPT_ESCPOS, &b) == WT_OK);
    CHECK(!buf_has(&b, "\x1D(k", 3) && !buf_has(&b, "Scan to track", 13));
    wt_buf_free(&b);
    CHECK(wt_settings_set(&db.settings, "receipt_qr", "no") == WT_OK);

    /* test slip: the ruler fills exactly one line */
    b = (wt_buf){0};
    CHECK(wt_receipt_test(&db.settings, WT_RECEIPT_TEXT, &b) == WT_OK);
    CHECK(buf_has(&b, "\n123456789012345678901234567890123456789012345678\n", 50));
    CHECK(longest_line(&b) <= 48);
    wt_buf_free(&b);
    CHECK(wt_receipt_test(&db.settings, WT_RECEIPT_TEXT, &b) == WT_OK);
    CHECK(buf_has(&b, "Euro: EUR5.00", 13)); /* code page 437 has no euro sign */
    wt_buf_free(&b);

    /* text as pictures: the preview shows every character as typed */
    CHECK(wt_settings_set(&db.settings, "receipt_image", "maybe") == WT_ERR_INVALID);
    CHECK(wt_settings_set(&db.settings, "receipt_image", "yes") == WT_OK && db.settings.receipt_image);
    CHECK(wt_receipt_test(&db.settings, WT_RECEIPT_TEXT, &b) == WT_OK);
    CHECK(buf_has(&b, "Euro: \xE2\x82\xAC" "5.00", 13) && buf_has(&b, "\xC5\x82 \xC5\x91", 5));
    CHECK(longest_line(&b) <= 48 * 2);
    wt_buf_free(&b);
    CHECK(wt_receipt_ticket(&db, t, WT_RECEIPT_ESCPOS, &b) == WT_OK);
#ifdef _WIN32
    /* GS v 0 pictures, 72 bytes (576 dots) a row; no text bytes; barcode stays a command */
    CHECK(buf_has(&b, "\x1D" "v0\0\x48\0", 6) && buf_has(&b, "\x1D" "k\x04", 3));
    CHECK(!buf_has(&b, "Booked in", 9));
#endif
    wt_buf_free(&b);
    CHECK(wt_settings_set(&db.settings, "receipt_image", "no") == WT_OK);

    CHECK(wt_print_raw("", "x", "a", 1) == WT_ERR_INVALID);
#ifdef _WIN32
    CHECK(wt_print_raw("No Such Printer 7f3a", "x", "a", 1) == WT_ERR_NOT_FOUND);
#endif
    wt_db_close(&db);
    cleanup_tmp_dir();
}

static void count_quote(const wt_quote *q, void *ctx)
{
    (void)q;
    ++*(int *)ctx;
}

static void count_order(const wt_order *o, void *ctx)
{
    (void)o;
    ++*(size_t *)ctx;
}

static void test_orders(void)
{
    char no[WT_ORDER_NO_LEN + 1];
    CHECK(wt_order_normalize_no("7", no) == WT_OK && strcmp(no, "P0000007") == 0);
    CHECK(wt_order_normalize_no("p7", no) == WT_OK && strcmp(no, "P0000007") == 0);
    CHECK(wt_order_normalize_no("Q7", no) != WT_OK);
    CHECK(wt_order_normalize_no("0", no) != WT_OK);

    make_tmp_dir("order");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);

    wt_supplier sup = {0};
    WT_SET(sup.name, "Parts Direct Ltd");
    WT_SET(sup.contact, "Sales desk");
    WT_SET(sup.address1, "Unit 4, Trade Park");
    CHECK(wt_db_add_supplier(&db, &sup) == WT_OK);
    CHECK_EQ_I(sup.number, 1);
    wt_supplier bad = {0};
    CHECK(wt_db_add_supplier(&db, &bad) == WT_ERR_INVALID); /* no name */

    wt_stock_item a = {0}, b = {0};
    WT_SET(a.description, "iPhone 13 screen");
    a.cost = 4000;
    a.price = 9000;
    a.quantity = 1;
    a.order_qty = 5;
    a.taxable = true;
    CHECK(wt_db_add_stock(&db, &a) == WT_OK);
    WT_SET(b.description, "USB-C cable");
    b.cost = 150;
    b.price = 499;
    b.taxable = true;
    CHECK(wt_db_add_stock(&db, &b) == WT_OK);

    wt_order o;
    wt_order_init(&o);
    o.supplier_no = 9;
    CHECK(wt_db_add_order(&db, &o) == WT_ERR_NOT_FOUND); /* no such supplier */
    o.supplier_no = sup.number;
    CHECK(wt_db_add_order(&db, &o) == WT_OK);
    CHECK_STR(o.number, "P0000001");
    wt_order *po = wt_db_order(&db, "1");
    CHECK(po != NULL);
    if (!po) {
        wt_db_close(&db);
        cleanup_tmp_dir();
        return;
    }
    CHECK(wt_order_state_of(po) == WT_ORDER_EMPTY);

    /* defaults: order quantity, cost, and the stock number as the code */
    CHECK(wt_db_order_add_item(&db, po, a.number, 0, -1, NULL) == WT_OK);
    CHECK_EQ_I(po->lines[0].qty, 5);
    CHECK_EQ_I(po->lines[0].cost, 4000);
    CHECK_STR(po->lines[0].supplier_code, a.number);
    CHECK(wt_db_order_add_item(&db, po, b.number, 0, 120, "CAB-C1") == WT_OK);
    CHECK_EQ_I(po->lines[1].qty, 1); /* no order quantity set */
    CHECK(wt_db_order_add_item(&db, po, a.number, 1, -1, NULL) == WT_ERR_DUPLICATE);
    CHECK(wt_db_order_add_item(&db, po, "999999", 1, -1, NULL) == WT_ERR_NOT_FOUND);
    CHECK(wt_db_order_set_line(&db, po, 1, 20, 120, NULL) == WT_OK);
    CHECK(wt_db_order_set_line(&db, po, 1, 0, 120, NULL) == WT_ERR_INVALID);
    CHECK_EQ_I(wt_order_total(po), 5 * 4000 + 20 * 120);
    CHECK(wt_order_state_of(po) == WT_ORDER_OPEN);

    /* receive part of a line, with a new cost and a 100% markup */
    wt_date day = {2026, 12, 11};
    wt_price_rule keep = {WT_PRICE_KEEP, 0}, markup = {WT_PRICE_MARKUP, 10000};
    CHECK(wt_db_order_receive(&db, po, 0, 2, 4500, markup, day) == WT_OK);
    const wt_stock_item *sa = wt_db_stock(&db, a.number);
    CHECK(sa && sa->quantity == 3 && sa->cost == 4500 && sa->price == 9000);
    CHECK(wt_order_state_of(po) == WT_ORDER_PART);
    CHECK(wt_db_order_receive(&db, po, 0, 4, -1, keep, day) == WT_ERR_INVALID); /* 3 left */
    CHECK(wt_db_order_set_line(&db, po, 0, 1, 4500, NULL) == WT_ERR_INVALID); /* < received */
    CHECK(wt_db_order_remove_line(&db, po, 0) == WT_ERR_CONFLICT);
    CHECK(wt_db_remove_order(&db, po->number) == WT_ERR_CONFLICT);
    CHECK(wt_db_remove_supplier(&db, sup.number) == WT_ERR_CONFLICT);

    /* receive the rest, keeping prices; then a set price */
    size_t count = 0;
    wt_price_rule set = {WT_PRICE_SET, 450};
    CHECK(wt_db_order_receive(&db, po, 1, 0, -1, set, day) == WT_OK);
    const wt_stock_item *sb = wt_db_stock(&db, b.number);
    CHECK(sb && sb->quantity == 20 && sb->price == 450 && sb->cost == 120);
    CHECK(wt_db_order_receive_all(&db, po, keep, day, &count) == WT_OK);
    CHECK_EQ_I(count, 1);
    sa = wt_db_stock(&db, a.number);
    CHECK(sa && sa->quantity == 6 && sa->price == 9000);
    CHECK(wt_order_state_of(po) == WT_ORDER_COMPLETE);

    /* the supplier's code is remembered on the next order */
    wt_order o2;
    wt_order_init(&o2);
    o2.supplier_no = sup.number;
    CHECK(wt_db_add_order(&db, &o2) == WT_OK);
    CHECK_STR(o2.number, "P0000002");
    wt_order *p2 = wt_db_order(&db, "P0000002");
    CHECK(p2 && wt_db_order_add_item(&db, p2, b.number, 3, -1, NULL) == WT_OK);
    CHECK(p2 && strcmp(p2->lines[0].supplier_code, "CAB-C1") == 0);
    CHECK(p2 && p2->lines[0].cost == 120);
    CHECK(p2 && wt_db_order_remove_line(&db, p2, 0) == WT_OK);

    size_t hits = 0;
    CHECK_EQ_I(wt_db_find_orders(&db, "parts direct", count_order, &hits), 2);
    CHECK_EQ_I(wt_db_find_orders(&db, "cab-c1", count_order, &hits), 1);
    CHECK_EQ_I(wt_db_find_orders(&db, "p2", count_order, &hits), 1);
    CHECK(wt_db_save(&db) == WT_OK);

    /* the page */
    char *page = wt_path_join(g_tmp, "order.html");
    CHECK(page && wt_order_write(&db, wt_db_order(&db, "1"), page) == WT_OK);
    CHECK(page && file_contains(page, "CAB-C1"));
    CHECK(page && file_contains(page, "Parts Direct Ltd"));
    free(page);
    wt_db_close(&db);

    /* round trip */
    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    CHECK_EQ_I(db.nsuppliers, 1);
    CHECK_EQ_I(db.norders, 2);
    po = wt_db_order(&db, "P0000001");
    CHECK(po && po->nlines == 2 && po->lines[0].received == 5 && po->lines[0].cost == 4500);
    CHECK(po && wt_date_compare(po->lines[0].received_on, day) == 0);
    CHECK(po && strcmp(po->lines[1].supplier_code, "CAB-C1") == 0);
    const wt_stock_item *ra = wt_db_stock(&db, a.number);
    CHECK(ra && ra->order_qty == 5);
    wt_db_close(&db);

    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK(wt_db_remove_order(&db, "P0000002") == WT_OK);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);

    /* a stock.tsv from before order quantities (10 columns) still loads */
    char *sp = wt_path_join(g_tmp, "stock.tsv");
    FILE *fp = sp ? fopen(sp, "wb") : NULL;
    if (fp) {
        fputs("# bookr-stock v1\n000009\tOld item\t\t\t100\t200\t3\t1\t1\t1\n", fp);
        fclose(fp);
    }
    free(sp);
    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    const wt_stock_item *old = wt_db_stock(&db, "000009");
    CHECK(old && old->order_qty == 0 && old->quantity == 3);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

static void test_schedule(void)
{
    /* weekdays and day lists */
    CHECK_EQ_I(wt_date_weekday((wt_date){2026, 12, 14}), 0); /* Monday */
    CHECK_EQ_I(wt_date_weekday((wt_date){2026, 12, 13}), 6); /* Sunday */
    CHECK_EQ_I(wt_date_weekday((wt_date){2000, 2, 29}), 1);  /* Tuesday */
    CHECK_EQ_I(wt_date_weekday((wt_date){1999, 12, 31}), 4); /* Friday */
    unsigned days;
    CHECK(wt_days_parse("sat, Sunday", &days) == WT_OK && days == 0x60);
    CHECK(wt_days_parse("", &days) == WT_OK && days == 0);
    CHECK(wt_days_parse("xyz", &days) != WT_OK);
    char text[28];
    wt_days_format(0x41, text);
    CHECK_STR(text, "Mon,Sun");
    CHECK(wt_times_overlap(540, 600, 570, 630));
    CHECK(!wt_times_overlap(540, 600, 600, 660)); /* touching is fine */

    make_tmp_dir("sched");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK_EQ_I(db.settings.day_start, 9 * 60);
    CHECK_EQ_I(db.settings.slot_minutes, 30);
    CHECK(wt_settings_set(&db.settings, "day_start", "08:30") == WT_OK);
    CHECK(wt_settings_set(&db.settings, "day_end", "00:00") == WT_OK);
    CHECK_EQ_I(db.settings.day_end, WT_DAY_MINUTES);
    CHECK(wt_settings_set(&db.settings, "slot_minutes", "20") == WT_ERR_INVALID);
    CHECK(wt_settings_set(&db.settings, "day_start", "") == WT_ERR_INVALID);
    CHECK(wt_settings_set(&db.settings, "day_end", "18:00") == WT_OK);

    wt_employee sam = {0}, kim = {0}, bad = {0};
    WT_SET(sam.name, "Sam");
    sam.commission_bp = 1000;
    sam.off_days = 0x40; /* Sundays */
    CHECK(wt_db_add_employee(&db, &sam) == WT_OK);
    CHECK_EQ_I(sam.number, 1);
    WT_SET(kim.name, "Kim");
    CHECK(wt_db_add_employee(&db, &kim) == WT_OK);
    CHECK_EQ_I(kim.number, 2);
    WT_SET(bad.name, "sam");
    CHECK(wt_db_add_employee(&db, &bad) == WT_ERR_DUPLICATE); /* names are unique */
    bad.name[0] = 0;
    CHECK(wt_db_add_employee(&db, &bad) == WT_ERR_INVALID);
    WT_SET(bad.name, "Never");
    bad.off_days = 0x7F;
    CHECK(wt_db_add_employee(&db, &bad) == WT_ERR_INVALID); /* off every day */

    wt_customer c = {0};
    WT_SET(c.name, "Ada");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    char t1[WT_TICKET_NO_LEN + 1];
    add_flat_ticket(&db, c.number, 1000, "Laptop repair", t1);

    wt_date mon = {2026, 12, 14}, tue = {2026, 12, 15}, sun = {2026, 12, 20};
    wt_holiday hol = {0};
    hol.employee = 2;
    hol.from = tue;
    hol.to = tue;
    WT_SET(hol.note, "Dentist");
    CHECK(wt_db_add_holiday(&db, &hol) == WT_OK);
    wt_holiday closed = {0};
    closed.from = (wt_date){2026, 12, 25};
    closed.to = (wt_date){2026, 12, 26};
    CHECK(wt_db_add_holiday(&db, &closed) == WT_OK);
    wt_holiday backwards = {0};
    backwards.from = tue;
    backwards.to = mon;
    CHECK(wt_db_add_holiday(&db, &backwards) == WT_ERR_INVALID);

    wt_break lunch = {0};
    lunch.start = 13 * 60;
    lunch.end = 14 * 60;
    WT_SET(lunch.description, "Lunch");
    CHECK(wt_db_add_break(&db, &lunch) == WT_OK);
    wt_break meeting = {0};
    meeting.employee = 1;
    meeting.date = mon;
    meeting.start = 9 * 60;
    meeting.end = 9 * 60 + 30;
    CHECK(wt_db_add_break(&db, &meeting) == WT_OK);

    /* booking */
    wt_period p = {0};
    p.employee = 1;
    p.date = mon;
    p.start = 10 * 60;
    p.end = 12 * 60;
    WT_SET(p.ticket_no, "1"); /* stored in its normal form */
    WT_SET(p.notes, "Strip down");
    CHECK(wt_db_add_period(&db, &p) == WT_OK);
    CHECK_EQ_I(p.number, 1);
    CHECK_STR(wt_db_period(&db, 1)->ticket_no, "00000001");

    char why[160];
    wt_period q = p;
    q.start = 11 * 60;
    q.end = 13 * 60;
    CHECK(wt_db_add_period(&db, &q) == WT_ERR_CONFLICT); /* Sam is busy */
    CHECK(wt_db_unavailable(&db, 1, mon, 11 * 60, 12 * 60, 0, why) &&
          strstr(why, "already has work"));
    q.start = 12 * 60;
    q.end = 14 * 60;
    CHECK(wt_db_add_period(&db, &q) == WT_ERR_CONFLICT); /* into lunch */
    CHECK(wt_db_unavailable(&db, 1, mon, 12 * 60, 14 * 60, 0, why) && strstr(why, "Lunch"));
    CHECK(wt_db_unavailable(&db, 1, mon, 9 * 60, 10 * 60, 0, why) != NULL); /* meeting */
    CHECK(wt_db_unavailable(&db, 2, mon, 9 * 60, 10 * 60, 0, why) == NULL); /* not Kim's */
    CHECK(wt_db_unavailable(&db, 1, sun, 10 * 60, 11 * 60, 0, why) && strstr(why, "Sundays"));
    CHECK(wt_db_unavailable(&db, 2, tue, 10 * 60, 11 * 60, 0, why) && strstr(why, "Dentist"));
    CHECK(wt_db_unavailable(&db, 1, (wt_date){2026, 12, 25}, 600, 660, 0, why) &&
          strstr(why, "closed"));
    CHECK(wt_db_unavailable(&db, 1, mon, 10 * 60, 12 * 60, 1, why) == NULL); /* itself */

    q.start = 14 * 60;
    q.end = 16 * 60;
    q.date = (wt_date){2026, 12, 16};
    WT_SET(q.ticket_no, "00000001");
    q.notes[0] = 0;
    CHECK(wt_db_add_period(&db, &q) == WT_OK);
    CHECK(wt_db_ticket_has_later_work(&db, "00000001", mon));
    CHECK(!wt_db_ticket_has_later_work(&db, "00000001", q.date));

    wt_period nt = {0};
    nt.employee = 2;
    nt.date = mon;
    nt.start = 600;
    nt.end = 630;
    WT_SET(nt.ticket_no, "999");
    CHECK(wt_db_add_period(&db, &nt) == WT_ERR_NOT_FOUND); /* no such ticket */
    nt.ticket_no[0] = 0;
    WT_SET(nt.notes, "Stock take");
    CHECK(wt_db_add_period(&db, &nt) == WT_OK); /* work without a ticket */
    nt.employee = 9;
    CHECK(wt_db_add_period(&db, &nt) == WT_ERR_NOT_FOUND);

    /* move */
    wt_period mv = *wt_db_period(&db, 1);
    mv.start = 9 * 60 + 30;
    mv.end = 11 * 60;
    CHECK(wt_db_update_period(&db, &mv) == WT_OK);
    mv.employee = 2;
    mv.start = 600;
    mv.end = 640;
    CHECK(wt_db_update_period(&db, &mv) == WT_ERR_CONFLICT); /* Kim's stock take */
    CHECK(wt_db_period(&db, 1)->employee == 1);

    /* time as labour on the ticket */
    CHECK(wt_db_period_to_labour(&db, 1) == WT_OK);
    const wt_ticket *tk = wt_db_ticket(&db, "1");
    CHECK(tk && tk->ncharges == 2);
    if (tk && tk->ncharges == 2) {
        CHECK(tk->charges[1].kind == WT_CHARGE_LABOUR_HOURLY);
        CHECK_EQ_I(tk->charges[1].quantity, 90);
        CHECK_STR(tk->charges[1].employee, "Sam");
        CHECK_STR(tk->charges[1].description, "Strip down");
    }
    CHECK(wt_db_period_to_labour(&db, 3) == WT_ERR_NOT_FOUND); /* no ticket */

    CHECK(wt_db_remove_employee(&db, 2) == WT_ERR_CONFLICT); /* work booked */
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);

    /* round trip */
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK_EQ_I(db.nemployees, 2);
    CHECK_EQ_I(db.nholidays, 2);
    CHECK_EQ_I(db.nbreaks, 2);
    CHECK_EQ_I(db.nperiods, 3);
    CHECK_EQ_I(db.settings.day_start, 8 * 60 + 30);
    const wt_employee *rs = wt_db_employee_named(&db, "SAM");
    CHECK(rs && rs->off_days == 0x40 && rs->commission_bp == 1000);
    const wt_break *rb = wt_db_break(&db, 1);
    CHECK(rb && !wt_date_is_set(rb->date) && rb->start == 780 && rb->end == 840);
    const wt_period *rp = wt_db_period(&db, 1);
    CHECK(rp && rp->start == 570 && rp->end == 660 && strcmp(rp->notes, "Strip down") == 0);

    CHECK(wt_db_remove_period(&db, 3) == WT_OK);
    CHECK(wt_db_remove_employee(&db, 2) == WT_OK);
    CHECK_EQ_I(db.nholidays, 1); /* Kim's own holiday went too */
    CHECK(wt_db_remove_break(&db, 2) == WT_OK);
    CHECK(wt_db_remove_holiday(&db, 99) == WT_ERR_NOT_FOUND);

    char *page = wt_path_join(g_tmp, "worksheet.html");
    CHECK(page && wt_worksheet_write(&db, 1, mon, true, page) == WT_OK);
    CHECK(page && file_contains(page, "Sam"));
    CHECK(page && file_contains(page, "00000001"));
    CHECK(page && file_contains(page, "Laptop repair"));
    CHECK(page && file_contains(page, "Lunch"));
    free(page);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

static void hex_of(const uint8_t *b, size_t n, char *out)
{
    for (size_t i = 0; i < n; i++)
        sprintf(out + 2 * i, "%02x", b[i]);
}

/* Empty a folder of files, then remove it. */
static void rm_dir_files(const char *dir)
{
    char **names;
    size_t n;
    if (wt_list_files(dir, "", &names, &n) == WT_OK) {
        for (size_t i = 0; i < n; i++)
            rm_file(dir, names[i]);
        wt_free_list(names, n);
    }
#ifdef _WIN32
    _rmdir(dir);
#else
    rmdir(dir);
#endif
}

static size_t count_dirs_in(const char *dir, char *first, size_t size)
{
    size_t n = 0;
#ifdef _WIN32
    char pat[600];
    snprintf(pat, sizeof pat, "%s/*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != '.') {
            if (!n)
                snprintf(first, size, "%s/%s", dir, fd.cFileName);
            n++;
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    (void)dir; (void)first; (void)size;
#endif
    return n;
}

static void test_backup(void)
{
    make_tmp_dir("bk");
    char data[600], usb[600], folder[1024], undo[1024];
    snprintf(data, sizeof data, "%s/data", g_tmp);
    snprintf(usb, sizeof usb, "%s/usb", g_tmp);
    CHECK(wt_db_init_dir(data) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, data, true, NULL) == WT_OK);
    wt_customer c = {0};
    WT_SET(c.name, "Ada Lovelace");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);

    /* listing */
    char **names;
    size_t n;
    CHECK(wt_list_files(data, ".TSV", &names, &n) == WT_OK);
    CHECK(n >= 10);
    wt_free_list(names, n);

    /* make */
    CHECK(wt_backup_make(data, data, "t", folder, sizeof folder) == WT_ERR_INVALID);
    CHECK(wt_backup_make(data, usb, "9.9", folder, sizeof folder) == WT_OK);
    CHECK(strstr(folder, "Bookr backup 20") != NULL);
    wt_backup_info info;
    CHECK(wt_backup_check(folder, &info) == WT_OK);
    CHECK_EQ_I(info.customers, 1);
    CHECK_STR(info.version, "9.9");
    CHECK(info.made[0] == '2');
    CHECK(wt_backup_check(usb, &info) == WT_ERR_NOT_FOUND); /* the parent isn't one */
    char second[1024];
    CHECK(wt_backup_make(data, usb, "9.9", second, sizeof second) == WT_OK);
    CHECK(strcmp(second, folder) != 0); /* same second: a "(2)" folder */
    rm_dir_files(second);

    /* change the data, then restore */
    CHECK(wt_db_open(&db, data, true, NULL) == WT_OK);
    wt_customer b = {0};
    WT_SET(b.name, "Bob Smith");
    CHECK(wt_db_add_customer(&db, &b) == WT_OK);
    CHECK(wt_db_set_setup_password(&db, "shop1234") == WT_OK);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    rm_file(folder, "security.tsv"); /* as if made before passwords existed */
    CHECK(wt_backup_restore(data, data, "t", undo, sizeof undo) == WT_ERR_INVALID);
    CHECK(wt_backup_restore(data, usb, "t", undo, sizeof undo) == WT_ERR_NOT_FOUND);
    CHECK(wt_backup_restore(data, folder, "9.9", undo, sizeof undo) == WT_OK);
    CHECK(strstr(undo, "backups") && strstr(undo, "Before restore 20"));
    CHECK(wt_db_open(&db, data, false, NULL) == WT_OK);
    CHECK_EQ_I(db.ncustomers, 1);
    CHECK(!wt_db_has_setup_password(&db)); /* security.tsv wasn't in the backup */
    wt_db_close(&db);
    CHECK(wt_backup_check(undo, &info) == WT_OK);
    CHECK_EQ_I(info.customers, 2); /* the data as it was is kept */

    /* a damaged backup is refused and nothing changes */
    char bad[1024];
    snprintf(bad, sizeof bad, "%s/bad", g_tmp);
    wt_mkdir(bad);
    char *p = wt_path_join(bad, "tickets.tsv");
    FILE *fp = p ? fopen(p, "wb") : NULL;
    if (fp) {
        fputs("# bookr-tickets v1\nnot\ta\tticket\n", fp);
        fclose(fp);
    }
    free(p);
    CHECK(wt_backup_check(bad, &info) == WT_ERR_PARSE);
    CHECK(wt_backup_restore(data, bad, "t", NULL, 0) == WT_ERR_PARSE);
    char backups[700];
    snprintf(backups, sizeof backups, "%s/backups", data);
    char one[1024];
    CHECK_EQ_I(count_dirs_in(backups, one, sizeof one), 1); /* no "before" copy for a refused one */

    rm_dir_files(bad);
    rm_dir_files(undo);
    rm_dir_files(backups);
    rm_dir_files(folder);
    rm_dir_files(usb);
    rm_dir_files(data);
    cleanup_tmp_dir();
}

/* A folder that looks like an automatic backup of data. */
static void fake_auto(const char *parent, const char *name, const char *data)
{
    char *d = wt_path_join(parent, name);
    wt_mkdir(d);
    char *p = wt_path_join(d, "backup-info.txt");
    FILE *fp = wt_fopen(p, "wb");
    if (fp) {
        fprintf(fp, "Bookr backup\nfrom\t%s\n", data);
        fclose(fp);
    }
    free(p);
    free(d);
}

static void rm_all_in(const char *parent)
{
    char **names;
    size_t n;
    if (wt_list_folders(parent, "", &names, &n) == WT_OK) {
        for (size_t i = 0; i < n; i++) {
            char *p = wt_path_join(parent, names[i]);
            if (p && names[i][0] != '.')
                rm_dir_files(p);
            free(p);
        }
        wt_free_list(names, n);
    }
    rm_dir_files(parent);
}

static size_t count_named(const char *parent, const char *prefix)
{
    char **names;
    size_t n = 0;
    if (wt_list_folders(parent, prefix, &names, &n) == WT_OK)
        wt_free_list(names, n);
    return n;
}

static void test_backup_auto(void)
{
    make_tmp_dir("ba");
    char data[600], usb[600], own[700], gone[700], name[60];
    snprintf(data, sizeof data, "%s/data", g_tmp);
    snprintf(usb, sizeof usb, "%s/usb", g_tmp);
    snprintf(own, sizeof own, "%s/backups", data);
    snprintf(gone, sizeof gone, "%s/no/such/drive", g_tmp);
    CHECK(wt_db_init_dir(data) == WT_OK);
    bool made, instead;

    /* no folder chosen: the data folder's own backups, once a day */
    CHECK(wt_backup_auto(data, "", "t", &made, &instead) == WT_OK);
    CHECK(made && !instead);
    CHECK_EQ_I(count_named(own, "Automatic backup 20"), 1);
    CHECK(wt_backup_auto(data, "", "t", &made, &instead) == WT_OK);
    CHECK(!made && !instead);

    /* a folder that can't be used: today's is in the data folder already */
    CHECK(wt_backup_auto(data, gone, "t", &made, &instead) == WT_OK);
    CHECK(!made && !instead);
    rm_all_in(own);
    CHECK(wt_backup_auto(data, gone, "t", &made, &instead) == WT_OK);
    CHECK(made && instead);
    CHECK_EQ_I(count_named(own, "Automatic backup "), 1);

    /* the folder works again: it gets one, and only its own old ones go */
    wt_mkdir(usb);
    for (int i = 1; i <= 16; i++) {
        snprintf(name, sizeof name, "Automatic backup 2026-01-%02d 090000", i);
        fake_auto(usb, name, data);
    }
    fake_auto(usb, "Automatic backup 2025-01-01 090000", "C:/another shop");
    fake_auto(usb, "Bookr backup 2025-01-01 090000", data);
    CHECK(wt_backup_auto(data, usb, "t", &made, &instead) == WT_OK);
    CHECK(made && !instead);
    CHECK_EQ_I(count_named(usb, "Automatic backup "), WT_BACKUP_KEEP + 1);
    CHECK_EQ_I(count_named(usb, "Automatic backup 2025-01-01"), 1); /* the other shop's */
    CHECK_EQ_I(count_named(usb, "Automatic backup 2026-01-03"), 0);
    CHECK_EQ_I(count_named(usb, "Automatic backup 2026-01-04"), 1);
    CHECK_EQ_I(count_named(usb, "Bookr backup "), 1); /* made by hand: kept */

    /* another PC, which hasn't got that drive, sees that today's is done */
    CHECK(wt_backup_auto(data, gone, "t", &made, &instead) == WT_OK);
    CHECK(!made && !instead);

    /* damaged data isn't kept as a backup */
    rm_all_in(own);
    char *p = wt_path_join(data, "tickets.tsv");
    FILE *fp = wt_fopen(p, "wb");
    if (fp) {
        fputs("# bookr-tickets v1\nnot\ta\tticket\n", fp);
        fclose(fp);
    }
    free(p);
    CHECK(wt_backup_auto(data, "", "t", &made, &instead) == WT_ERR_PARSE);
    CHECK(!made);
    CHECK_EQ_I(count_named(own, "Automatic backup "), 0);

    rm_all_in(own);
    rm_all_in(usb);
    rm_dir_files(data);
    cleanup_tmp_dir();
}

/* A device's password is forgotten once the device is collected. */
static void test_clear_passwords(void)
{
    make_tmp_dir("cp");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    wt_customer c = {0};
    WT_SET(c.name, "Ada Lovelace");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    char a[WT_TICKET_NO_LEN + 1], b[WT_TICKET_NO_LEN + 1];
    add_flat_ticket(&db, c.number, 1000, "One", a);
    add_flat_ticket(&db, c.number, 1000, "Two", b);
    WT_SET(wt_db_ticket(&db, a)->device_password, "4711");
    WT_SET(wt_db_ticket(&db, b)->device_password, "4712");
    CHECK(wt_settings_set(&db.settings, "clear_passwords", "no") == WT_OK);
    wt_db_ticket(&db, a)->collected = true;
    CHECK(wt_db_save(&db) == WT_OK);
    CHECK_STR(wt_db_ticket(&db, a)->device_password, "4711"); /* turned off: kept */
    CHECK(wt_settings_set(&db.settings, "clear_passwords", "yes") == WT_OK);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    CHECK_STR(wt_db_ticket(&db, a)->device_password, "");
    CHECK_STR(wt_db_ticket(&db, b)->device_password, "4712"); /* still in the shop */
    wt_db_close(&db);
    char *t = wt_path_join(g_tmp, "tickets.tsv"), *l = wt_path_join(g_tmp, "activity.tsv");
    CHECK(!file_contains(t, "4711"));
    CHECK(!file_contains(l, "\tpassword")); /* nobody changed it, so it isn't in the history */
    free(t);
    free(l);

    /* data from before these settings: passwords go, WebLink files stay as they were */
    char *s = wt_path_join(g_tmp, "settings.tsv");
    FILE *fp = wt_fopen(s, "wb");
    if (fp) {
        fputs("# bookr-settings v1\nshop_name\tOld shop\n", fp);
        fclose(fp);
    }
    free(s);
    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    CHECK_STR(db.settings.shop_name, "Old shop");
    CHECK(db.settings.clear_passwords && db.settings.backup_auto && !db.settings.weblink_protect);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

static void test_notify(void)
{
    char out[300];
    wt_note_fields f = {"Ada", "00000001", "iPhone 12", "Waiting for parts", "£40.00", "Fone Fix",
                        "01324 000000"};
    CHECK(wt_note_fill("Hi {name}, {item} {ticket} {x} {balance}.", &f, out, sizeof out));
    CHECK_STR(out, "Hi Ada, iPhone 12 00000001 {x} £40.00.");
    CHECK(!wt_note_fill("{name}{name}{name}", &f, out, 8)); /* cut short */
    CHECK_STR(out, "AdaAda");

    CHECK(wt_phone_international("07700 900123", "44", out, sizeof out));
    CHECK_STR(out, "447700900123");
    CHECK(wt_phone_international("+44 7700 900123", "44", out, sizeof out));
    CHECK_STR(out, "447700900123");
    CHECK(wt_phone_international("0044 7700 900123", "1", out, sizeof out));
    CHECK_STR(out, "447700900123");
    CHECK(wt_phone_international("07700 900123", "", out, sizeof out));
    CHECK_STR(out, "07700900123");
    CHECK(!wt_phone_international("123", "44", out, sizeof out));

    CHECK(wt_url_encode("a b&c£\nd", out, sizeof out));
    CHECK_STR(out, "a%20b%26c%C2%A3%0D%0Ad");
    CHECK(!wt_url_encode("abcdef", out, 4));

    wt_note_kind k;
    wt_note_method m;
    CHECK(wt_note_kind_parse("Ready", &k) && k == WT_NOTE_READY);
    CHECK(wt_note_method_parse("whatsapp", &m) && m == WT_NOTE_WHATSAPP);
    CHECK(!wt_note_method_parse("fax", &m));

    make_tmp_dir("nt");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    WT_SET(db.settings.shop_name, "Fone Fix");
    WT_SET(db.settings.currency, "£");
    wt_customer c = {0};
    WT_SET(c.name, "Ada Lovelace");
    WT_SET(c.phone, "07700 900123");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    wt_ticket t = {0};
    t.customer_no = c.number;
    t.received = wt_date_today();
    t.collect_time = -1;
    WT_SET(t.description, "Screen");
    WT_SET(t.manufacturer, "Apple");
    WT_SET(t.model, "iPhone 12");
    t.deposit = 1000;
    wt_charge ch = {0};
    ch.kind = WT_CHARGE_STOCK;
    WT_SET(ch.description, "Screen");
    ch.quantity = 1;
    ch.unit = 5000;
    CHECK(wt_ticket_add_charge(&t, &ch) == WT_OK);
    db.settings.tax_rate_bp = 0;
    CHECK(wt_db_add_ticket(&db, &t) == WT_OK);
    CHECK(wt_db_note_message(&db, t.number, WT_NOTE_READY, out, sizeof out) == WT_OK);
    CHECK(strstr(out, "Hello Ada Lovelace, your Apple iPhone 12 (ticket 00000001) is ready") != NULL);
    CHECK(strstr(out, "Amount to pay: £40.00") != NULL);
    CHECK(wt_db_note_message(&db, t.number, WT_NOTE_UPDATE, out, sizeof out) == WT_OK);
    CHECK(strstr(out, ": In progress.") != NULL);
    CHECK(wt_db_note_message(&db, "99", WT_NOTE_READY, out, sizeof out) == WT_ERR_NOT_FOUND);

    CHECK(wt_db_last_notification(&db, t.number) == NULL);
    CHECK(wt_db_log_notification(&db, "1", WT_NOTE_READY, WT_NOTE_EMAIL) == WT_OK);
    CHECK(wt_db_log_notification(&db, "1", WT_NOTE_READY, WT_NOTE_WHATSAPP) == WT_OK);
    CHECK(wt_db_log_notification(&db, "99", WT_NOTE_READY, WT_NOTE_EMAIL) == WT_ERR_NOT_FOUND);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    CHECK_EQ_I(db.nnotes, 2);
    const wt_notification *n = wt_db_last_notification(&db, "00000001");
    CHECK(n && n->method == WT_NOTE_WHATSAPP && n->number == 2 && n->customer_no == 1);
    CHECK(n && wt_date_compare(n->date, wt_date_today()) == 0);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

static void test_smtp(void)
{
    char out[4096];
    CHECK(wt_base64("", 0, out, sizeof out) && strcmp(out, "") == 0);
    CHECK(wt_base64("f", 1, out, sizeof out) && strcmp(out, "Zg==") == 0);
    CHECK(wt_base64("fo", 2, out, sizeof out) && strcmp(out, "Zm8=") == 0);
    CHECK(wt_base64("foobar", 6, out, sizeof out) && strcmp(out, "Zm9vYmFy") == 0);
    CHECK(!wt_base64("foobar", 6, out, 8));
    CHECK(wt_email_valid("ada@example.co.uk"));
    CHECK(!wt_email_valid("ada@example"));
    CHECK(!wt_email_valid("ada example@x.com"));
    CHECK(!wt_email_valid("@x.com"));
    CHECK(!wt_email_valid("a@b@c.com"));
    wt_smtp_security s;
    CHECK(wt_smtp_security_parse("TLS", &s) && s == WT_SMTP_TLS);
    CHECK(!wt_smtp_security_parse("ssl3", &s));

    wt_smtp_account a = {"smtp.example.com", 587, WT_SMTP_STARTTLS, "u", "p", "shop@example.com",
                         "Fone Fix £"};
    CHECK(wt_smtp_message(&a, "ada@example.com", "Ticket 00000001", "Line one\nLine two",
                          1797000000LL, out, sizeof out));
    CHECK(strstr(out, "From: \"=?UTF-8?B?Rm9uZSBGaXggwqM=?=\" <shop@example.com>\r\n") != NULL);
    CHECK(strstr(out, "To: <ada@example.com>\r\nSubject: Ticket 00000001\r\n") != NULL);
    CHECK(strstr(out, "Content-Type: text/plain; charset=UTF-8\r\n") != NULL);
    char want[100];
    wt_base64("Line one\r\nLine two", 18, want, sizeof want);
    CHECK(strstr(out, want) != NULL);
    CHECK(!wt_smtp_message(&a, "ada@example.com", "x", "y", 0, out, 40));

    /* refused before connecting */
    char err[300];
    wt_smtp_account none = {"", 587, WT_SMTP_STARTTLS, "", "", "", ""};
    CHECK(wt_smtp_send(&none, "ada@example.com", "s", "b", err, sizeof err) == WT_ERR_INVALID);
    CHECK(strstr(err, "Set up the email account") != NULL);
    CHECK(wt_smtp_send(&a, "not an address", "s", "b", err, sizeof err) == WT_ERR_INVALID);

    /* settings */
    wt_settings st;
    wt_settings_defaults(&st);
    CHECK(st.smtp_port == 587 && st.smtp_security == WT_SMTP_STARTTLS);
    CHECK(wt_settings_set(&st, "smtp_port", "70000") == WT_ERR_INVALID);
    CHECK(wt_settings_set(&st, "smtp_port", "465") == WT_OK && st.smtp_port == 465);
    CHECK(wt_settings_set(&st, "smtp_security", "tls") == WT_OK);
    CHECK(wt_settings_set(&st, "smtp_from", "nope") == WT_ERR_INVALID);
    CHECK(wt_settings_set(&st, "notify_country", "+44") == WT_ERR_INVALID);
}

/* Put s at column col of a space-filled record. */
static void put(char *rec, size_t col, const char *s)
{
    memcpy(rec + col, s, strlen(s));
}

static void old_customer(FILE *f, const char *num, const char *name, const char *phone)
{
    char rec[328];
    memset(rec, ' ', sizeof rec);
    put(rec, 0, "0,");
    put(rec, 2, num);
    put(rec, 16, name);
    put(rec, 46, phone);
    put(rec, 324, "0.00");
    fwrite(rec, 1, sizeof rec, f);
    fputs("\r\n", f);
}

static void old_ticket(FILE *f, bool closed, const char *num, const char *cust, const char *name,
                       const char *in, const char *coll, const char *shut, const char *fault,
                       const char *make, const char *total, const char *dep, const char *notes)
{
    char rec[227];
    memset(rec, ' ', sizeof rec);
    put(rec, 0, "0 0 ");
    rec[4] = closed ? '1' : '0';
    put(rec, 6, num);
    put(rec, 14, cust);
    put(rec, 28, name);
    put(rec, 58, in);
    put(rec, 71, coll);
    put(rec, 84, shut);
    put(rec, 97, fault);
    put(rec, 137, make);
    put(rec, 217 - strlen(total), total);
    put(rec, 227 - strlen(dep), dep);
    fwrite(rec, 1, sizeof rec, f);
    fputs(notes, f);
    fputs("\r\n", f);
}

/* A ticket.dat on its own whose tickets have no customer number (all
 * zeros): each name becomes a customer, the same name (any case) once. */
static void test_import_old_no_customer_numbers(void)
{
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    char *tpath = wt_path_join(g_tmp, "ticket.dat");
    FILE *f = fopen(tpath, "wb");
    CHECK(f != NULL);
    old_ticket(f, false, "10015819", "00000000", "Ada Lovelace", "01/12/2615.41", "", "", "LCD",
               "Apple", "0.00", "0.00", "Inspection\r\x02" "Check camera");
    old_ticket(f, false, "10015820", "00000000", "Grace Hopper", "01/12/2616.15", "", "", "LCD",
               "Samsung", "70.00", "0.00", "LCD");
    old_ticket(f, false, "10015821", "00000000", "ADA LOVELACE", "02/12/2613.11", "", "", "Port",
               "Samsung", "50.00", "0.00", "");
    fclose(f);

    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    wt_import_result r;
    CHECK(wt_import_old(&db, NULL, tpath, &r) == WT_OK);
    CHECK_EQ_I((int64_t)r.tickets, 3);
    CHECK_EQ_I((int64_t)r.customers, 2);
    CHECK_EQ_I((int64_t)r.bad_records, 0);
    CHECK(db.ncustomers == 2 && db.ntickets == 3);
    wt_ticket *a = wt_db_ticket(&db, "10015819"), *b = wt_db_ticket(&db, "10015820"),
              *c = wt_db_ticket(&db, "10015821");
    CHECK(a && b && c);
    if (a && b && c) {
        CHECK(a->customer_no != 0 && a->customer_no == c->customer_no);
        CHECK(b->customer_no != 0 && b->customer_no != a->customer_no);
        CHECK(wt_db_customer(&db, a->customer_no) != NULL);
        CHECK_STR(wt_db_customer(&db, a->customer_no)->name, "Ada Lovelace");
        CHECK_STR(wt_db_customer(&db, b->customer_no)->name, "Grace Hopper");
        CHECK_EQ_I(b->estimate, 7000);
        CHECK_STR(a->work_required, "Inspection\nCheck camera");
    }
    wt_db_close(&db);
    free(tpath);
}

static void test_import_old(void)
{
    char u[16];
    wt_cp1252_to_utf8("\xA3" "5 \x80" "1", 5, u);
    CHECK_STR(u, "\xC2\xA3" "5 \xE2\x82\xAC" "1");

    make_tmp_dir("imp");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    char *cpath = wt_path_join(g_tmp, "customers.dat");
    char *tpath = wt_path_join(g_tmp, "ticket.dat");
    FILE *f = wt_fopen(cpath, "wb");
    old_customer(f, "00000001", "Ada Lovelace", "01234 567890");
    old_customer(f, "00000002", "", "");                 /* empty slot */
    old_customer(f, "00000003", "Zo\xEB Smith", "07700 900001/07700 900002 x");
    old_customer(f, "00000004", "", "");                 /* empty, but a ticket uses it */
    old_customer(f, "00000001", "Someone Else", "");     /* repeated number: left out */
    fputs("junk\r\n", f);                                /* unreadable: left out */
    fclose(f);
    f = wt_fopen(tpath, "wb");
    old_ticket(f, false, "00000010", "00000001", "Ada Lovelace", "03/02/2414.30", "10/02/2417.00",
               "", "Cracked screen", "Apple", "79.99", "20.00", "Line one  \r\x02Line \xA3two");
    old_ticket(f, true, "00000011", "00000003", "Zoe Smith", "01/01/2309.00", "",
               "05/01/2311.15", "No power", "Samsung", "0.00", "0.00", "");
    old_ticket(f, true, "00000012", "00000004", "Bob Jones", "02/01/2309.00", "", "", "", "", "45.00",
               "0.00", "");
    old_ticket(f, false, "00000013", "00000009", "Carol King", "07/03/2412.00", "", "", "Battery",
               "", "", "", "");                         /* customer not in the file */
    old_ticket(f, false, "00000010", "00000003", "Zoe Smith", "04/03/2412.00", "", "", "Again",
               "", "", "", "");                         /* repeated number: left out */
    fclose(f);

    /* what is here already is replaced */
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    wt_customer mine = {0};
    WT_SET(mine.name, "Here Before");
    CHECK(wt_db_add_customer(&db, &mine) == WT_OK);
    wt_customer mine2 = {0};
    WT_SET(mine2.name, "Also Here");
    CHECK(wt_db_add_customer(&db, &mine2) == WT_OK);
    wt_ticket here;
    wt_ticket_init(&here);
    here.customer_no = mine2.number;
    here.received = wt_date_today();
    WT_SET(here.description, "Here before");
    CHECK(wt_db_add_ticket(&db, &here) == WT_OK);

    wt_import_result r;
    CHECK(wt_import_old(&db, cpath, tpath, &r) == WT_OK);
    CHECK_EQ_I((int64_t)r.removed_customers, 2);
    CHECK_EQ_I((int64_t)r.removed_tickets, 1);
    CHECK_EQ_I((int64_t)r.customers, 4);                /* 1, 3, 4 (from its ticket) and 9 */
    CHECK_EQ_I((int64_t)r.skipped_customers, 1);
    CHECK_EQ_I((int64_t)r.skipped_tickets, 1);
    CHECK_EQ_I((int64_t)r.bad_records, 1);
    CHECK_EQ_I((int64_t)r.bad_record, 6);
    CHECK_EQ_I((int64_t)r.tickets, 4);
    CHECK_EQ_I((int64_t)r.closed, 2);
    CHECK(db.ncustomers == 4 && db.ntickets == 4);
    CHECK_STR(wt_db_customer(&db, 1)->name, "Ada Lovelace"); /* the first of the repeats */
    CHECK(wt_db_customer(&db, 2) == NULL);
    CHECK(wt_db_ticket(&db, "1") == NULL);
    CHECK_STR(wt_db_customer(&db, 3)->name, "Zo\xC3\xAB Smith");
    CHECK_STR(wt_db_customer(&db, 3)->phone, "07700 900001");
    CHECK_STR(wt_db_customer(&db, 3)->mobile, "07700 900002 x");
    CHECK_STR(wt_db_customer(&db, 4)->name, "Bob Jones");
    CHECK_STR(wt_db_customer(&db, 9)->name, "Carol King");

    wt_ticket *t = wt_db_ticket(&db, "10");
    CHECK(t != NULL && !t->closed);
    CHECK_STR(t->description, "Cracked screen");
    CHECK_STR(t->manufacturer, "Apple");
    CHECK(t->received.year == 2024 && t->received.month == 2 && t->received.day == 3);
    CHECK(t->collect_date.day == 10 && t->collect_time == 17 * 60);
    CHECK_EQ_I(t->deposit, 2000);
    CHECK_STR(t->work_required, "Line one\nLine \xC2\xA3two");
    CHECK_EQ_I(t->estimate, 7999);
    CHECK(t->ncharges == 0 && wt_ticket_totals(t, 0).total == 0);
    t = wt_db_ticket(&db, "11");
    CHECK(t->closed && t->collected && t->closed_on.day == 5 && t->ncharges == 0);
    t = wt_db_ticket(&db, "12");
    CHECK(t->closed && t->closed_on.day == 2);           /* no closed date: booked-in date */
    CHECK_STR(t->description, "(no description)");

    /* importing again gives the same result, not twice as much */
    CHECK(wt_import_old(&db, cpath, tpath, &r) == WT_OK);
    CHECK_EQ_I((int64_t)r.removed_customers, 4);
    CHECK_EQ_I((int64_t)(r.customers + r.tickets), 8);
    CHECK(db.ncustomers == 4 && db.ntickets == 4);

    /* not an old file at all: refused, nothing changed */
    f = wt_fopen(tpath, "wb");
    fputs("hello\r\n", f);
    fclose(f);
    CHECK(wt_import_old(&db, NULL, tpath, &r) == WT_ERR_PARSE);
    CHECK_EQ_I((int64_t)r.bad_record, 1);
    CHECK(db.ncustomers == 4 && db.ntickets == 4);
    CHECK(wt_import_old(&db, NULL, "no-such-file.dat", &r) == WT_ERR_IO);
    CHECK(db.ncustomers == 4 && db.ntickets == 4);
    wt_db_close(&db);
    wt_remove(cpath);
    wt_remove(tpath);
    free(cpath);
    free(tpath);
    cleanup_tmp_dir();
}

static void test_estimate(void)
{
    make_tmp_dir("est");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    wt_customer c = {0};
    WT_SET(c.name, "Ada Lovelace");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    wt_ticket t;
    wt_ticket_init(&t);
    t.customer_no = c.number;
    t.received = wt_date_today();
    WT_SET(t.description, "Screen");
    t.estimate = 8999;
    CHECK(wt_db_add_ticket(&db, &t) == WT_OK);
    wt_ticket bad;
    wt_ticket_init(&bad);
    bad = t;
    bad.estimate = -1;
    CHECK(wt_ticket_validate(&bad) == WT_ERR_INVALID);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    CHECK_EQ_I(wt_db_ticket(&db, "1")->estimate, 8999);
    wt_db_close(&db);
    /* a tickets.tsv from before the estimate column still loads */
    char *p = wt_path_join(g_tmp, "tickets.tsv");
    FILE *f = wt_fopen(p, "wb");
    fputs("# bookr-tickets v1\n00000002\t1\t2024-01-02\t\t\t\tOld\t\t\t\t0\t\t-1\t0\t0\t\t0\t\t0\t0\t0\t\t0\n", f);
    fclose(f);
    free(p);
    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    CHECK(db.ntickets == 1 && db.tickets[0].estimate == 0);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

/* the text of every log line of a ticket, joined by '|' */
static void activity_lines(const char *ticket, wt_settings *s, char *out, size_t size)
{
    wt_activity *a;
    size_t n;
    out[0] = '\0';
    if (wt_activity_load(g_tmp, ticket, &a, &n) != WT_OK)
        return;
    for (size_t i = 0; i < n; i++) {
        char line[600];
        wt_activity_text(&a[i], s, line, sizeof line);
        size_t l = strlen(out);
        snprintf(out + l, size - l, "%s%s", i ? "|" : "", line);
    }
    wt_activity_free(a, n);
}

static void test_ticket_counts(void)
{
    make_tmp_dir("counts");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    wt_ticket_counts tc;
    wt_ticket_counts_get(&db, g_tmp, wt_date_today(), &tc);
    CHECK(tc.in_progress == 0 && tc.booked_today == 0 && tc.completed_today == 0 && !tc.last);
    wt_customer c = {0};
    WT_SET(c.name, "Ada Lovelace");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    wt_date today = wt_date_today();
    wt_ticket t;
    wt_ticket_init(&t); /* booked in yesterday, still open */
    t.customer_no = c.number;
    t.received = wt_date_add_days(today, -1);
    WT_SET(t.description, "Screen");
    CHECK(wt_db_add_ticket(&db, &t) == WT_OK);
    wt_ticket_init(&t); /* booked in today */
    t.customer_no = c.number;
    t.received = today;
    WT_SET(t.description, "Screen");
    CHECK(wt_db_add_ticket(&db, &t) == WT_OK);
    char no[WT_TICKET_NO_LEN + 1];
    memcpy(no, t.number, sizeof no);
    wt_ticket_init(&t); /* a counter sale: not counted */
    t.customer_no = c.number;
    t.received = today;
    WT_SET(t.description, "Screen");
    t.sale = true;
    CHECK(wt_db_add_ticket(&db, &t) == WT_OK);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_ticket_counts_get(&db, g_tmp, today, &tc);
    CHECK(tc.in_progress == 2 && tc.booked_today == 1 && tc.completed_today == 0);
    CHECK(tc.last && strcmp(tc.last->number, no) == 0);
    wt_db_close(&db);

    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    wt_ticket *p = wt_db_ticket(&db, no);
    p->completed = true;
    CHECK(wt_db_save(&db) == WT_OK);
    wt_ticket_counts_get(&db, g_tmp, today, &tc);
    CHECK(tc.in_progress == 1 && tc.completed_today == 1);
    /* the log says today: another day counts none */
    wt_ticket_counts_get(&db, g_tmp, wt_date_add_days(today, 1), &tc);
    CHECK(tc.completed_today == 0 && tc.booked_today == 0);
    /* any other status is open, but not in progress */
    for (size_t i = 0; i < db.ntickets; i++)
        CHECK(wt_ticket_set_status(&db.tickets[i], "Waiting for parts"));
    wt_ticket_counts_get(&db, g_tmp, today, &tc);
    CHECK(tc.in_progress == 0 && tc.booked_today == 1);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

static void test_activity(void)
{
    make_tmp_dir("act");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    WT_SET(db.settings.currency, "\xC2\xA3");
    wt_customer c = {0}, c2 = {0};
    WT_SET(c.name, "Ada Lovelace");
    WT_SET(c2.name, "Alan Turing");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    CHECK(wt_db_add_customer(&db, &c2) == WT_OK);
    wt_ticket t;
    wt_ticket_init(&t);
    t.customer_no = c.number;
    t.received = wt_date_today();
    WT_SET(t.description, "Screen");
    WT_SET(t.status, "In progress");
    WT_SET(t.notes, "Customer dropped it");
    CHECK(wt_db_add_ticket(&db, &t) == WT_OK);
    char no[WT_TICKET_NO_LEN + 1];
    memcpy(no, t.number, sizeof no);
    wt_db_set_actor(&db, "FRONT-PC");
    CHECK(wt_db_save(&db) == WT_OK);
    wt_settings s = db.settings;
    wt_db_close(&db);

    char text[4000];
    activity_lines(no, &s, text, sizeof text);
    CHECK_STR(text, "Booked in");

    /* a second session: a technician changes things */
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK(db.actor[0] != '\0'); /* starts as this PC's name */
    wt_db_set_actor(&db, "Sam (network)");
    wt_ticket *p = wt_db_ticket(&db, no);
    WT_SET(p->status, "Work complete");
    p->completed = true;
    p->estimate = 8999;
    WT_SET(p->device_password, "1234");
    p->customer_no = c2.number;
    WT_SET(p->notes, "Customer dropped it\nScreen ordered");
    wt_charge ch = {0};
    ch.kind = WT_CHARGE_LABOUR_FLAT;
    WT_SET(ch.description, "Fit screen");
    ch.quantity = 1;
    ch.unit = 2500;
    CHECK(wt_ticket_add_charge(p, &ch) == WT_OK);
    CHECK(wt_db_save(&db) == WT_OK);
    /* saving again in the same session logs nothing twice */
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);

    activity_lines(no, &s, text, sizeof text);
    CHECK_STR(text, "Booked in|Customer: Ada Lovelace \xE2\x86\x92 Alan Turing|Password changed|"
                     "Status: In progress \xE2\x86\x92 Work complete|Marked work complete|"
                     "Estimated cost: \xC2\xA3" "0.00 \xE2\x86\x92 \xC2\xA3" "89.99|"
                     "Charge added: Fit screen \xC2\xA3" "25.00|Note added: Screen ordered");
    /* the password itself is never written to the log */
    {
        char *lp = wt_path_join(g_tmp, "activity.tsv");
        FILE *f = wt_fopen(lp, "rb");
        char buf[4000] = "";
        size_t got = f ? fread(buf, 1, sizeof buf - 1, f) : 0;
        buf[got] = '\0';
        if (f)
            fclose(f);
        free(lp);
        CHECK(strstr(buf, "1234") == NULL && strstr(buf, "Sam (network)") != NULL);
    }
    wt_activity *a;
    size_t n;
    CHECK(wt_activity_load(g_tmp, no, &a, &n) == WT_OK);
    CHECK(n == 8 && strcmp(a[0].who, "FRONT-PC") == 0 && strcmp(a[1].who, "Sam (network)") == 0);
    wt_activity_free(a, n);

    /* note edited, then deleted; charge removed; closed and reopened */
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    p = wt_db_ticket(&db, no);
    WT_SET(p->notes, "Customer dropped it\nScreen arrived");
    CHECK(wt_db_save(&db) == WT_OK);
    WT_SET(p->notes, "Screen arrived");
    CHECK(wt_ticket_remove_charge(p, 0) == WT_OK);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    activity_lines(no, &s, text, sizeof text);
    CHECK(strstr(text, "|Note changed: Screen ordered \xE2\x86\x92 Screen arrived|") != NULL);
    CHECK(strstr(text, "|Charge removed: Fit screen \xC2\xA3" "25.00|Note deleted: Customer dropped it") != NULL);

    /* a deleted ticket; a reset clears the log */
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK(wt_db_remove_ticket(&db, no, NULL) == WT_OK);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    activity_lines(no, &s, text, sizeof text);
    CHECK(strstr(text, "|Ticket deleted") != NULL);
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK(wt_db_reset(&db, false, true) == WT_OK);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    CHECK(wt_activity_load(g_tmp, NULL, &a, &n) == WT_OK && n == 0);
    wt_activity_free(a, n);

    /* a line cut short by a crash is skipped */
    {
        char *lp = wt_path_join(g_tmp, "activity.tsv");
        FILE *f = wt_fopen(lp, "wb");
        fputs("# bookr-activity v1\n2024-01-02\t600\t00000005\tPC\tnew\t\t\t\n2024-01-02\t601\t000000", f);
        fclose(f);
        free(lp);
        CHECK(wt_activity_load(g_tmp, "5", &a, &n) == WT_OK && n == 1 && a[0].time == 600);
        wt_activity_free(a, n);
    }
    cleanup_tmp_dir();
}

static void test_remove_ticket(void)
{
    make_tmp_dir("rmt");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    wt_customer c = {0};
    WT_SET(c.name, "Ada Lovelace");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    wt_stock_item s;
    wt_stock_init(&s);
    WT_SET(s.description, "Screen");
    s.price = 5000;
    s.quantity = 3;
    CHECK(wt_db_add_stock(&db, &s) == WT_OK);
    char nums[2][WT_TICKET_NO_LEN + 1];
    for (int i = 0; i < 2; i++) {
        wt_ticket t;
        wt_ticket_init(&t);
        t.customer_no = c.number;
        t.received = wt_date_today();
        WT_SET(t.description, "Repair");
        CHECK(wt_db_add_ticket(&db, &t) == WT_OK);
        memcpy(nums[i], t.number, sizeof nums[i]);
    }
    CHECK(wt_db_charge_stock(&db, wt_db_ticket(&db, nums[0]), s.number, 2, 5000, 0) == WT_OK);
    CHECK_EQ_I(wt_db_stock(&db, s.number)->quantity, 1);

    size_t back = 0;
    CHECK(wt_db_remove_ticket(&db, nums[0], &back) == WT_OK);
    CHECK_EQ_I((int64_t)back, 2);
    CHECK_EQ_I(wt_db_stock(&db, s.number)->quantity, 3);
    CHECK(wt_db_ticket(&db, nums[0]) == NULL);
    CHECK(wt_db_ticket(&db, nums[1]) != NULL && db.ntickets == 1);
    CHECK(wt_db_remove_ticket(&db, nums[0], NULL) == WT_ERR_NOT_FOUND);

    /* money taken against it: refused until the payment is cancelled */
    db.payments = realloc(db.payments, (db.npayments + 1) * sizeof *db.payments);
    db.cappayments = db.npayments + 1;
    wt_payment p = {.id = 1, .time = -1, .amount = 100};
    WT_SET(p.ticket, nums[1]);
    db.payments[db.npayments++] = p;
    CHECK(wt_db_remove_ticket(&db, nums[1], NULL) == WT_ERR_CONFLICT);
    db.payments[0].cancelled = true;
    CHECK(wt_db_remove_ticket(&db, nums[1], NULL) == WT_OK);
    CHECK(db.ntickets == 0 && db.npayments == 0);

    /* saved and loaded again */
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    CHECK(db.ntickets == 0 && db.ncustomers == 1);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

static void test_reset(void)
{
    make_tmp_dir("rst");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    wt_customer c = {0};
    WT_SET(c.name, "Ada Lovelace");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    wt_stock_item s;
    wt_stock_init(&s);
    WT_SET(s.description, "Phone");
    s.price = 10000;
    s.quantity = 1;
    CHECK(wt_db_add_stock(&db, &s) == WT_OK);
    wt_layby l = {0};
    l.customer_no = c.number;
    WT_SET(l.stock_no, s.number);
    l.price = 10000;
    CHECK(wt_db_add_layby(&db, &l, 0, NULL) == WT_OK);
    CHECK_EQ_I(wt_db_stock(&db, s.number)->quantity, 0);
    wt_ticket t;
    wt_ticket_init(&t);
    t.customer_no = c.number;
    t.received = wt_date_today();
    WT_SET(t.description, "Repair");
    CHECK(wt_db_add_ticket(&db, &t) == WT_OK);

    CHECK(wt_db_reset(&db, false, false) == WT_ERR_INVALID);
    CHECK(wt_db_reset(&db, false, true) == WT_OK);
    CHECK(db.ntickets == 0 && db.ncustomers == 1 && db.nlaybys == 1);
    CHECK(wt_db_reset(&db, true, false) == WT_OK);
    CHECK(db.ncustomers == 0 && db.nlaybys == 0 && db.nstock == 1);
    CHECK_EQ_I(wt_db_stock(&db, s.number)->quantity, 1); /* back in stock */
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    CHECK(db.ncustomers == 0 && db.ntickets == 0);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

static void test_layby(void)
{
    char no[9];
    CHECK(wt_layby_normalize_no("12", no) == WT_OK && strcmp(no, "L0000012") == 0);
    CHECK(wt_layby_normalize_no("l3", no) == WT_OK && strcmp(no, "L0000003") == 0);
    CHECK(wt_layby_normalize_no("x", no) == WT_ERR_INVALID);
    CHECK(wt_layby_normalize_no("0", no) == WT_ERR_INVALID);

    make_tmp_dir("lb");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    wt_customer c = {0};
    WT_SET(c.name, "Ada Lovelace");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    wt_stock_item s;
    wt_stock_init(&s);
    WT_SET(s.description, "iPhone 12 64GB");
    s.price = 30000;
    s.quantity = 2;
    CHECK(wt_db_add_stock(&db, &s) == WT_OK);

    wt_layby l = {0};
    l.customer_no = c.number;
    WT_SET(l.stock_no, s.number);
    l.price = 32000; /* with a surcharge */
    CHECK(wt_db_add_layby(&db, &l, 40000, "Cash") == WT_ERR_INVALID); /* more than the price */
    CHECK(wt_db_add_layby(&db, &l, 5000, "") == WT_ERR_INVALID);      /* a payment needs a method */
    wt_layby bad = l;
    bad.customer_no = 99;
    CHECK(wt_db_add_layby(&db, &bad, 0, NULL) == WT_ERR_NOT_FOUND);
    CHECK(wt_db_add_layby(&db, &l, 5000, "Cash") == WT_OK);
    CHECK_STR(l.number, "L0000001");
    CHECK_STR(l.description, "iPhone 12 64GB");
    CHECK_EQ_I(wt_db_stock(&db, s.number)->quantity, 1); /* set aside */
    wt_layby *got = wt_db_layby(&db, "1");
    CHECK(got != NULL);
    CHECK_EQ_I(wt_db_layby_paid(&db, got), 5000);
    CHECK_EQ_I(wt_db_layby_due(&db, got), 27000);
    CHECK(wt_layby_state_of(got) == WT_LAYBY_OPEN);

    /* payments */
    wt_layby_payment p = {0};
    WT_SET(p.layby, "L1");
    p.amount = 30000;
    WT_SET(p.method, "Card");
    CHECK(wt_db_add_layby_payment(&db, &p) == WT_ERR_INVALID); /* more than is due */
    p.amount = 7000;
    CHECK(wt_db_add_layby_payment(&db, &p) == WT_OK);
    CHECK_EQ_I(p.id, 2);
    CHECK_EQ_I(wt_db_layby_due(&db, got), 20000);
    CHECK(wt_db_release_layby(&db, "L1") == WT_ERR_CONFLICT); /* still owed */
    CHECK(wt_db_cancel_layby(&db, "L1") == WT_ERR_CONFLICT);  /* payments stand */
    CHECK(wt_db_cancel_layby_payment(&db, 2) == WT_OK);
    CHECK(wt_db_cancel_layby_payment(&db, 2) == WT_ERR_DUPLICATE);
    CHECK(wt_db_cancel_layby_payment(&db, 99) == WT_ERR_NOT_FOUND);
    CHECK_EQ_I(wt_db_layby_due(&db, got), 27000);
    p.amount = 27000;
    CHECK(wt_db_add_layby_payment(&db, &p) == WT_OK);
    CHECK_EQ_I(wt_db_layby_due(&db, got), 0);
    CHECK(wt_db_release_layby(&db, "L1") == WT_OK);
    CHECK(wt_layby_state_of(got) == WT_LAYBY_RELEASED);
    CHECK(wt_db_release_layby(&db, "L1") == WT_ERR_DUPLICATE);
    CHECK(wt_db_cancel_layby_payment(&db, 1) == WT_ERR_CONFLICT); /* item gone */
    p.amount = 100;
    CHECK(wt_db_add_layby_payment(&db, &p) == WT_ERR_CONFLICT);

    /* a second, cancelled: the item goes back */
    wt_layby l2 = {0};
    l2.customer_no = c.number;
    WT_SET(l2.stock_no, s.number);
    l2.price = 30000;
    CHECK(wt_db_add_layby(&db, &l2, 0, NULL) == WT_OK);
    CHECK_EQ_I(wt_db_stock(&db, s.number)->quantity, 0);
    CHECK(wt_db_cancel_layby(&db, l2.number) == WT_OK);
    CHECK_EQ_I(wt_db_stock(&db, s.number)->quantity, 1);
    CHECK_EQ_I(wt_db_layby_due(&db, wt_db_layby(&db, l2.number)), 0);
    CHECK(wt_db_cancel_layby(&db, l2.number) == WT_ERR_DUPLICATE);

    /* not in stock: a description is enough */
    wt_layby l3 = {0};
    l3.customer_no = c.number;
    WT_SET(l3.description, "Refurbished laptop");
    l3.price = 15000;
    CHECK(wt_db_add_layby(&db, &l3, 0, NULL) == WT_OK);

    CHECK(wt_db_remove_customer(&db, c.number) == WT_ERR_CONFLICT);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);

    CHECK(wt_db_open(&db, g_tmp, false, NULL) == WT_OK);
    CHECK_EQ_I(db.nlaybys, 3);
    CHECK_EQ_I(db.nlayby_payments, 3);
    const wt_layby *r = wt_db_layby(&db, "L1");
    CHECK(r && r->released && r->price == 32000 && wt_db_layby_paid(&db, r) == 32000);
    CHECK(wt_db_layby(&db, "L2")->cancelled);
    char *path = wt_path_join(g_tmp, "layby.html");
    CHECK(path && wt_layby_write(&db, r, path) == WT_OK);
    CHECK(file_contains(path, "LAY-BY STATEMENT") && file_contains(path, "iPhone 12 64GB") &&
          file_contains(path, "Item released on"));
    free(path);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

static void test_passwords(void)
{
    uint8_t d[32];
    char h[129];
    wt_sha256("abc", 3, d);
    hex_of(d, 32, h);
    CHECK_STR(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    wt_sha256("", 0, d);
    hex_of(d, 32, h);
    CHECK_STR(h, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    const char *two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"; /* 2 blocks */
    wt_sha256(two, strlen(two), d);
    hex_of(d, 32, h);
    CHECK_STR(h, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    wt_hmac_sha256("Jefe", 4, "what do ya want for nothing?", 28, d); /* RFC 4231 case 2 */
    hex_of(d, 32, h);
    CHECK_STR(h, "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    uint8_t dk[64];
    wt_pbkdf2_sha256("passwd", 6, "salt", 4, 1, dk, 64); /* RFC 7914 */
    hex_of(dk, 64, h);
    CHECK_STR(h, "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc"
                 "49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783");
    wt_pbkdf2_sha256("password", 8, "salt", 4, 4096, dk, 32);
    hex_of(dk, 32, h);
    CHECK_STR(h, "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");

    /* stored hashes */
    CHECK(wt_password_validate("abc") == WT_ERR_INVALID);
    CHECK(wt_password_validate("abcd") == WT_OK);
    CHECK(wt_password_validate("ab\tcd") == WT_ERR_INVALID);
    char big[70];
    memset(big, 'x', 65);
    big[65] = '\0';
    CHECK(wt_password_validate(big) == WT_ERR_INVALID);
    char s1[WT_HASH_TEXT_MAX], s2[WT_HASH_TEXT_MAX];
    CHECK(wt_password_hash("Fal kirk£1", s1) == WT_OK);
    CHECK(wt_password_hash("Fal kirk£1", s2) == WT_OK);
    CHECK(strcmp(s1, s2) != 0); /* a new salt each time */
    CHECK(strncmp(s1, "pbkdf2-sha256$100000$", 21) == 0);
    CHECK(wt_hash_text_valid(s1));
    CHECK(wt_password_check("Fal kirk£1", s1));
    CHECK(!wt_password_check("fal kirk£1", s1));
    CHECK(!wt_password_check("", s1));
    CHECK(!wt_password_check("abcd", "plain"));
    CHECK(!wt_hash_text_valid("pbkdf2-sha256$0$00$00"));

    /* areas */
    unsigned bits;
    CHECK(wt_areas_parse("reports, Stock", &bits) == WT_OK);
    CHECK_EQ_I(bits, (1u << WT_AREA_REPORTS) | (1u << WT_AREA_STOCK));
    char list[200];
    wt_areas_format(bits, list, sizeof list);
    CHECK_STR(list, "reports,stock");
    CHECK(wt_areas_parse("", &bits) == WT_OK && bits == 0);
    CHECK(wt_areas_parse("setup", &bits) == WT_ERR_INVALID); /* always protected */
    CHECK(wt_areas_parse("bogus", &bits) == WT_ERR_INVALID);

    /* in the data folder */
    make_tmp_dir("pw");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK(!wt_db_has_setup_password(&db));
    CHECK(!wt_db_needs_setup(&db, WT_AREA_SETUP)); /* nothing protected yet */
    CHECK(!wt_db_check_setup_password(&db, ""));
    CHECK(wt_db_set_setup_password(&db, "ab") == WT_ERR_INVALID);
    CHECK(wt_db_set_setup_password(&db, "shop1234") == WT_OK);
    db.protect = 1u << WT_AREA_REPORTS;
    CHECK(wt_db_needs_setup(&db, WT_AREA_SETUP));
    CHECK(wt_db_needs_setup(&db, WT_AREA_REPORTS));
    CHECK(!wt_db_needs_setup(&db, WT_AREA_STOCK));
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK(wt_db_check_setup_password(&db, "shop1234"));
    CHECK(!wt_db_check_setup_password(&db, "shop12345"));
    CHECK_EQ_I(db.protect, 1u << WT_AREA_REPORTS);
    CHECK(wt_db_set_setup_password(&db, "") == WT_OK);
    CHECK(!wt_db_needs_setup(&db, WT_AREA_REPORTS)); /* no password: nothing protected */
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

static void test_timeclock(void)
{
    /* dates and times */
    CHECK_EQ_I(wt_date_diff_days((wt_date){2026, 12, 31}, (wt_date){2027, 1, 1}), 1);
    CHECK_EQ_I(wt_date_diff_days((wt_date){2024, 3, 1}, (wt_date){2024, 2, 28}), -2);
    int now = wt_time_now();
    CHECK(now >= 0 && now < 1440);
    char dur[24];
    wt_minutes_format(125, dur);
    CHECK_STR(dur, "2h 05m");
    wt_minutes_format(-5, dur);
    CHECK_STR(dur, "0h 00m");

    wt_clock k = {.number = 1, .employee = 1, .ticket_no = "00000001", .labour = "Repair",
                  .rate = 4000, .on_date = {2026, 12, 10}, .on_time = 23 * 60 + 30,
                  .off_time = -1};
    CHECK(wt_clock_validate(&k) == WT_OK);
    CHECK(wt_clock_is_on(&k));
    CHECK_EQ_I(wt_clock_minutes(&k, (wt_date){2026, 12, 11}, 30), 60); /* over midnight */
    CHECK_EQ_I(wt_clock_minutes(&k, (wt_date){2026, 12, 10}, 60), 0);  /* clock wrong: 0 */
    k.off_date = (wt_date){2026, 12, 11};
    k.off_time = 15;
    CHECK(wt_clock_validate(&k) == WT_OK);
    CHECK_EQ_I(wt_clock_minutes(&k, (wt_date){2030, 1, 1}, 0), 45);
    k.off_date = (wt_date){2026, 12, 10};
    CHECK(wt_clock_validate(&k) == WT_ERR_INVALID); /* off before on */
    k.off_date = (wt_date){0, 0, 0};
    k.labour_added = true;
    CHECK(wt_clock_validate(&k) == WT_ERR_INVALID); /* labour added while on */

    make_tmp_dir("clock");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    wt_customer cu = {0};
    WT_SET(cu.name, "Ada");
    CHECK(wt_db_add_customer(&db, &cu) == WT_OK);
    char t1[WT_TICKET_NO_LEN + 1], t2[WT_TICKET_NO_LEN + 1];
    add_flat_ticket(&db, cu.number, 1000, "Laptop", t1);
    add_flat_ticket(&db, cu.number, 1000, "Phone", t2);
    wt_employee sam = {0}, kim = {0};
    WT_SET(sam.name, "Sam");
    WT_SET(kim.name, "Kim");
    CHECK(wt_db_add_employee(&db, &sam) == WT_OK);
    CHECK(wt_db_add_employee(&db, &kim) == WT_OK);

    wt_clock c = {.employee = sam.number, .labour = "Diagnosis", .rate = 4000,
                  .on_date = {2026, 12, 10}, .on_time = 9 * 60};
    WT_SET(c.ticket_no, "1");
    CHECK(wt_db_clock_on(&db, &c) == WT_OK);
    CHECK_EQ_I(c.number, 1);
    CHECK_STR(c.ticket_no, "00000001");
    CHECK(wt_db_clocked_on(&db, sam.number) != NULL);
    CHECK(wt_db_clocked_on(&db, kim.number) == NULL);
    wt_clock c2 = c;
    WT_SET(c2.ticket_no, t2);
    CHECK(wt_db_clock_on(&db, &c2) == WT_ERR_DUPLICATE); /* one job at a time */
    c2.employee = 99;
    CHECK(wt_db_clock_on(&db, &c2) == WT_ERR_NOT_FOUND);
    c2.employee = kim.number;
    WT_SET(c2.ticket_no, "77");
    CHECK(wt_db_clock_on(&db, &c2) == WT_ERR_NOT_FOUND);
    WT_SET(c2.ticket_no, t2);
    c2.labour[0] = '\0';
    CHECK(wt_db_clock_on(&db, &c2) == WT_ERR_INVALID);
    WT_SET(c2.labour, "Screen");
    c2.rate = 5000;
    c2.on_time = 10 * 60;
    CHECK(wt_db_clock_on(&db, &c2) == WT_OK);
    CHECK_EQ_I(c2.number, 2);

    /* not yet clocked off: no labour; removing Sam refused */
    CHECK(wt_db_clock_to_labour(&db, 1) == WT_ERR_DUPLICATE);
    CHECK(wt_db_remove_employee(&db, sam.number) == WT_ERR_CONFLICT);
    uint32_t no = 0;
    CHECK(wt_db_clock_off(&db, sam.number, (wt_date){2026, 12, 10}, 8 * 60, &no) ==
          WT_ERR_INVALID);
    CHECK(wt_db_clock_off(&db, sam.number, (wt_date){2026, 12, 10}, 10 * 60 + 30, &no) == WT_OK);
    CHECK_EQ_I(no, 1);
    CHECK(wt_db_clock_off(&db, sam.number, (wt_date){2026, 12, 10}, 11 * 60, &no) ==
          WT_ERR_NOT_FOUND);
    CHECK_EQ_I(wt_clock_minutes(wt_db_clock(&db, 1), wt_date_today(), 0), 90);

    /* correct the entry, then add it to the ticket */
    wt_clock fix = *wt_db_clock(&db, 1);
    fix.off_time = 10 * 60 + 45;
    CHECK(wt_db_update_clock(&db, &fix) == WT_OK);
    fix.off_date = (wt_date){0, 0, 0}; /* back on would clash with nothing: fine */
    fix.off_time = -1;
    CHECK(wt_db_update_clock(&db, &fix) == WT_OK);
    CHECK(wt_db_clocked_on(&db, sam.number) == wt_db_clock(&db, 1));
    CHECK(wt_db_clock_off(&db, sam.number, (wt_date){2026, 12, 10}, 10 * 60 + 45, NULL) == WT_OK);
    wt_ticket *tk = wt_db_ticket(&db, t1);
    size_t lines = tk ? tk->ncharges : 0;
    CHECK(wt_db_clock_to_labour(&db, 1) == WT_OK);
    CHECK(tk && tk->ncharges == lines + 1);
    if (tk && tk->ncharges == lines + 1) {
        const wt_charge *ch = &tk->charges[lines];
        CHECK(ch->kind == WT_CHARGE_LABOUR_HOURLY);
        CHECK_EQ_I(ch->quantity, 105);
        CHECK_EQ_I(ch->unit, 4000);
        CHECK_STR(ch->employee, "Sam");
        CHECK_STR(ch->description, "Diagnosis");
        CHECK_EQ_I(wt_charge_amount(ch), 7000);
    }
    CHECK(wt_db_clock(&db, 1)->labour_added);
    CHECK(wt_db_clock_to_labour(&db, 1) == WT_ERR_DUPLICATE);
    fix = *wt_db_clock(&db, 1);
    fix.off_time = 11 * 60;
    CHECK(wt_db_update_clock(&db, &fix) == WT_ERR_CONFLICT); /* locked once on the ticket */

    /* a closed ticket takes no labour; a zero-length entry adds nothing */
    CHECK(wt_db_clock_off(&db, kim.number, (wt_date){2026, 12, 10}, 10 * 60, NULL) == WT_OK);
    CHECK(wt_db_clock_to_labour(&db, 2) == WT_ERR_INVALID);
    wt_clock longer = *wt_db_clock(&db, 2);
    longer.off_time = 11 * 60;
    CHECK(wt_db_update_clock(&db, &longer) == WT_OK);
    wt_ticket *tk2 = wt_db_ticket(&db, t2);
    CHECK(tk2 && wt_db_close_ticket(&db, tk2, "Cash", 0, 0, (wt_date){2026, 12, 10}) == WT_OK);
    CHECK(wt_db_clock_to_labour(&db, 2) == WT_ERR_CONFLICT);
    wt_clock c3 = {.employee = kim.number, .labour = "More", .rate = 0,
                   .on_date = {2026, 12, 11}, .on_time = 0};
    WT_SET(c3.ticket_no, t2);
    CHECK(wt_db_clock_on(&db, &c3) == WT_ERR_CONFLICT); /* closed */

    /* reports */
    wt_report r;
    wt_report_args ra = {0};
    CHECK(wt_report_run(&db, wt_report_find("clocked-on"), &ra, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 0);
    wt_report_free(&r);
    ra.employee = sam.number;
    CHECK(wt_report_run(&db, wt_report_find("clock-employee"), &ra, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 1);
    CHECK(r.nrows == 1 && strcmp(wt_report_cell(&r, 0, 6), "1.75") == 0);
    CHECK(strstr(r.subtitle, "Sam") != NULL);
    wt_report_free(&r);
    ra.employee = 0;
    CHECK(wt_report_run(&db, wt_report_find("clock-employee"), &ra, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 2);
    CHECK(r.nrows == 2 && strcmp(wt_report_cell(&r, 0, 0), "Kim") == 0); /* by name */
    CHECK(r.total && strcmp(r.total[6], "2.75") == 0);
    wt_report_free(&r);
    ra.employee = 42;
    CHECK(wt_report_run(&db, wt_report_find("clock-employee"), &ra, &r) == WT_ERR_NOT_FOUND);
    wt_report_free(&r);
    ra.employee = 0;
    WT_SET(ra.search, "2");
    CHECK(wt_report_run(&db, wt_report_find("clock-ticket"), &ra, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 1);
    CHECK(strstr(r.subtitle, "Ticket 00000002") != NULL);
    CHECK(r.nrows == 1 && strcmp(wt_report_cell(&r, 0, 6), "50.00") == 0);
    wt_report_free(&r);
    ra.search[0] = '\0';
    CHECK(wt_report_run(&db, wt_report_find("clock-ticket"), &ra, &r) == WT_ERR_INVALID);
    wt_report_free(&r);
    ra.from = (wt_date){2026, 12, 11};
    WT_SET(ra.search, "1");
    CHECK(wt_report_run(&db, wt_report_find("clock-ticket"), &ra, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 0);
    wt_report_free(&r);

    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);

    /* round trip; an employee without entries can still go */
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK_EQ_I(db.nclocks, 2);
    const wt_clock *rk = wt_db_clock(&db, 1);
    CHECK(rk && rk->labour_added && rk->off_time == 10 * 60 + 45 && rk->rate == 4000);
    CHECK(rk && strcmp(rk->labour, "Diagnosis") == 0);
    CHECK(wt_db_remove_clock(&db, 2) == WT_OK);
    CHECK(wt_db_remove_clock(&db, 2) == WT_ERR_NOT_FOUND);
    CHECK(wt_db_remove_employee(&db, kim.number) == WT_OK);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

static void test_contracts(void)
{
    char no[WT_CONTRACT_NO_LEN + 1];
    CHECK(wt_contract_normalize_no("12", no) == WT_OK && strcmp(no, "C0000012") == 0);
    CHECK(wt_contract_normalize_no("c3", no) == WT_OK && strcmp(no, "C0000003") == 0);
    CHECK(wt_contract_normalize_no("P3", no) != WT_OK);

    /* labour lines can now carry a discount too */
    wt_charge lab = {.kind = WT_CHARGE_LABOUR_HOURLY, .quantity = 90, .unit = 4000,
                     .discount_bp = 2500};
    CHECK_EQ_I(wt_charge_amount(&lab), 4500); /* 60.00 less 25% */
    wt_charge flat = {.kind = WT_CHARGE_LABOUR_FLAT, .quantity = 2, .unit = 1999,
                      .discount_bp = 1000};
    CHECK_EQ_I(wt_charge_amount(&flat), 3598);

    make_tmp_dir("contract");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    wt_customer cu = {0}, other = {0};
    WT_SET(cu.name, "Ada");
    CHECK(wt_db_add_customer(&db, &cu) == WT_OK);
    WT_SET(other.name, "Bob");
    CHECK(wt_db_add_customer(&db, &other) == WT_OK);

    wt_contract k = {0};
    k.customer_no = cu.number;
    WT_SET(k.description, "Annual care plan");
    k.start = (wt_date){2026, 1, 1};
    k.end = (wt_date){2026, 12, 31};
    k.fee = 12000;
    k.labour_bp = 2000;
    k.parts_bp = 1000;
    CHECK(wt_db_add_contract(&db, &k) == WT_OK);
    CHECK_STR(k.number, "C0000001");
    wt_contract bad = k;
    bad.end = (wt_date){2025, 12, 31};
    CHECK(wt_db_add_contract(&db, &bad) == WT_ERR_INVALID); /* ends before it starts */
    bad = k;
    bad.customer_no = 99;
    CHECK(wt_db_add_contract(&db, &bad) == WT_ERR_NOT_FOUND);
    CHECK(wt_db_contract_for(&db, cu.number, (wt_date){2026, 6, 1}) != NULL);
    CHECK(wt_db_contract_for(&db, cu.number, (wt_date){2027, 1, 1}) == NULL);
    CHECK(wt_db_contract_for(&db, other.number, (wt_date){2026, 6, 1}) == NULL);
    CHECK(wt_contract_state_on(&k, (wt_date){2026, 6, 1}) == WT_CONTRACT_ACTIVE);
    CHECK(wt_contract_state_on(&k, (wt_date){2025, 6, 1}) == WT_CONTRACT_FUTURE);
    CHECK(wt_contract_state_on(&k, (wt_date){2027, 6, 1}) == WT_CONTRACT_EXPIRED);

    /* a ticket booked in during the contract gets the discounts */
    wt_ticket t;
    wt_ticket_init(&t);
    t.customer_no = cu.number;
    t.received = (wt_date){2026, 6, 1};
    WT_SET(t.description, "Screen repair");
    CHECK(wt_db_add_ticket(&db, &t) == WT_OK);
    wt_ticket_free(&t);
    wt_ticket *tk = wt_db_ticket(&db, "1");
    wt_charge c = {.kind = WT_CHARGE_LABOUR_HOURLY, .quantity = 60, .unit = 5000, .taxable = true};
    WT_SET(c.description, "Labour");
    wt_db_apply_contract(&db, tk, &c);
    CHECK_EQ_I(c.discount_bp, 2000);
    CHECK(wt_ticket_add_charge(tk, &c) == WT_OK);
    wt_stock_item s = {0};
    WT_SET(s.description, "Screen");
    s.cost = 3000;
    s.price = 8000;
    s.quantity = 3;
    CHECK(wt_db_add_stock(&db, &s) == WT_OK);
    CHECK(wt_db_charge_stock(&db, tk, s.number, 1, -1, 0) == WT_OK);
    CHECK(tk->ncharges == 2 && tk->charges[1].discount_bp == 1000);
    wt_totals tot = wt_ticket_totals(tk, 0);
    CHECK_EQ_I(tot.labour, 4000);
    CHECK_EQ_I(tot.stock, 7200);
    CHECK_EQ_I(wt_db_contract_cost(&db, wt_db_contract(&db, "1")), 1000 + 800);
    wt_charge own = {.kind = WT_CHARGE_LABOUR_FLAT, .quantity = 1, .unit = 1000,
                     .discount_bp = 500};
    wt_db_apply_contract(&db, tk, &own);
    CHECK_EQ_I(own.discount_bp, 500); /* a discount given by hand is kept */

    /* a ticket for someone else is not discounted */
    wt_ticket t2;
    wt_ticket_init(&t2);
    t2.customer_no = other.number;
    t2.received = (wt_date){2026, 6, 1};
    WT_SET(t2.description, "Other");
    CHECK(wt_db_add_ticket(&db, &t2) == WT_OK);
    wt_ticket_free(&t2);
    wt_charge c2 = c;
    c2.discount_bp = 0;
    wt_db_apply_contract(&db, wt_db_ticket(&db, "2"), &c2);
    CHECK_EQ_I(c2.discount_bp, 0);

    /* payments */
    wt_contract_payment p = {0};
    WT_SET(p.contract, "c1");
    p.date = (wt_date){2026, 1, 5};
    p.amount = 5000;
    WT_SET(p.method, "Cash");
    CHECK(wt_db_add_contract_payment(&db, &p) == WT_OK);
    CHECK_EQ_I(p.id, 1);
    CHECK_EQ_I(wt_db_contract_due(&db, wt_db_contract(&db, "1")), 7000);
    wt_contract_payment over = p;
    over.amount = 7001;
    CHECK(wt_db_add_contract_payment(&db, &over) == WT_ERR_INVALID); /* more than is due */
    over.amount = 7000;
    CHECK(wt_db_add_contract_payment(&db, &over) == WT_OK);
    CHECK_EQ_I(wt_db_contract_due(&db, wt_db_contract(&db, "1")), 0);
    CHECK(wt_db_cancel_contract_payment(&db, over.id) == WT_OK);
    CHECK(wt_db_cancel_contract_payment(&db, over.id) == WT_ERR_CONFLICT);
    CHECK_EQ_I(wt_db_contract_due(&db, wt_db_contract(&db, "1")), 7000);
    wt_contract lower = *wt_db_contract(&db, "1");
    lower.fee = 4000;
    CHECK(wt_db_update_contract(&db, &lower) == WT_ERR_INVALID); /* below what was paid */
    CHECK(wt_db_remove_contract(&db, "1") == WT_ERR_CONFLICT);  /* it has payments */
    CHECK(wt_db_remove_customer(&db, cu.number) == WT_ERR_CONFLICT);

    char *page = wt_path_join(g_tmp, "contract.html");
    CHECK(page && wt_contract_write(&db, wt_db_contract(&db, "1"), page) == WT_OK);
    CHECK(page && file_contains(page, "Annual care plan"));
    CHECK(page && file_contains(page, "20.00%"));
    free(page);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);

    /* round trip, then cancel */
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK_EQ_I(db.ncontracts, 1);
    CHECK_EQ_I(db.ncontract_payments, 2);
    wt_contract *rk = wt_db_contract(&db, "C0000001");
    CHECK(rk && rk->labour_bp == 2000 && rk->fee == 12000);
    CHECK(rk && wt_db_contract_paid(&db, rk) == 5000);
    CHECK(wt_db_cancel_contract(&db, "1", (wt_date){2026, 3, 31}) == WT_OK);
    CHECK(wt_db_contract_for(&db, cu.number, (wt_date){2026, 6, 1}) == NULL);
    CHECK(wt_db_contract_for(&db, cu.number, (wt_date){2026, 3, 1}) != NULL);
    CHECK(wt_db_contract_for(&db, cu.number, (wt_date){2026, 3, 30}) != NULL);
    CHECK(wt_db_contract_for(&db, cu.number, (wt_date){2026, 3, 31}) == NULL); /* the cancel day */
    CHECK_EQ_I(wt_db_contract_due(&db, rk), 0); /* nothing owed once cancelled */
    wt_contract_payment late = {0};
    WT_SET(late.contract, "1");
    late.date = (wt_date){2026, 4, 1};
    late.amount = 100;
    CHECK(wt_db_add_contract_payment(&db, &late) == WT_ERR_CONFLICT);
    CHECK(wt_db_update_contract(&db, rk) == WT_ERR_CONFLICT);
    wt_contract k2 = {0};
    k2.customer_no = other.number;
    WT_SET(k2.description, "Trial");
    k2.start = k2.end = (wt_date){2026, 5, 1};
    CHECK(wt_db_add_contract(&db, &k2) == WT_OK);
    CHECK_STR(k2.number, "C0000002");
    CHECK(wt_db_remove_contract(&db, "2") == WT_OK); /* nothing paid */
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

/* A cell found by its column name, in the row whose first column is key. */
static const char *rcell(const wt_report *r, const char *key, const char *col)
{
    size_t c = 0;
    while (c < r->ncols && strcmp(r->col_name[c], col) != 0)
        c++;
    for (size_t row = 0; c < r->ncols && row < r->nrows; row++)
        if (strcmp(wt_report_cell(r, row, 0), key) == 0)
            return wt_report_cell(r, row, c);
    return "(missing)";
}

static const char *rtotal(const wt_report *r, const char *col)
{
    for (size_t c = 0; r->total && c < r->ncols; c++)
        if (strcmp(r->col_name[c], col) == 0)
            return r->total[c];
    return "(missing)";
}

static wt_status run_report(const wt_db *db, const char *id, const wt_report_args *a,
                            wt_report *r)
{
    const wt_report_def *d = wt_report_find(id);
    CHECK(d != NULL);
    return d ? wt_report_run(db, d, a, r) : WT_ERR_NOT_FOUND;
}

static void test_reports(void)
{
    /* the table model */
    wt_report r;
    CHECK(wt_report_init(&r, "T", "Name|#Amount|@Date") == WT_OK);
    CHECK_EQ_I(r.ncols, 3);
    CHECK(r.col_kind[1] == WT_COL_NUMBER && r.col_kind[2] == WT_COL_DATE);
    CHECK_STR(r.col_name[1], "Amount");
    const char *row1[] = {"Smith, \"Bob\"", "1.50", "2026-01-02"};
    CHECK(wt_report_add_row(&r, row1) == WT_OK);
    for (int i = 0; i < 40; i++) /* past the first allocation */
        CHECK(wt_report_add_row(&r, row1) == WT_OK);
    CHECK_EQ_I(r.nrows, 41);
    make_tmp_dir("report");
    char *csv = wt_path_join(g_tmp, "r.csv");
    CHECK(csv && wt_report_write_csv(&r, csv) == WT_OK);
    CHECK(csv && file_contains(csv, "\xEF\xBB\xBFName,Amount,Date\r\n"));
    CHECK(csv && file_contains(csv, "\"Smith, \"\"Bob\"\"\",1.50,2026-01-02\r\n"));
    free(csv);
    wt_report_free(&r);
    CHECK(wt_report_init(&r, "T", "a|b|c|d|e|f|g|h|i|j|k|l|m") == WT_ERR_INVALID);
    wt_report_free(&r);

    size_t nrep;
    const wt_report_def *defs = wt_reports(&nrep);
    CHECK(nrep >= 20);
    for (size_t i = 0; i < nrep; i++) /* ids are unique */
        CHECK(wt_report_find(defs[i].id) == &defs[i]);
    char label[64];
    CHECK(wt_report_option(wt_report_find("sales"), 1, label, sizeof label));
    CHECK_STR(label, "Point of sale only");
    CHECK(!wt_report_option(wt_report_find("sales"), 3, label, sizeof label));

    /* data: two customers, a repair paid by card with a deposit, one posted
     * to account and part-paid, a walk-in sale, an open ticket */
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    db.settings.tax_rate_bp = 0;
    db.settings.labour_rate = 4000;
    wt_customer ada = {0}, bob = {0};
    WT_SET(ada.name, "Ada");
    WT_SET(ada.phone, "0123");
    WT_SET(bob.name, "Bob");
    CHECK(wt_db_add_customer(&db, &ada) == WT_OK);
    CHECK(wt_db_add_customer(&db, &bob) == WT_OK);
    wt_employee kim = {0};
    WT_SET(kim.name, "Kim");
    kim.commission_bp = 1000;
    CHECK(wt_db_add_employee(&db, &kim) == WT_OK);
    wt_stock_item s = {0};
    WT_SET(s.description, "Screen");
    s.cost = 3000;
    s.price = 8000;
    s.quantity = 5;
    s.reorder_level = 4;
    CHECK(wt_db_add_stock(&db, &s) == WT_OK);

    wt_date jan5 = {2026, 1, 5}, jan9 = {2026, 1, 9}, feb2 = {2026, 2, 2};
    const char *spec[][4] = {{"Screen", "Apple", "SN-001", "1"}, {"Battery", "Apple", "SN-001", "1"},
                             {"Case", "", "", "0"}, {"Keyboard", "Dell", "DX9", "2"}};
    for (int i = 0; i < 4; i++) {
        wt_ticket t;
        wt_ticket_init(&t);
        t.customer_no = (uint32_t)atoi(spec[i][3]);
        t.sale = t.customer_no == 0;
        t.received = i == 3 ? feb2 : jan5;
        WT_SET(t.description, spec[i][0]);
        WT_SET(t.manufacturer, spec[i][1]);
        WT_SET(t.serial, spec[i][2]);
        if (i == 0) {
            t.deposit = 1000;
            WT_SET(t.deposit_method, "Cash");
        }
        CHECK(wt_db_add_ticket(&db, &t) == WT_OK);
        wt_ticket_free(&t);
    }
    wt_ticket *t1 = wt_db_ticket(&db, "1"), *t2 = wt_db_ticket(&db, "2"),
              *t3 = wt_db_ticket(&db, "3");
    wt_charge lab = {.kind = WT_CHARGE_LABOUR_HOURLY, .quantity = 90, .unit = 4000};
    WT_SET(lab.description, "Repair");
    WT_SET(lab.employee, "Kim");
    CHECK(wt_ticket_add_charge(t1, &lab) == WT_OK); /* 60.00 */
    CHECK(wt_db_charge_stock(&db, t1, s.number, 1, -1, 0) == WT_OK); /* 80.00 */
    lab.quantity = 30;
    CHECK(wt_ticket_add_charge(t2, &lab) == WT_OK); /* 20.00 */
    CHECK(wt_db_charge_stock(&db, t3, s.number, 2, -1, 0) == WT_OK); /* 160.00 */
    CHECK(wt_db_close_ticket(&db, t1, "Card", 0, 0, jan9) == WT_OK);
    CHECK(wt_db_close_ticket(&db, t2, "Post to account", 0, 0, jan9) == WT_OK);
    CHECK(wt_db_close_ticket(&db, t3, "Cash", 0, 0, jan9) == WT_OK);
    wt_payment p = {0};
    p.date = feb2;
    p.time = -1;
    p.account = (wt_account){WT_ACCOUNT_CUSTOMER, 1};
    WT_SET(p.ticket, "2");
    p.amount = 500;
    WT_SET(p.method, "Cash");
    CHECK(wt_db_add_payment(&db, &p) == WT_OK);

    wt_report_args a = {0};
    wt_report_args jan = {.from = {2026, 1, 1}, .to = {2026, 1, 31}};

    CHECK(run_report(&db, "receipts", &a, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 4); /* deposit, card balance, sale, account payment */
    CHECK_STR(rtotal(&r, "Amount"), "305.00"); /* 10 + 130 + 160 + 5 */
    CHECK_STR(r.subtitle, "All dates");
    wt_report_free(&r);
    a.option = 1;
    CHECK(run_report(&db, "receipts", &a, &r) == WT_OK);
    CHECK_STR(rcell(&r, "Cash", "Amount"), "175.00");
    CHECK_STR(rcell(&r, "Cash", "Receipts"), "3");
    CHECK_STR(rcell(&r, "Card", "Amount"), "130.00");
    wt_report_free(&r);
    a.option = 0;
    CHECK(run_report(&db, "receipts", &jan, &r) == WT_OK);
    CHECK_STR(rtotal(&r, "Amount"), "300.00"); /* the February payment is left out */
    CHECK_STR(r.subtitle, "From 2026-01-01 to 2026-01-31");
    wt_report_free(&r);

    CHECK(run_report(&db, "revenue", &jan, &r) == WT_OK);
    CHECK_STR(rtotal(&r, "Labour"), "80.00");
    CHECK_STR(rtotal(&r, "Stock"), "240.00");
    CHECK_STR(rtotal(&r, "Total"), "320.00");
    wt_report_free(&r);

    CHECK(run_report(&db, "account-due", &a, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 1);
    CHECK_STR(rcell(&r, "2026-01-09", "Due"), "15.00");
    CHECK_STR(rcell(&r, "2026-01-09", "Paid"), "5.00");
    wt_report_free(&r);

    CHECK(run_report(&db, "commission", &a, &r) == WT_OK);
    CHECK_STR(rcell(&r, "Kim", "Labour"), "80.00");
    CHECK_STR(rcell(&r, "Kim", "Commission"), "8.00");
    CHECK_STR(rcell(&r, "Kim", "Hours"), "2.00");
    CHECK_STR(rcell(&r, "Kim", "Tickets"), "2");
    wt_report_free(&r);

    CHECK(run_report(&db, "deposits", &a, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 0); /* the deposit's ticket is closed */
    wt_report_free(&r);

    CHECK(run_report(&db, "sales", &a, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 3);
    wt_report_free(&r);
    a.option = 1;
    CHECK(run_report(&db, "sales", &a, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 1);
    CHECK_STR(rtotal(&r, "Total"), "160.00");
    wt_report_free(&r);
    a.option = 7;
    CHECK(run_report(&db, "sales", &a, &r) == WT_ERR_INVALID); /* no such option */
    wt_report_free(&r);
    a.option = 0;

    CHECK(run_report(&db, "open-tickets", &a, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 1);
    CHECK_STR(wt_report_cell(&r, 0, 0), "00000004");
    wt_report_free(&r);
    CHECK(run_report(&db, "incomplete", &a, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 1);
    wt_report_free(&r);

    CHECK(run_report(&db, "days", &a, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 2); /* the sale is not a repair */
    CHECK_STR(rcell(&r, "00000001", "Days"), "4");
    wt_report_free(&r);

    CHECK(run_report(&db, "charges", &a, &r) == WT_OK);
    CHECK_STR(rcell(&r, "Labour (hourly)", "Quantity"), "2.00");
    CHECK_STR(rcell(&r, "Labour (hourly)", "Times"), "2");
    CHECK_STR(rcell(&r, "Stock and parts", "Quantity"), "3");
    CHECK_STR(rtotal(&r, "Amount"), "320.00");
    wt_report_free(&r);

    CHECK(run_report(&db, "models", &a, &r) == WT_OK);
    CHECK_STR(rcell(&r, "Apple", "Tickets"), "2");
    CHECK_STR(rcell(&r, "Dell", "Tickets"), "1");
    wt_report_free(&r);

    CHECK(run_report(&db, "equipment", &a, &r) == WT_ERR_INVALID); /* needs a search */
    wt_report_free(&r);
    WT_SET(a.search, "sn-0");
    CHECK(run_report(&db, "equipment", &a, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 2);
    wt_report_free(&r);
    a.search[0] = '\0';

    CHECK(run_report(&db, "customer-tickets", &a, &r) == WT_ERR_INVALID);
    wt_report_free(&r);
    a.customer = 1;
    CHECK(run_report(&db, "customer-tickets", &a, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 2);
    CHECK_STR(rtotal(&r, "Owed"), "15.00");
    CHECK_STR(r.title, "Ticket summary: Ada");
    wt_report_free(&r);
    a.customer = 0;

    CHECK(run_report(&db, "top-customers", &a, &r) == WT_OK);
    CHECK_STR(wt_report_cell(&r, 0, 1), "Ada");
    CHECK_STR(rcell(&r, "1", "Spent"), "160.00");
    wt_report_free(&r);

    CHECK(run_report(&db, "customers", &a, &r) == WT_OK);
    CHECK_STR(rcell(&r, "1", "Tickets"), "2");
    CHECK_STR(rcell(&r, "1", "Last visit"), "2026-01-05");
    wt_report_free(&r);

    a.option = 1;
    CHECK(run_report(&db, "stock", &a, &r) == WT_OK);
    CHECK_EQ_I(r.nrows, 1); /* 2 left, reorder at 4 */
    CHECK_STR(rtotal(&r, "Value at cost"), "60.00");
    wt_report_free(&r);
    a.option = 0;

    wt_period per = {0};
    per.employee = kim.number;
    per.date = (wt_date){2026, 1, 6}; /* a Tuesday */
    per.start = 600;
    per.end = 720;
    CHECK(wt_db_add_period(&db, &per) == WT_OK);
    wt_report_args day = {.from = {2026, 1, 6}, .to = {2026, 1, 6}};
    CHECK(run_report(&db, "utilization", &day, &r) == WT_OK);
    CHECK_STR(rcell(&r, "Kim", "Hours booked"), "2.00");
    CHECK_STR(rcell(&r, "Kim", "Hours available"), "9.00"); /* 09:00-18:00 */
    CHECK_STR(rcell(&r, "Kim", "Utilization %"), "22.2");
    wt_report_free(&r);

    wt_report_args back = {.from = {2026, 2, 1}, .to = {2026, 1, 1}};
    CHECK(run_report(&db, "revenue", &back, &r) == WT_ERR_INVALID);
    wt_report_free(&r);

    /* every report runs on this data, and writes a page */
    char *page = wt_path_join(g_tmp, "report.html");
    for (size_t i = 0; page && i < nrep; i++) {
        wt_report_args any = {.customer = 1};
        WT_SET(any.search, (defs[i].params & WT_RP_TICKET) ? "1" : "SN");
        wt_status st = wt_report_run(&db, &defs[i], &any, &r);
        CHECK(st == WT_OK);
        if (st == WT_OK)
            CHECK(wt_report_write_html(&db, &r, page) == WT_OK);
        wt_report_free(&r);
    }
    CHECK(run_report(&db, "revenue", &a, &r) == WT_OK);
    CHECK(page && wt_report_write_html(&db, &r, page) == WT_OK);
    CHECK(page && file_contains(page, "<td>09/01/2026</td>")); /* dates in the shop's order */
    CHECK(page && file_contains(page, "<tr class=\"total\">"));
    wt_report_free(&r);
    free(page);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

static void test_quotes(void)
{
    char no[WT_TICKET_NO_LEN + 1];
    CHECK(wt_quote_normalize_no("12", no) == WT_OK && strcmp(no, "Q0000012") == 0);
    CHECK(wt_quote_normalize_no("q12", no) == WT_OK && strcmp(no, "Q0000012") == 0);
    CHECK(wt_quote_normalize_no("Q0000012", no) == WT_OK && strcmp(no, "Q0000012") == 0);
    CHECK(wt_quote_normalize_no("Q", no) != WT_OK);
    CHECK(wt_quote_normalize_no("0", no) != WT_OK);
    CHECK(wt_quote_normalize_no("12345678", no) != WT_OK);
    CHECK(wt_quote_normalize_no("M12", no) != WT_OK);

    wt_date d = wt_date_add_days((wt_date){2026, 12, 10}, 30);
    CHECK(d.year == 2027 && d.month == 1 && d.day == 9);
    d = wt_date_add_days((wt_date){2024, 2, 28}, 1);
    CHECK(d.month == 2 && d.day == 29);
    d = wt_date_add_days((wt_date){2026, 1, 1}, -1);
    CHECK(d.year == 2025 && d.month == 12 && d.day == 31);
    CHECK(wt_date_compare((wt_date){2026, 1, 2}, (wt_date){2026, 1, 3}) < 0);
    CHECK(wt_date_compare((wt_date){2026, 1, 3}, (wt_date){2026, 1, 3}) == 0);

    make_tmp_dir("quote");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    wt_customer c = {0};
    WT_SET(c.name, "Grace Hopper");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    wt_stock_item s = {0};
    WT_SET(s.description, "Screen");
    s.cost = 4000;
    s.price = 9000;
    s.quantity = 5;
    s.taxable = true;
    CHECK(wt_db_add_stock(&db, &s) == WT_OK);

    wt_quote q;
    wt_quote_init(&q);
    q.t.customer_no = 99;
    WT_SET(q.t.description, "Replace screen");
    CHECK(wt_db_add_quote(&db, &q) == WT_ERR_NOT_FOUND); /* no such customer */
    q.t.customer_no = c.number;
    q.t.received = (wt_date){2026, 12, 1};
    q.valid_until = (wt_date){2026, 12, 31};
    WT_SET(q.t.manufacturer, "Apple");
    CHECK(wt_db_add_quote(&db, &q) == WT_OK);
    CHECK_STR(q.t.number, "Q0000001");
    wt_quote *p = wt_db_quote(&db, "1");
    CHECK(p != NULL);
    if (!p) {
        wt_db_close(&db);
        return;
    }
    CHECK(wt_db_quote_stock(&db, p, s.number, 2, -1, 0) == WT_OK);
    CHECK(wt_db_quote_stock(&db, p, "nope", 1, -1, 0) == WT_ERR_NOT_FOUND);
    CHECK_EQ_I(wt_db_stock(&db, s.number)->quantity, 5); /* a quote takes nothing */
    wt_charge fit = {.kind = WT_CHARGE_LABOUR_FLAT, .quantity = 1, .unit = 5000, .taxable = true};
    WT_SET(fit.description, "Fitting");
    CHECK(wt_ticket_add_charge(&p->t, &fit) == WT_OK);
    CHECK_EQ_I(wt_ticket_totals(&p->t, 0).total, 23000);

    CHECK(wt_quote_state_of(p, (wt_date){2026, 12, 31}) == WT_QUOTE_OPEN);
    CHECK(wt_quote_state_of(p, (wt_date){2027, 1, 1}) == WT_QUOTE_EXPIRED);
    p->declined = true;
    CHECK(wt_quote_state_of(p, (wt_date){2026, 12, 2}) == WT_QUOTE_DECLINED);
    CHECK(wt_db_remove_customer(&db, c.number) == WT_ERR_CONFLICT);

    int hits = 0;
    CHECK_EQ_I(wt_db_find_quotes(&db, "Q1", count_quote, &hits), 1);
    CHECK_EQ_I(wt_db_find_quotes(&db, "hopper", NULL, NULL), 1);
    CHECK_EQ_I(wt_db_find_quotes(&db, "zzz", NULL, NULL), 0);

    /* saved and loaded again */
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    p = wt_db_quote(&db, "Q0000001");
    CHECK(p && p->t.ncharges == 2 && p->declined && p->valid_until.day == 31 &&
          strcmp(p->t.manufacturer, "Apple") == 0 && p->t.received.day == 1);
    if (!p) {
        wt_db_close(&db);
        return;
    }
    CHECK(!p->t.charges[0].inventory && strcmp(p->t.charges[0].stock_no, s.number) == 0);

    /* converted to a work ticket: stock comes out now */
    char tno[WT_TICKET_NO_LEN + 1];
    CHECK(wt_db_convert_quote(&db, p, (wt_date){2026, 12, 5}, tno) == WT_OK);
    wt_ticket *t = wt_db_ticket(&db, tno);
    CHECK(t != NULL);
    if (t) {
        CHECK(t->ncharges == 2 && t->charges[0].inventory && t->charges[0].unit == 9000);
        CHECK(t->received.day == 5 && strstr(t->notes, "From quotation Q0000001") != NULL);
        CHECK_STR(t->manufacturer, "Apple");
    }
    CHECK_EQ_I(wt_db_stock(&db, s.number)->quantity, 3);
    CHECK_STR(p->ticket_no, tno);
    CHECK(!p->declined && wt_quote_state_of(p, (wt_date){2030, 1, 1}) == WT_QUOTE_CONVERTED);
    CHECK(wt_db_convert_quote(&db, p, (wt_date){2026, 12, 5}, NULL) == WT_ERR_CONFLICT);
    CHECK(wt_db_quote_stock(&db, p, s.number, 1, -1, 0) == WT_ERR_CONFLICT);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    p = wt_db_quote(&db, "1");
    CHECK(p && strcmp(p->ticket_no, tno) == 0);
    CHECK(wt_db_remove_quote(&db, "1") == WT_OK);
    CHECK(wt_db_remove_quote(&db, "1") == WT_ERR_NOT_FOUND);
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db_close(&db);
    cleanup_tmp_dir();
}

static void test_booking(void)
{
    /* the checklist's letters */
    char k[WT_CHECK_COUNT + 1] = "";
    CHECK(wt_check_get(k, 0) == WT_CHECK_BLANK && wt_check_get(k, 99) == WT_CHECK_BLANK);
    wt_check_set(k, 2, WT_CHECK_FAULT);
    wt_check_set(k, 7, WT_CHECK_WORKS);
    wt_check_set(k, WT_CHECK_COUNT, WT_CHECK_WORKS); /* past the end: ignored */
    CHECK(strlen(k) == WT_CHECK_COUNT && wt_check_valid(k));
    CHECK(wt_check_get(k, 2) == WT_CHECK_FAULT && wt_check_get(k, 7) == WT_CHECK_WORKS);
    char text[600];
    wt_check_list(k, WT_CHECK_FAULT, text, sizeof text);
    CHECK_STR(text, "Buttons");
    wt_check_list("yy", WT_CHECK_WORKS, text, sizeof text); /* shorter: saved by an older version */
    CHECK_STR(text, "Powers on, Screen and touch");
    wt_check_list("yy", WT_CHECK_WORKS, text, 12);
    CHECK_STR(text, "Powers on"); /* never half a name */
    wt_check_set(k, 2, WT_CHECK_BLANK);
    wt_check_set(k, 7, WT_CHECK_BLANK);
    CHECK_STR(k, "");
    CHECK(!wt_check_valid("yz") && !wt_check_valid("yyyyyyyyyyyyyyyyyyyyyyyyyyy"));

    make_tmp_dir("book");
    CHECK(wt_db_init_dir(g_tmp) == WT_OK);
    wt_db db;
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK(!db.settings.checklist && !db.settings.ftp_tls); /* both are optional */
    CHECK(wt_settings_set(&db.settings, "checklist", "yes") == WT_OK);
    CHECK(wt_settings_set(&db.settings, "ftp_tls", "yes") == WT_OK);
    CHECK(wt_settings_set(&db.settings, "ftp_tls", "maybe") == WT_ERR_INVALID);
    wt_customer c = {0};
    WT_SET(c.name, "Ada Lovelace");
    CHECK(wt_db_add_customer(&db, &c) == WT_OK);
    wt_ticket t;
    wt_ticket_init(&t);
    t.customer_no = c.number;
    t.received = wt_date_today();
    t.estimate = 8999;
    WT_SET(t.description, "Screen");
    WT_SET(t.status, "In progress");
    CHECK(wt_db_add_ticket(&db, &t) == WT_OK);
    wt_ticket *p = wt_db_ticket(&db, "1");
    CHECK(p->approval == WT_APPROVAL_NONE && p->approval_time == -1 && !wt_check_any(p));
    CHECK(wt_db_save(&db) == WT_OK);

    /* the status follows the answer */
    wt_date d = {2026, 12, 22};
    CHECK(wt_ticket_set_approval(p, WT_APPROVAL_WAITING, 8999, "", "", d, 600) == WT_OK);
    CHECK_STR(p->status, "Waiting for approval");
    CHECK(wt_ticket_set_approval(p, WT_APPROVAL_APPROVED, 0, "Ada", "Phone", d, 600) == WT_ERR_INVALID);
    CHECK(wt_ticket_set_approval(p, WT_APPROVAL_APPROVED, 8999, " ", "Phone", d, 600) == WT_ERR_INVALID);
    CHECK(p->approval == WT_APPROVAL_WAITING); /* refused: nothing changed */
    CHECK(wt_ticket_set_approval(p, WT_APPROVAL_DECLINED, 8999, "Ada", "Email", d, 600) == WT_OK);
    CHECK_STR(p->status, "Estimate declined");
    CHECK(p->completed); /* nothing more to do: it waits to be collected */
    CHECK(wt_ticket_set_approval(p, WT_APPROVAL_APPROVED, 8999, "Ada Lovelace", "Phone", d, 14 * 60 + 5) == WT_OK);
    CHECK_STR(p->status, "In progress");
    CHECK(!p->completed); /* they changed their mind */
    wt_approval_text(p, &db.settings, text, sizeof text);
    CHECK_STR(text, "Approved: \xC2\xA3" "89.99 by Ada Lovelace, Phone, 22/12/2026 14:05");
    CHECK(!wt_approval_outdated(p));
    WT_SET(p->status, "Waiting for parts"); /* another status is left alone */
    CHECK(wt_ticket_set_approval(p, WT_APPROVAL_APPROVED, 8999, "Ada Lovelace", "Phone", d, 14 * 60 + 5) == WT_OK);
    CHECK_STR(p->status, "Waiting for parts");

    wt_check_set(p->checklist, 0, WT_CHECK_WORKS);
    wt_check_set(p->checklist, 6, WT_CHECK_FAULT);
    WT_SET(p->condition, "Cracked back");
    CHECK(wt_db_save(&db) == WT_OK);
    wt_settings s = db.settings;
    wt_db_close(&db);

    /* saved and loaded */
    CHECK(wt_db_open(&db, g_tmp, true, NULL) == WT_OK);
    CHECK(db.settings.checklist && db.settings.ftp_tls);
    p = wt_db_ticket(&db, "1");
    CHECK(p->approval == WT_APPROVAL_APPROVED);
    CHECK_EQ_I(p->approval_amount, 8999);
    CHECK_STR(p->approval_by, "Ada Lovelace");
    CHECK_STR(p->approval_method, "Phone");
    CHECK(wt_date_compare(p->approval_date, d) == 0 && p->approval_time == 14 * 60 + 5);
    CHECK(wt_check_get(p->checklist, 6) == WT_CHECK_FAULT);
    CHECK_STR(p->condition, "Cracked back");
    activity_lines("1", &s, text, sizeof text);
    CHECK(strstr(text, "|Booking-in checklist: Powers on: Works, Rear camera: Fault|") != NULL);
    CHECK(strstr(text, "|Estimate approved: \xC2\xA3" "89.99, Ada Lovelace, Phone") != NULL);
    CHECK(strstr(text, "Existing damage: (blank) \xE2\x86\x92 Cracked back") != NULL);

    /* on the booking slip */
    wt_buf b = {0};
    CHECK(wt_receipt_ticket(&db, p, WT_RECEIPT_TEXT, &b) == WT_OK);
    CHECK(buf_has(&b, "Checked when booked in", 22) && buf_has(&b, "Working: Powers on", 18));
    CHECK(buf_has(&b, "Not working: Rear camera", 24) && !buf_has(&b, "Not tested", 10));
    CHECK(buf_has(&b, "Existing damage: Cracked back", 29) && buf_has(&b, "Approved: ", 10));
    wt_buf_free(&b);

    /* notifying the customer is in the history: once each, with who did it */
    wt_db_set_actor(&db, "Sam (network)");
    CHECK(wt_db_log_notification(&db, "1", WT_NOTE_READY, WT_NOTE_EMAIL) == WT_OK);
    CHECK(wt_db_save(&db) == WT_OK);
    CHECK(wt_db_save(&db) == WT_OK); /* nothing new: not logged twice */
    CHECK(wt_db_log_notification(&db, "1", WT_NOTE_UPDATE, WT_NOTE_PHONED) == WT_OK);
    CHECK(wt_db_save(&db) == WT_OK);
    activity_lines("1", &s, text, sizeof text);
    const char *tail = strstr(text, "|Customer notified");
    CHECK(tail != NULL);
    CHECK_STR(tail ? tail : "", "|Customer notified: Ready to collect (Email)|Customer notified: Repair update (Phoned)");
    wt_activity *acts;
    size_t nacts;
    CHECK(wt_activity_load(g_tmp, "1", &acts, &nacts) == WT_OK);
    CHECK_STR(nacts ? acts[nacts - 1].who : "", "Sam (network)");
    wt_activity_free(acts, nacts);

    /* the two statuses that end a repair complete the work, and undo it */
    p->completed = false;
    CHECK(wt_ticket_set_status(p, "beyond economical repair") && p->completed);
    CHECK(wt_ticket_set_approval(p, WT_APPROVAL_DECLINED, 100, "Ada", "Phone", d, 600) == WT_OK);
    CHECK_STR(p->status, "beyond economical repair");
    CHECK(wt_ticket_set_approval(p, WT_APPROVAL_APPROVED, 8999, "Ada", "Phone", d, 600) == WT_OK);
    CHECK(p->completed); /* only "Estimate declined" follows a new answer */
    CHECK(wt_ticket_set_status(p, "In progress") && !p->completed);
    p->completed = true;
    CHECK(wt_ticket_set_status(p, "Work complete") && p->completed);
    CHECK(wt_ticket_set_status(p, "Ready for collection") && p->completed);
    CHECK(!wt_ticket_set_status(p, "A status that is far too long to fit in the box"));
    CHECK(wt_ticket_set_status(p, "In progress"));
    p->completed = false;
    /* red in the lists: the repair isn't going ahead */
    CHECK(!wt_ticket_stopped(p));
    CHECK(WT_SET(p->status, "Beyond Economical Repair"));
    CHECK(wt_ticket_stopped(p));
    CHECK(wt_db_save(&db) == WT_OK);
    wt_db again;
    CHECK(wt_db_open(&again, g_tmp, false, NULL) == WT_OK);
    CHECK_STR(wt_db_ticket(&again, "1")->status, "Beyond Economical Repair");
    CHECK(wt_db_ticket(&again, "1")->completed); /* saved without the mark */
    wt_db_close(&again);
    FILE *web = tmpfile();
    CHECK(web && wt_weblink_write_record(web, &db, p) == WT_OK);
    if (web) {
        char rec[600] = "";
        rewind(web);
        CHECK(fread(rec, 1, sizeof rec - 1, web) > 0);
        CHECK(strstr(rec, "Beyond Econ. Repair ") != NULL);
        fclose(web);
    }
    WT_SET(p->status, "estimate declined");
    CHECK(wt_ticket_stopped(p));
    p->closed = true;
    CHECK(!wt_ticket_stopped(p));
    p->closed = false;
    WT_SET(p->status, "In progress");

    p->estimate = 12000;
    CHECK(wt_approval_outdated(p));
    CHECK(wt_ticket_set_approval(p, WT_APPROVAL_NONE, 0, "", "", d, 0) == WT_OK);
    CHECK(p->approval == WT_APPROVAL_NONE && !p->approval_by[0] && !wt_approval_outdated(p));
    p->checklist[0] = p->condition[0] = '\0';
    CHECK(wt_receipt_ticket(&db, p, WT_RECEIPT_TEXT, &b) == WT_OK);
    CHECK(!buf_has(&b, "Checked when booked in", 22) && !buf_has(&b, "Approved", 8));
    wt_buf_free(&b);
    wt_db_close(&db);

    /* 0.22's tickets.tsv, without these columns, still loads; a bad one doesn't */
    char *path = wt_path_join(g_tmp, "tickets.tsv");
    static const char *const ends[] = {"", "\tq\t\t0\t0\t\t\t\t-1", "\t\t\t9\t0\t\t\t\t-1"};
    for (int i = 0; i < 3; i++) {
        FILE *f = wt_fopen(path, "wb");
        fprintf(f, "# bookr-tickets v1\n00000001\t1\t2024-01-02\t\t\t\tOld\t\t\t\t0\t\t-1\t0\t0\t\t0\t\t0\t0\t0\t\t0\t500\t-1\t1234%s\n", ends[i]);
        fclose(f);
        wt_status st = wt_db_open(&db, g_tmp, false, NULL);
        CHECK(i ? st == WT_ERR_PARSE : st == WT_OK);
        if (st == WT_OK) {
            CHECK(db.ntickets == 1 && db.tickets[0].approval == WT_APPROVAL_NONE &&
                  strcmp(db.tickets[0].device_password, "1234") == 0);
            wt_db_close(&db);
        }
    }
    free(path);
    cleanup_tmp_dir();
}

/* the home screen's buttons: saved text, moving, and fitting them in */
static void test_tiles(void)
{
    static const char *const names[] = {"a", "bb", "ccc", "dddd", "e"};
    wt_tile t[5];
    char buf[64];
    size_t n = wt_tiles_parse("ccc:ff8000,zz:112233,a,ccc,bb:12345,dddd:12345G,", names, 5, t);
    CHECK_EQ_I(n, 4); /* the unknown one and the repeat are left out */
    CHECK(t[0].kind == 2 && t[0].colour == 0xFF8000);
    CHECK(t[1].kind == 0 && t[1].colour == WT_TILE_USUAL);
    CHECK(t[2].kind == 1 && t[2].colour == WT_TILE_USUAL);
    CHECK(t[3].kind == 3 && t[3].colour == WT_TILE_USUAL);
    CHECK(wt_tiles_format(t, n, names, buf, sizeof buf));
    CHECK_STR(buf, "ccc:FF8000,a,bb,dddd");
    CHECK(!wt_tiles_format(t, n, names, buf, 20));
    CHECK(wt_tiles_format(t, n, names, buf, 21));
    CHECK(!wt_tiles_format(t, n, names, buf, 0));
    t[1].colour = 0; /* black is a colour too */
    CHECK(wt_tiles_format(t, 2, names, buf, sizeof buf));
    CHECK_STR(buf, "ccc:FF8000,a:000000");
    CHECK(wt_tiles_format(t, 0, names, buf, sizeof buf));
    CHECK_STR(buf, "");
    CHECK_EQ_I(wt_tiles_parse("", names, 5, t), 0);
    CHECK_EQ_I(wt_tiles_parse(",,:,:FF0000,A", names, 5, t), 0);

    n = wt_tiles_parse("a,bb,ccc,dddd,e", names, 5, t);
    wt_tiles_move(t, n, 0, 3);
    wt_tiles_format(t, n, names, buf, sizeof buf);
    CHECK_STR(buf, "bb,ccc,dddd,a,e");
    wt_tiles_move(t, n, 4, 1);
    wt_tiles_format(t, n, names, buf, sizeof buf);
    CHECK_STR(buf, "bb,e,ccc,dddd,a");
    wt_tiles_move(t, n, 2, 2);
    wt_tiles_move(t, n, 5, 0);
    wt_tiles_move(t, n, 0, 5);
    wt_tiles_remove(t, &n, 4);
    wt_tiles_remove(t, &n, 0);
    wt_tiles_remove(t, &n, 3);
    wt_tiles_format(t, n, names, buf, sizeof buf);
    CHECK_STR(buf, "e,ccc,dddd");
    CHECK(wt_tiles_find(t, n, 3) == 2 && wt_tiles_find(t, n, 0) == -1);

    wt_tile_space s = {1000, 800, 190, 104, 120, 48, 14, 3, 110};
    wt_tile_grid g = wt_tiles_grid(9, &s);
    CHECK(g.cols == 3 && g.rows == 3 && g.w == 190 && g.h == 104);
    g = wt_tiles_grid(0, &s);
    CHECK(g.cols == 3 && g.rows == 0);
    /* whatever the number and the window, they fit, or are as small as they go */
    for (s.width = 598; s.width <= 1600; s.width += 167)
        for (s.height = 100; s.height <= 1000; s.height += 50)
            for (size_t k = 1; k <= 30; k++) {
                g = wt_tiles_grid(k, &s);
                int wide = g.cols * (g.w + s.gap) - s.gap, high = g.rows * (g.h + s.gap) - s.gap;
                CHECK(wide <= s.width && g.w >= s.min_w && g.w <= s.w);
                CHECK(g.h >= s.min_h && g.h <= s.h && (high <= s.height || g.h == s.min_h));
                CHECK((size_t)(g.cols * g.rows) >= k && g.cols >= 3);
            }
}

int main(void)
{
    srand((unsigned)time(NULL));
    test_strutil();
    test_money();
    test_dates();
    test_ticket_numbers();
    test_totals();
    test_tsv_roundtrip();
    test_numbering();
    test_db_roundtrip();
    test_stock_items();
    test_stock_db();
    test_legacy_encoding();
    test_accounts();
    test_ticket_list_columns();
    test_receipt();
    test_quotes();
    test_orders();
    test_schedule();
    test_contracts();
    test_reports();
    test_timeclock();
    test_passwords();
    test_backup();
    test_backup_auto();
    test_clear_passwords();
    test_notify();
    test_smtp();
    test_layby();
    test_import_old();
    test_import_old_no_customer_numbers();
    test_reset();
    test_remove_ticket();
    test_activity();
    test_ticket_counts();
    test_estimate();
    test_booking();
    test_tiles();
    if (g_failures) {
        fprintf(stderr, "%d of %d checks FAILED\n", g_failures, g_checks);
        return 1;
    }
    printf("all %d checks passed\n", g_checks);
    return 0;
}
