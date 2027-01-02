/* Bookr command-line front end. */
#include "publish.h"
#include "activity.h"
#include "args.h"
#include "backup.h"
#include "import_old.h"
#include "booking.h"
#include "smtp.h"
#include "db.h"
#include "fsutil.h"
#include "invoice.h"
#include "receipt.h"
#include "quote.h"
#include "strutil.h"
#include "weblink.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#endif

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#  include <shellapi.h>
#endif

#define WT_VERSION "0.28.1"

static const wt_optspec OPTIONS[] = {
    /* customer fields */
    {"number", true}, {"name", true}, {"contact", true}, {"addr1", true},
    {"addr2", true}, {"addr3", true}, {"postcode", true}, {"phone", true},
    {"mobile", true}, {"email", true},
    /* ticket fields */
    {"customer", true}, {"desc", true}, {"make", true}, {"model", true},
    {"serial", true}, {"work", true}, {"priority", false}, {"collect", true},
    {"collect-time", true}, {"deposit", true}, {"deposit-method", true}, {"estimate", true},
    {"passcode", true},
    {"received", true}, {"status", true}, {"notes", true},
    /* charges */
    {"rate", true}, {"employee", true}, {"no-tax", false}, {"stock-no", true},
    {"discount", true}, {"with-stock", false}, {"method", true},
    /* listing */
    {"open", false}, {"all", false},
    /* stock */
    {"unit", true}, {"category", true}, {"cost", true}, {"price", true},
    {"flexible", false}, {"qty", true}, {"reorder", true}, {"tax", false},
    {"web", false}, {"no-web", false},
    /* sales */
    {"walk-in", false},
    /* accounts */
    {"holder", true}, {"amount", true}, {"month", true}, {"out", true},
    {"date", true},
    /* lay-bys */
    {"stock", true}, {"pay", true},
    /* import and reset */
    {"customers", true}, {"tickets", true}, {"yes", false},
    /* printing */
    {"printer", true}, {"text", false},
    /* quotations */
    {"valid", true},
    /* stock orders */
    {"supplier", true}, {"code", true}, {"markup", true}, {"order-qty", true},
    /* scheduler */
    {"commission", true}, {"off", true}, {"from", true}, {"to", true}, {"note", true},
    {"start", true}, {"end", true}, {"ticket", true}, {"labour", false}, {"details", false},
    /* service contracts and reports */
    {"fee", true}, {"labour-discount", true}, {"parts-discount", true},
    {"option", true}, {"csv", true}, {"search", true},
};

static int fail(const char *what, wt_status st)
{
    fprintf(stderr, "bookr-cli: %s: %s\n", what, wt_status_str(st));
    return 1;
}

static int usage_error(const char *msg)
{
    fprintf(stderr, "bookr-cli: %s (try: bookr-cli help)\n", msg);
    return 2;
}

static void money(wt_cents v, char out[24])
{
    wt_format_fixed2(v, out);
}

/* -------------------------------------------------------------- printing */

static void print_customer_line(const wt_customer *c, void *ctx)
{
    (void)ctx;
    printf("%6u  %-30s  %-16s  %s\n", (unsigned)c->number, c->name, c->phone, c->postcode);
}

static void print_person(const char *kind, const wt_customer *c)
{
    printf("%s %u\n", kind, (unsigned)c->number);
    printf("  Name      %s\n", c->name);
    if (c->contact[0]) printf("  Contact   %s\n", c->contact);
    if (c->address1[0]) printf("  Address   %s\n", c->address1);
    if (c->address2[0]) printf("            %s\n", c->address2);
    if (c->address3[0]) printf("            %s\n", c->address3);
    if (c->postcode[0]) printf("  Postcode  %s\n", c->postcode);
    if (c->phone[0]) printf("  Phone     %s\n", c->phone);
    if (c->mobile[0]) printf("  Mobile    %s\n", c->mobile);
    if (c->email[0]) printf("  Email     %s\n", c->email);
}

static void print_customer(const wt_customer *c)
{
    print_person("Customer", c);
}

typedef struct {
    wt_db *db;
    bool open_only;
} list_ctx;

static void print_ticket_line(const wt_ticket *t, void *vctx)
{
    const list_ctx *lc = vctx;
    if (lc && lc->open_only && t->closed)
        return;
    char recv[11];
    wt_date_format(t->received, recv);
    const wt_customer *c = lc ? wt_db_customer(lc->db, t->customer_no) : NULL;
    printf("%s %c %s  %-24.24s  %-28.28s  %s\n", t->number, t->priority ? '!' : ' ', recv,
           c ? c->name : (t->customer_no == WT_WALK_IN ? "Walk-in" : "?"), t->description,
           t->closed ? "CLOSED" : t->status[0] ? t->status : t->completed ? "Complete" : "");
}

static const char *charge_kind_name(wt_charge_kind k)
{
    switch (k) {
    case WT_CHARGE_LABOUR_HOURLY: return "labour";
    case WT_CHARGE_LABOUR_FLAT: return "flat";
    case WT_CHARGE_STOCK: return "stock";
    case WT_CHARGE_PERCENT: return "percent";
    }
    return "?";
}

static void print_charges(const wt_db *db, const wt_ticket *t);

static void print_ticket(wt_db *db, const wt_ticket *t)
{
    const wt_settings *s = &db->settings;
    const wt_customer *c = wt_db_customer(db, t->customer_no);
    char d1[11], d2[11], tm[6];

    wt_date_format(t->received, d1);
    printf("%s %s%s\n", t->sale ? "Sale" : "Ticket", t->number, t->priority ? "  [PRIORITY]" : "");
    if (t->customer_no == WT_WALK_IN)
        printf("  Customer      walk-in\n");
    else
        printf("  Customer      %u  %s\n", (unsigned)t->customer_no, c ? c->name : "(missing)");
    if (t->received_time >= 0) {
        char bt[6];
        wt_time_format(t->received_time, bt);
        printf("  Received      %s %s\n", d1, bt);
    } else {
        printf("  Received      %s\n", d1);
    }
    if (t->manufacturer[0] || t->model[0])
        printf("  Equipment     %s %s\n", t->manufacturer, t->model);
    if (t->serial[0])
        printf("  %-13s %s\n", s->serial_label, t->serial);
    if (t->device_password[0])
        printf("  Password      %s\n", t->device_password);
    printf("  Description   %s\n", t->description);
    if (t->work_required[0])
        printf("  Work required %s\n", t->work_required);
    if (t->estimate) {
        char em[24];
        wt_format_fixed2(t->estimate, em);
        printf("  Estimate      %s%s\n", s->currency, em);
    }
    if (t->approval != WT_APPROVAL_NONE) {
        char ap[300];
        wt_approval_text(t, s, ap, sizeof ap);
        printf("  Approval      %s%s\n", ap,
               wt_approval_outdated(t) ? " (the estimate has changed since)" : "");
    }
    for (int k = WT_CHECK_WORKS; k < WT_CHECK_ANSWERS; k++) {
        char items[500];
        wt_check_list(t->checklist, (wt_check_answer)k, items, sizeof items);
        if (items[0])
            printf("  %-13s %s\n", wt_check_answer_label((wt_check_answer)k), items);
    }
    if (t->condition[0])
        printf("  Damage        %s\n", t->condition);
    printf("  Status        %s%s\n", t->closed ? "Closed" : (t->status[0] ? t->status : "Open"),
           !t->closed && t->completed ? " (work complete)" : "");
    if (wt_date_is_set(t->collect_date)) {
        wt_date_format(t->collect_date, d2);
        wt_time_format(t->collect_time, tm);
        printf("  %-13s %s %s\n", t->collected ? s->collected_label : s->collect_label, d2, tm);
    }
    if (t->notes[0]) {
        printf("  Notes\n");
        const char *p = t->notes;
        while (*p) {
            size_t n = strcspn(p, "\n");
            printf("    %.*s\n", (int)n, p);
            p += n + (p[n] == '\n');
        }
    }
    print_charges(db, t);
    if (t->closed) {
        printf("  Paid by       %s\n", t->payment_method);
    }
}

static void print_charges(const wt_db *db, const wt_ticket *t)
{
    const wt_settings *s = &db->settings;
    char m[24];
    if (t->ncharges) {
        printf("  Charges\n");
        wt_totals tot = wt_ticket_totals(t, s->tax_rate_bp);
        for (size_t i = 0; i < t->ncharges; i++) {
            const wt_charge *ch = &t->charges[i];
            wt_cents amt = wt_charge_amount(ch);
            char detail[64] = "";
            char a[24], b[24];
            switch (ch->kind) {
            case WT_CHARGE_LABOUR_HOURLY:
                money(ch->unit, a);
                snprintf(detail, sizeof detail, "%lldh%02lldm @ %s/h",
                         (long long)(ch->quantity / 60), (long long)(ch->quantity % 60), a);
                break;
            case WT_CHARGE_STOCK:
                money(ch->unit, a);
                snprintf(detail, sizeof detail, "%lld x %s", (long long)ch->quantity, a);
                if (ch->discount_bp) {
                    wt_format_fixed2(ch->discount_bp, b);
                    size_t l = strlen(detail);
                    snprintf(detail + l, sizeof detail - l, " less %s%%", b);
                }
                break;
            case WT_CHARGE_PERCENT: {
                wt_format_fixed2(ch->quantity, a);
                snprintf(detail, sizeof detail, "%s%% of labour%s", a,
                         ch->percent_incl_stock ? " + stock" : "");
                wt_cents basis = tot.labour + (ch->percent_incl_stock ? tot.stock : 0);
                amt = wt_apply_bp(basis, ch->quantity);
                break;
            }
            case WT_CHARGE_LABOUR_FLAT:
                break;
            }
            money(amt, m);
            printf("   %2zu. %-7s %-30.30s %-26s %10s%s\n", i + 1, charge_kind_name(ch->kind),
                   ch->description, detail, m, ch->taxable ? "" : " (no tax)");
        }
        printf("  %70s %10s\n", "", "----------");
        money(tot.subtotal, m); printf("  %70s %10s\n", "Subtotal", m);
        money(tot.tax, m);      printf("  %70s %10s\n", "Tax", m);
        if (tot.discount) { money(-tot.discount, m); printf("  %70s %10s\n", "Discount", m); }
        money(tot.total, m);    printf("  %70s %10s\n", "Total", m);
        if (tot.deposit) { money(-tot.deposit, m); printf("  %70s %10s\n", "Deposit", m); }
        if (!t->sale && t->number[0] != 'Q') {
            money(tot.balance, m);
            printf("  %70s %10s\n", "Balance due", m);
        }
    } else if (t->deposit) {
        money(t->deposit, m);
        printf("  Deposit       %s (%s)\n", m, t->deposit_method);
    }
}

/* -------------------------------------------------------- field helpers */

static wt_status apply_customer_fields(wt_customer *c, const wt_args *a)
{
    struct {
        const char *opt;
        char *dst;
        size_t sz;
    } map[] = {
        {"name", c->name, sizeof c->name},
        {"contact", c->contact, sizeof c->contact},
        {"addr1", c->address1, sizeof c->address1},
        {"addr2", c->address2, sizeof c->address2},
        {"addr3", c->address3, sizeof c->address3},
        {"postcode", c->postcode, sizeof c->postcode},
        {"phone", c->phone, sizeof c->phone},
        {"mobile", c->mobile, sizeof c->mobile},
        {"email", c->email, sizeof c->email},
    };
    for (size_t i = 0; i < WT_ARRAY_LEN(map); i++) {
        const char *v = wt_args_get(a, map[i].opt);
        if (v && !wt_strcpy(map[i].dst, map[i].sz, v)) {
            fprintf(stderr, "bookr-cli: --%s is too long (max %zu bytes)\n", map[i].opt,
                    map[i].sz - 1);
            return WT_ERR_INVALID;
        }
    }
    return WT_OK;
}

static wt_status set_text_opt(const wt_args *a, const char *opt, char *dst, size_t sz)
{
    const char *v = wt_args_get(a, opt);
    if (v && !wt_strcpy(dst, sz, v)) {
        fprintf(stderr, "bookr-cli: --%s is too long (max %zu bytes)\n", opt, sz - 1);
        return WT_ERR_INVALID;
    }
    return WT_OK;
}

static bool parse_amount(const char *opt, const char *s, int64_t *out)
{
    if (wt_parse_fixed2(s, out) != WT_OK || *out < 0) {
        fprintf(stderr, "bookr-cli: %s: \"%s\" is not a valid amount\n", opt, s);
        return false;
    }
    return true;
}

static bool parse_count(const char *what, const char *s, int64_t *out)
{
    char *end;
    long long v = strtoll(s, &end, 10);
    if (!*s || *end || v <= 0) {
        fprintf(stderr, "bookr-cli: %s: \"%s\" must be a whole number above 0\n", what, s);
        return false;
    }
    *out = v;
    return true;
}

/* Parses "90", "1:30" (h:mm) or "1h30" into minutes. */
static bool parse_minutes(const char *s, int64_t *out)
{
    long long h = 0, m = 0;
    char sep = 0, tail;
    int n = sscanf(s, "%lld%c%lld%c", &h, &sep, &m, &tail);
    if (n == 1 && h > 0) {
        *out = h; /* plain minutes */
        return true;
    }
    if (n == 3 && (sep == ':' || sep == 'h') && h >= 0 && m >= 0 && m < 60 && h * 60 + m > 0) {
        *out = h * 60 + m;
        return true;
    }
    if (n == 2 && sep == 'h' && h > 0) {
        *out = h * 60;
        return true;
    }
    fprintf(stderr, "bookr-cli: \"%s\" is not a valid time (use 90, 1:30 or 1h30)\n", s);
    return false;
}

static wt_status apply_collect(wt_ticket *t, const wt_args *a)
{
    const char *d = wt_args_get(a, "collect");
    const char *tm = wt_args_get(a, "collect-time");
    if (d && wt_date_parse(d, &t->collect_date) != WT_OK) {
        fprintf(stderr, "bookr-cli: --collect must be a date like 2026-12-24\n");
        return WT_ERR_INVALID;
    }
    if (tm && wt_time_parse(tm, &t->collect_time) != WT_OK) {
        fprintf(stderr, "bookr-cli: --collect-time must be like 14:30\n");
        return WT_ERR_INVALID;
    }
    return WT_OK;
}

/* ------------------------------------------------------------- commands */

typedef struct {
    const char *dir;
    wt_args args;
} cmd_ctx;

static int open_db(wt_db *db, const char *dir, bool for_write)
{
    wt_db_error err;
    wt_status st = wt_db_open(db, dir, for_write, &err);
    if (st == WT_OK) {
        if (for_write) {
            char pc[32], who[WT_ACTIVITY_WHO];
            wt_computer_name(pc, sizeof pc);
            snprintf(who, sizeof who, "%s (command line)", pc[0] ? pc : "Bookr");
            wt_db_set_actor(db, who);
        }
        return 0;
    }
    if (err.file && err.line)
        fprintf(stderr, "bookr-cli: %s line %zu: %s\n", err.file, err.line, wt_status_str(st));
    else if (err.file)
        fprintf(stderr, "bookr-cli: %s: %s\n", err.file, wt_status_str(st));
    else
        fprintf(stderr, "bookr-cli: cannot open data folder %s: %s\n", dir, wt_status_str(st));
    return 1;
}

/* With automatic WebLink upload on, send the files now (the program is about
 * to end, so it can't be left to run in the background). */
static void publish_after_save(const wt_db *db)
{
    if (!db->settings.ftp_auto || !db->settings.ftp_host[0])
        return;
    char err[300];
    if (wt_weblink_publish(db, NULL, err, sizeof err) != WT_OK)
        fprintf(stderr, "bookr-cli: the change is saved, but the WebLink upload failed: %s\n", err);
}

static int save_db(wt_db *db)
{
    wt_status st = wt_db_save(db);
    if (st != WT_OK)
        return fail("saving", st);
    publish_after_save(db);
    return 0;
}

static int cmd_init(cmd_ctx *cx)
{
    wt_status st = wt_db_init_dir(cx->dir);
    if (st != WT_OK)
        return fail(cx->dir, st);
    printf("Data folder ready: %s\n", cx->dir);
    return 0;
}

static bool read_secret(const char *prompt, char *out, size_t size);
static bool setup_unlocked(const wt_db *db);

static int cmd_settings(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    const char *sub = a->npos > 0 ? a->pos[0] : "show";
    wt_db db;
    bool writing = strcmp(sub, "set") == 0;
    if (open_db(&db, cx->dir, writing))
        return 1;
    int rc = 0;
    if (strcmp(sub, "show") == 0) {
        const char *key;
        char value[WT_SETTING_VALUE_MAX];
        for (size_t i = 0; wt_settings_get(&db.settings, i, &key, value); i++)
            printf("%-16s %s\n", key, value);
    } else if (writing && !setup_unlocked(&db)) {
        rc = 1;
    } else if (writing) {
        if (a->npos != 3) {
            rc = usage_error("usage: settings set KEY VALUE");
        } else {
            wt_status st = wt_settings_set(&db.settings, a->pos[1], a->pos[2]);
            rc = st == WT_OK ? save_db(&db) : fail(a->pos[1], st);
        }
    } else {
        rc = usage_error("settings: expected show or set");
    }
    wt_db_close(&db);
    return rc;
}

static bool parse_customer_no(const char *s, uint32_t *out)
{
    char *end;
    unsigned long v = strtoul(s, &end, 10);
    if (!*s || *end || v == 0 || v > UINT32_MAX) {
        fprintf(stderr, "bookr-cli: \"%s\" is not a customer number\n", s);
        return false;
    }
    *out = (uint32_t)v;
    return true;
}

static int cmd_customer(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos == 0)
        return usage_error("customer: expected add, edit, show, find, remove or prune");
    const char *sub = a->pos[0];
    bool writing = strcmp(sub, "add") == 0 || strcmp(sub, "edit") == 0 ||
                   strcmp(sub, "remove") == 0 || strcmp(sub, "prune") == 0;
    wt_db db;
    if (open_db(&db, cx->dir, writing))
        return 1;
    int rc = 0;
    uint32_t no = 0;

    if (strcmp(sub, "add") == 0) {
        wt_customer c = {0};
        const char *n = wt_args_get(a, "number");
        if (n && !parse_customer_no(n, &c.number)) {
            rc = 2;
        } else if (apply_customer_fields(&c, a) != WT_OK) {
            rc = 2;
        } else if (wt_is_blank(c.name)) {
            rc = usage_error("customer add: --name is required");
        } else {
            wt_status st = wt_db_add_customer(&db, &c);
            if (st != WT_OK)
                rc = fail("adding customer", st);
            else if ((rc = save_db(&db)) == 0)
                printf("Added customer %u\n", (unsigned)c.number);
        }
    } else if (strcmp(sub, "edit") == 0 || strcmp(sub, "show") == 0 ||
               strcmp(sub, "remove") == 0) {
        if (a->npos != 2 || !parse_customer_no(a->pos[1], &no)) {
            rc = usage_error("expected a customer number");
        } else {
            wt_customer *c = wt_db_customer(&db, no);
            if (!c) {
                rc = fail(a->pos[1], WT_ERR_NOT_FOUND);
            } else if (strcmp(sub, "show") == 0) {
                print_customer(c);
                list_ctx lc = {&db, false};
                printf("  Tickets\n");
                for (size_t i = 0; i < db.ntickets; i++) {
                    if (db.tickets[i].customer_no == no) {
                        printf("    ");
                        print_ticket_line(&db.tickets[i], &lc);
                    }
                }
            } else if (strcmp(sub, "edit") == 0) {
                wt_customer copy = *c;
                if (apply_customer_fields(&copy, a) != WT_OK) {
                    rc = 2;
                } else {
                    wt_status st = wt_db_update_customer(&db, &copy);
                    rc = st == WT_OK ? save_db(&db) : fail("updating customer", st);
                }
            } else {
                wt_status st = wt_db_remove_customer(&db, no);
                if (st == WT_ERR_CONFLICT)
                    fprintf(stderr, "bookr-cli: customer %u still has open tickets, quotations or service contracts, or owes money on account\n", (unsigned)no), rc = 1;
                else if (st != WT_OK)
                    rc = fail("removing customer", st);
                else if ((rc = save_db(&db)) == 0)
                    printf("Removed customer %u\n", (unsigned)no);
            }
        }
    } else if (strcmp(sub, "find") == 0) {
        if (a->npos != 2)
            rc = usage_error("usage: customer find TEXT");
        else if (wt_db_find_customers(&db, a->pos[1], print_customer_line, NULL) == 0)
            printf("No matching customers.\n");
    } else if (strcmp(sub, "prune") == 0) {
        size_t n = wt_db_remove_customers_without_tickets(&db);
        if ((rc = save_db(&db)) == 0)
            printf("Removed %zu customer(s) with no tickets\n", n);
    } else {
        rc = usage_error("customer: unknown subcommand");
    }
    wt_db_close(&db);
    return rc;
}

static int ticket_new(wt_db *db, const wt_args *a)
{
    wt_ticket t;
    wt_ticket_init(&t);
    t.received = wt_date_today();
    int rc = 0;

    const char *cust = wt_args_get(a, "customer");
    const char *recv = wt_args_get(a, "received");
    const char *num = wt_args_get(a, "number");
    const char *dep = wt_args_get(a, "deposit");

    if (cust) {
        if (!parse_customer_no(cust, &t.customer_no))
            return 2;
        if (!wt_db_customer(db, t.customer_no))
            return fail(cust, WT_ERR_NOT_FOUND);
    } else if (wt_args_get(a, "name")) {
        /* new customer on the fly, as in the original "New customer" path */
        wt_customer c = {0};
        if (apply_customer_fields(&c, a) != WT_OK)
            return 2;
        wt_status st = wt_db_add_customer(db, &c);
        if (st != WT_OK)
            return fail("adding customer", st);
        t.customer_no = c.number;
        printf("Added customer %u\n", (unsigned)c.number);
    } else {
        return usage_error("ticket new: give --customer NUMBER or --name for a new customer");
    }

    if (!wt_args_get(a, "desc"))
        return usage_error("ticket new: --desc (brief description of the work) is required");
    if (recv && wt_date_parse(recv, &t.received) != WT_OK)
        return usage_error("--received must be a date like 2026-12-10");
    if (num && !WT_SET(t.number, num))
        return usage_error("--number must be up to 8 letters or digits");
    if (set_text_opt(a, "desc", t.description, sizeof t.description) ||
        set_text_opt(a, "make", t.manufacturer, sizeof t.manufacturer) ||
        set_text_opt(a, "model", t.model, sizeof t.model) ||
        set_text_opt(a, "serial", t.serial, sizeof t.serial) ||
        set_text_opt(a, "passcode", t.device_password, sizeof t.device_password) ||
        set_text_opt(a, "work", t.work_required, sizeof t.work_required) ||
        set_text_opt(a, "status", t.status, sizeof t.status) ||
        set_text_opt(a, "notes", t.notes, sizeof t.notes) ||
        set_text_opt(a, "deposit-method", t.deposit_method, sizeof t.deposit_method) ||
        apply_collect(&t, a))
        return 2;
    if (dep && !parse_amount("--deposit", dep, &t.deposit))
        return 2;
    const char *est = wt_args_get(a, "estimate");
    if (est && !parse_amount("--estimate", est, &t.estimate))
        return 2;
    if (t.deposit && !t.deposit_method[0])
        WT_SET(t.deposit_method, "Cash");
    t.priority = wt_args_has(a, "priority");

    wt_status st = wt_db_add_ticket(db, &t);
    if (st != WT_OK) {
        wt_ticket_free(&t);
        return fail("creating ticket", st);
    }
    if ((rc = save_db(db)) == 0)
        printf("Created ticket %s\n", t.number);
    return rc;
}

static int save_and_report(wt_db *db, const wt_ticket *t)
{
    int rc = save_db(db);
    if (rc == 0) {
        char m[24];
        money(wt_ticket_totals(t, db->settings.tax_rate_bp).total, m);
        printf("%s %s total now %s\n", t->number[0] == 'Q' ? "Quotation" : "Ticket",
               t->number, m);
    }
    return rc;
}

static bool parse_discount(const wt_args *a, int64_t *bp)
{
    const char *v = wt_args_get(a, "discount");
    if (!v)
        return true;
    if (wt_parse_fixed2(v, bp) != WT_OK || *bp < 0 || *bp > 10000) {
        fprintf(stderr, "bookr-cli: --discount must be a percentage from 0 to 100\n");
        return false;
    }
    return true;
}

static void print_stock_line(const wt_stock_item *s, void *ctx)
{
    (void)ctx;
    char p[24] = "flexible";
    if (s->price != WT_PRICE_FLEXIBLE)
        money(s->price, p);
    printf("%-14s  %-30s  %-14.14s  %6lld %-8.8s %10s\n", s->number, s->description,
           s->category, (long long)s->quantity, s->unit, p);
}

/* Resolve ITEM (stock number or search text) to exactly one item. */
static bool resolve_item(wt_db *db, const char *query, wt_stock_item **out)
{
    wt_status st = wt_db_resolve_stock(db, query, out);
    if (st == WT_OK)
        return true;
    if (st == WT_ERR_DUPLICATE) {
        fprintf(stderr, "bookr-cli: \"%s\" matches several stock items; use the stock number:\n",
                query);
        wt_db_find_stock(db, query, print_stock_line, NULL);
    } else {
        fprintf(stderr, "bookr-cli: no stock item matches \"%s\"\n", query);
    }
    return false;
}

static void warn_low_stock(const wt_stock_item *s)
{
    if (s->quantity < 0)
        fprintf(stderr, "warning: %s is oversold (%lld in stock)\n", s->number,
                (long long)s->quantity);
    else if (s->quantity <= s->reorder_level)
        fprintf(stderr, "note: %s is low (%lld left, reorder level %lld)\n", s->number,
                (long long)s->quantity, (long long)s->reorder_level);
}

/* A charge line on a ticket, or on a quote (q set, t = &q->t). */
static int ticket_charge(wt_db *db, wt_ticket *t, wt_quote *q, const char *kind,
                         const wt_args *a)
{
    wt_charge c = {0};
    c.taxable = !wt_args_has(a, "no-tax");
    const char *desc = wt_args_get(a, "desc");
    const char *v;

    if (strcmp(kind, "labour") == 0) {
        if (a->npos != 3)
            return usage_error("usage: ticket|quote labour NUMBER TIME [--rate R] [--desc D] [--employee E]");
        c.kind = WT_CHARGE_LABOUR_HOURLY;
        if (!parse_minutes(a->pos[2], &c.quantity))
            return 2;
        c.unit = db->settings.labour_rate;
        if ((v = wt_args_get(a, "rate")) && !parse_amount("--rate", v, &c.unit))
            return 2;
        WT_SET(c.description, desc ? desc : "Labour");
        if (set_text_opt(a, "employee", c.employee, sizeof c.employee))
            return 2;
    } else if (strcmp(kind, "flat") == 0) {
        if (a->npos != 3 || !desc)
            return usage_error("usage: ticket|quote flat NUMBER AMOUNT --desc D");
        c.kind = WT_CHARGE_LABOUR_FLAT;
        c.quantity = 1;
        if (!parse_amount("amount", a->pos[2], &c.unit))
            return 2;
        WT_SET(c.description, desc);
        /* like the original: an empty brief description takes the first
         * standard labour description */
        if (wt_is_blank(t->description))
            WT_SET(t->description, desc);
    } else if (strcmp(kind, "stock") == 0) {
        /* inventory item: description, tax and price come from stock */
        if (a->npos != 4)
            return usage_error("usage: ticket|quote stock NUMBER ITEM QTY [--price P] [--discount PCT]");
        wt_stock_item *item;
        int64_t qty, disc = 0;
        wt_cents price = -1;
        if (!resolve_item(db, a->pos[2], &item) || !parse_count("quantity", a->pos[3], &qty) ||
            !parse_discount(a, &disc))
            return 2;
        if ((v = wt_args_get(a, "price")) && !parse_amount("--price", v, &price))
            return 2;
        wt_status st = q ? wt_db_quote_stock(db, q, item->number, qty, price, disc)
                         : wt_db_charge_stock(db, t, item->number, qty, price, disc);
        if (st == WT_ERR_INVALID && price < 0 && item->price == WT_PRICE_FLEXIBLE)
            return usage_error("this item has a flexible price: give --price");
        if (st != WT_OK)
            return fail("adding stock", st);
        if (!q)
            warn_low_stock(item);
        return save_and_report(db, t);
    } else if (strcmp(kind, "part") == 0) {
        /* non-inventory part, e.g. ordered specially for this customer */
        if (a->npos != 4 || !desc)
            return usage_error("usage: ticket|quote part NUMBER QTY PRICE --desc D [--stock-no S] [--discount PCT]");
        c.kind = WT_CHARGE_STOCK;
        if (!parse_count("quantity", a->pos[2], &c.quantity) ||
            !parse_amount("price", a->pos[3], &c.unit) || !parse_discount(a, &c.discount_bp))
            return 2;
        WT_SET(c.description, desc);
        if (set_text_opt(a, "stock-no", c.stock_no, sizeof c.stock_no))
            return 2;
    } else { /* percent */
        if (a->npos != 3 || !desc)
            return usage_error("usage: ticket|quote percent NUMBER PCT --desc D [--with-stock]");
        c.kind = WT_CHARGE_PERCENT;
        c.unit = 0;
        if (!parse_amount("percentage", a->pos[2], &c.quantity) || c.quantity == 0)
            return usage_error("percentage must be above 0");
        c.percent_incl_stock = wt_args_has(a, "with-stock");
        WT_SET(c.description, desc);
    }

    wt_db_apply_contract(db, t, &c); /* a service contract's discount */
    wt_status st = wt_ticket_add_charge(t, &c);
    if (st != WT_OK)
        return fail("adding charge", st);
    return save_and_report(db, t);
}

/* Booking slip: to the receipt printer (--printer, or the receipt_printer
 * setting), to a file of printer commands (--out), or as text (--text). */
static int send_slip(const cmd_ctx *cx, const wt_settings *s, const wt_buf *b, const char *doc)
{
    const char *out = wt_args_get(&cx->args, "out");
    const char *printer = wt_args_get(&cx->args, "printer");
    if (wt_args_has(&cx->args, "text")) {
        fwrite(b->data, 1, b->len, stdout);
        return 0;
    }
    if (out) {
        FILE *fp = wt_fopen(out, "wb");
        bool ok = fp && fwrite(b->data, 1, b->len, fp) == b->len;
        if (fp && fclose(fp) != 0)
            ok = false;
        if (!ok)
            return fail(out, WT_ERR_IO);
        printf("Wrote %zu bytes of printer commands to %s\n", b->len, out);
        return 0;
    }
    if (!printer)
        printer = s->receipt_printer;
    if (!printer[0])
        return usage_error("no receipt printer: settings set receipt_printer \"NAME\", or "
                           "--printer NAME, --out FILE or --text");
    wt_status st = wt_print_raw(printer, doc, b->data, b->len);
    if (st != WT_OK)
        return fail(printer, st);
    printf("Sent %s to %s\n", doc, printer);
    return 0;
}

static int print_slip(const cmd_ctx *cx, const wt_db *db, const wt_ticket *t)
{
    wt_buf b = {0};
    wt_receipt_format fmt =
        wt_args_has(&cx->args, "text") ? WT_RECEIPT_TEXT : WT_RECEIPT_ESCPOS;
    wt_status st = wt_receipt_ticket(db, t, fmt, &b);
    char doc[40];
    snprintf(doc, sizeof doc, "Ticket %s", t->number);
    int rc = st == WT_OK ? send_slip(cx, &db->settings, &b, doc) : fail("slip", st);
    wt_buf_free(&b);
    return rc;
}

static int cmd_printer(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos != 1 || strcmp(a->pos[0], "test") != 0)
        return usage_error("usage: printer test [--printer NAME | --out FILE | --text]");
    wt_db db;
    if (open_db(&db, cx->dir, false))
        return 1;
    wt_buf b = {0};
    wt_status st = wt_receipt_test(&db.settings,
                                   wt_args_has(a, "text") ? WT_RECEIPT_TEXT : WT_RECEIPT_ESCPOS, &b);
    int rc = st == WT_OK ? send_slip(cx, &db.settings, &b, "Printer test") : fail("slip", st);
    wt_buf_free(&b);
    wt_db_close(&db);
    return rc;
}

/* Every change on a ticket, oldest first; deleted tickets have one too. */
static int print_history(const wt_db *db, const char *number)
{
    char no[WT_TICKET_NO_LEN + 1];
    if (wt_ticket_normalize_no(number, no) != WT_OK)
        return fail(number, WT_ERR_INVALID);
    wt_activity *list;
    size_t n;
    wt_status st = wt_activity_load(db->dir, no, &list, &n);
    if (st != WT_OK)
        return fail("activity.tsv", st);
    if (n == 0)
        printf("No changes recorded for ticket %s.\n", no);
    for (size_t i = 0; i < n; i++) {
        char d[11], t[6], text[1200];
        wt_date_format(list[i].date, d);
        wt_time_format(list[i].time, t);
        wt_activity_text(&list[i], &db->settings, text, sizeof text);
        printf("%s %s  %-24s %s\n", d, t, list[i].who, text);
    }
    wt_activity_free(list, n);
    return 0;
}

static int cmd_ticket(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos == 0)
        return usage_error("ticket: expected a subcommand");
    const char *sub = a->pos[0];
    bool reading = strcmp(sub, "show") == 0 || strcmp(sub, "find") == 0 ||
                   strcmp(sub, "list") == 0 || strcmp(sub, "print") == 0 ||
                   strcmp(sub, "history") == 0;
    wt_db db;
    if (open_db(&db, cx->dir, !reading))
        return 1;
    int rc = 0;

    if (strcmp(sub, "new") == 0) {
        rc = ticket_new(&db, a);
    } else if (strcmp(sub, "list") == 0) {
        list_ctx lc = {&db, !wt_args_has(a, "all")};
        for (size_t i = 0; i < db.ntickets; i++)
            print_ticket_line(&db.tickets[i], &lc);
    } else if (strcmp(sub, "find") == 0) {
        list_ctx lc = {&db, wt_args_has(a, "open")};
        if (a->npos != 2)
            rc = usage_error("usage: ticket find TEXT");
        else if (wt_db_find_tickets(&db, a->pos[1], print_ticket_line, &lc) == 0)
            printf("No matching tickets.\n");
    } else if (strcmp(sub, "history") == 0) {
        rc = a->npos == 2 ? print_history(&db, a->pos[1]) : usage_error("usage: ticket history NUMBER");
    } else {
        /* everything else acts on one ticket */
        wt_ticket *t = a->npos >= 2 ? wt_db_ticket(&db, a->pos[1]) : NULL;
        if (a->npos < 2) {
            rc = usage_error("expected a ticket number");
        } else if (!t) {
            rc = fail(a->pos[1], WT_ERR_NOT_FOUND);
        } else if (strcmp(sub, "delete") == 0) {
            char num[WT_TICKET_NO_LEN + 1];
            WT_SET(num, t->number);
            size_t back = 0;
            wt_status st;
            if (!wt_args_has(a, "yes")) {
                fprintf(stderr, "bookr-cli: this deletes ticket %s and everything on it. "
                                "Add --yes to go ahead.\n", num);
                rc = 1;
            } else if (wt_db_needs_setup(&db, WT_AREA_REMOVE) && !setup_unlocked(&db)) {
                rc = 1;
            } else if ((st = wt_db_remove_ticket(&db, num, &back)) == WT_ERR_CONFLICT) {
                fprintf(stderr, "bookr-cli: ticket %s has an account payment against it; "
                                "cancel it first (account cancel).\n", num);
                rc = 1;
            } else if (st != WT_OK) {
                rc = fail("deleting", st);
            } else if ((rc = save_db(&db)) == 0) {
                printf("Deleted ticket %s", num);
                if (back)
                    printf("; %zu stock item%s went back into stock", back, back == 1 ? "" : "s");
                printf(".\n");
            }
        } else if (strcmp(sub, "show") == 0) {
            print_ticket(&db, t);
        } else if (strcmp(sub, "print") == 0) {
            rc = print_slip(cx, &db, t);
        } else if (t->closed && strcmp(sub, "reopen") != 0) {
            fprintf(stderr, "bookr-cli: ticket %s is closed (use: ticket reopen %s)\n",
                    t->number, t->number);
            rc = 1;
        } else if (strcmp(sub, "labour") == 0 || strcmp(sub, "flat") == 0 ||
                   strcmp(sub, "stock") == 0 || strcmp(sub, "part") == 0 ||
                   strcmp(sub, "percent") == 0) {
            rc = ticket_charge(&db, t, NULL, sub, a);
        } else if (strcmp(sub, "edit") == 0) {
            wt_ticket copy;
            if (wt_ticket_copy(&copy, t) != WT_OK) {
                rc = fail("editing", WT_ERR_NOMEM);
            } else {
                if (set_text_opt(a, "desc", copy.description, sizeof copy.description) ||
                    set_text_opt(a, "make", copy.manufacturer, sizeof copy.manufacturer) ||
                    set_text_opt(a, "model", copy.model, sizeof copy.model) ||
                    set_text_opt(a, "serial", copy.serial, sizeof copy.serial) ||
                    set_text_opt(a, "passcode", copy.device_password,
                                 sizeof copy.device_password) ||
                    set_text_opt(a, "work", copy.work_required, sizeof copy.work_required) ||
                    set_text_opt(a, "status", copy.status, sizeof copy.status) ||
                    apply_collect(&copy, a) ||
                    (wt_args_get(a, "estimate") &&
                     !parse_amount("--estimate", wt_args_get(a, "estimate"), &copy.estimate))) {
                    rc = 2;
                } else if (wt_ticket_validate(&copy) != WT_OK) {
                    rc = fail("editing", WT_ERR_INVALID);
                } else {
                    if (wt_args_has(a, "priority"))
                        copy.priority = !copy.priority;
                    /* the work-complete mark follows the status */
                    char status[sizeof copy.status];
                    WT_SET(status, copy.status);
                    WT_SET(copy.status, t->status);
                    wt_ticket_set_status(&copy, status);
                    wt_ticket_free(t);
                    *t = copy;
                    copy.charges = NULL;
                    rc = save_db(&db);
                }
                wt_ticket_free(&copy);
            }
        } else if (strcmp(sub, "status") == 0) {
            if (a->npos != 3)
                rc = usage_error("usage: ticket status NUMBER \"Waiting for parts\"");
            else if (!wt_ticket_set_status(t, a->pos[2]))
                rc = usage_error("status is limited to 40 characters");
            else
                rc = save_db(&db);
        } else if (strcmp(sub, "complete") == 0 || strcmp(sub, "pending") == 0) {
            t->completed = strcmp(sub, "complete") == 0;
            if (t->completed)
                WT_SET(t->status, "Work complete");
            else if (strcmp(t->status, "Work complete") == 0 || wt_status_stopped(t->status))
                WT_SET(t->status, "In progress");
            if ((rc = save_db(&db)) == 0)
                printf("Ticket %s marked %s\n", t->number, t->completed ? "complete" : "pending");
        } else if (strcmp(sub, "note") == 0) {
            if (a->npos != 3)
                rc = usage_error("usage: ticket note NUMBER \"text\"");
            else if (wt_ticket_append_note(t, a->pos[2]) != WT_OK)
                rc = usage_error("notes are full (999 characters)");
            else
                rc = save_db(&db);
        } else if (strcmp(sub, "uncharge") == 0) {
            int64_t idx;
            if (a->npos != 3 || !parse_count("line", a->pos[2], &idx))
                rc = usage_error("usage: ticket uncharge NUMBER LINE");
            else if (wt_db_remove_charge(&db, t, (size_t)idx - 1) != WT_OK)
                rc = fail(a->pos[2], WT_ERR_NOT_FOUND);
            else
                rc = save_db(&db);
        } else if (strcmp(sub, "collected") == 0) {
            wt_ticket copy = *t; /* only scalar fields change */
            if (!wt_args_get(a, "collect"))
                copy.collect_date = wt_date_today();
            if (apply_collect(&copy, a) != WT_OK) {
                rc = 2;
            } else {
                t->collect_date = copy.collect_date;
                t->collect_time = copy.collect_time;
                t->collected = true;
                rc = save_db(&db);
            }
        } else if (strcmp(sub, "close") == 0) {
            const char *method = wt_args_get(a, "method");
            const char *disc = wt_args_get(a, "discount");
            const char *hold = wt_args_get(a, "holder");
            int64_t d = 0;
            uint32_t holder = 0;
            wt_status st;
            if (!method) {
                rc = usage_error("ticket close: --method is required (e.g. Cash, Card, \"Post to account\")");
            } else if (disc && !parse_amount("--discount", disc, &d)) {
                rc = 2;
            } else if (strlen(method) > 20) {
                rc = usage_error("--method is limited to 20 characters");
            } else if (hold && !wt_is_account_method(method)) {
                rc = usage_error("--holder only goes with --method \"Post to account\"");
            } else if (hold && !parse_customer_no(hold, &holder)) {
                rc = 2;
            } else if ((st = wt_db_close_ticket(&db, t, method, d, holder, wt_date_today())) !=
                       WT_OK) {
                rc = st == WT_ERR_INVALID && t->customer_no == WT_WALK_IN
                         ? usage_error("a walk-in sale can only be posted to an account "
                                       "holder: add --holder N")
                         : fail(hold ? hold : "closing", st);
            } else {
                if (!t->collected) {
                    /* closing implies collection now; replaces the planned
                     * "collect on" date (use "ticket collected" beforehand
                     * to record a different date) */
                    t->collected = true;
                    t->collect_date = wt_date_today();
                    t->collect_time = -1;
                }
                char m[24];
                money(wt_ticket_totals(t, db.settings.tax_rate_bp).balance, m);
                if ((rc = save_db(&db)) == 0) {
                    if (!wt_ticket_on_account(t))
                        printf("Closed ticket %s, balance paid %s by %s\n", t->number, m, method);
                    else if (holder)
                        printf("Closed ticket %s, %s posted to account holder %u\n", t->number,
                               m, (unsigned)holder);
                    else
                        printf("Closed ticket %s, %s posted to customer %u's account\n",
                               t->number, m, (unsigned)t->customer_no);
                }
            }
        } else if (strcmp(sub, "reopen") == 0) {
            if (wt_db_reopen_ticket(&db, t) != WT_OK) {
                fprintf(stderr, "bookr-cli: account payments have been taken for ticket %s; "
                                "cancel them first (account cancel ID)\n", t->number);
                rc = 1;
            } else {
                rc = save_db(&db);
            }
        } else {
            rc = usage_error("ticket: unknown subcommand");
        }
    }
    wt_db_close(&db);
    return rc;
}

static char *output_path(const cmd_ctx *cx, const char *sub, const char *name);

/* -------------------------------------------------------------- quotations */

static void print_quote_line(const wt_quote *q, void *vctx)
{
    const list_ctx *lc = vctx;
    wt_quote_state state = wt_quote_state_of(q, wt_date_today());
    if (lc->open_only && (state == WT_QUOTE_CONVERTED || state == WT_QUOTE_DECLINED))
        return;
    char date[11], m[24], st[24];
    wt_date_format(q->t.received, date);
    money(wt_ticket_totals(&q->t, lc->db->settings.tax_rate_bp).total, m);
    const wt_customer *c = wt_db_customer(lc->db, q->t.customer_no);
    if (state == WT_QUOTE_CONVERTED)
        snprintf(st, sizeof st, "-> %s", q->ticket_no);
    else
        WT_SET(st, wt_quote_state_name(state));
    printf("%s  %s  %-24.24s  %-28.28s %10s  %s\n", q->t.number, date, c ? c->name : "?",
           q->t.description, m, st);
}

static void print_quote(wt_db *db, const wt_quote *q)
{
    const wt_ticket *t = &q->t;
    const wt_customer *c = wt_db_customer(db, t->customer_no);
    char d[11];
    wt_quote_state state = wt_quote_state_of(q, wt_date_today());
    printf("Quotation %s\n", t->number);
    printf("  Customer      %u  %s\n", (unsigned)t->customer_no, c ? c->name : "(missing)");
    wt_date_format(t->received, d);
    printf("  Date          %s\n", d);
    if (wt_date_is_set(q->valid_until)) {
        wt_date_format(q->valid_until, d);
        printf("  Valid until   %s\n", d);
    }
    if (state == WT_QUOTE_CONVERTED)
        printf("  State         Converted to ticket %s\n", q->ticket_no);
    else
        printf("  State         %s\n", wt_quote_state_name(state));
    if (t->manufacturer[0] || t->model[0])
        printf("  Equipment     %s %s\n", t->manufacturer, t->model);
    if (t->serial[0])
        printf("  %-13s %s\n", db->settings.serial_label, t->serial);
    printf("  Description   %s\n", t->description);
    if (t->work_required[0])
        printf("  Work required %s\n", t->work_required);
    if (t->notes[0])
        printf("  Notes         %s\n", t->notes);
    print_charges(db, t);
}

static wt_status apply_quote_fields(wt_quote *q, const wt_args *a)
{
    const char *v = wt_args_get(a, "valid");
    if (set_text_opt(a, "desc", q->t.description, sizeof q->t.description) ||
        set_text_opt(a, "make", q->t.manufacturer, sizeof q->t.manufacturer) ||
        set_text_opt(a, "model", q->t.model, sizeof q->t.model) ||
        set_text_opt(a, "serial", q->t.serial, sizeof q->t.serial) ||
        set_text_opt(a, "work", q->t.work_required, sizeof q->t.work_required) ||
        set_text_opt(a, "notes", q->t.notes, sizeof q->t.notes))
        return WT_ERR_INVALID;
    if (v && wt_date_parse(v, &q->valid_until) != WT_OK) {
        usage_error("--valid must be a date like 2027-01-31, or \"\" for no limit");
        return WT_ERR_INVALID;
    }
    return WT_OK;
}

static int quote_new(wt_db *db, const wt_args *a)
{
    wt_quote q;
    wt_quote_init(&q);
    q.t.received = wt_date_today();
    if (db->settings.quote_days > 0)
        q.valid_until = wt_date_add_days(q.t.received, db->settings.quote_days);
    const char *cust = wt_args_get(a, "customer");
    if (!wt_args_get(a, "desc"))
        return usage_error("quote new: --desc (what the quotation is for) is required");
    if (cust) {
        if (!parse_customer_no(cust, &q.t.customer_no))
            return 2;
        if (!wt_db_customer(db, q.t.customer_no))
            return fail(cust, WT_ERR_NOT_FOUND);
    } else if (wt_args_get(a, "name")) {
        wt_customer c = {0};
        if (apply_customer_fields(&c, a) != WT_OK)
            return 2;
        wt_status st = wt_db_add_customer(db, &c);
        if (st != WT_OK)
            return fail("adding customer", st);
        q.t.customer_no = c.number;
        printf("Added customer %u\n", (unsigned)c.number);
    } else {
        return usage_error("quote new: give --customer NUMBER or --name for a new customer");
    }
    if (apply_quote_fields(&q, a) != WT_OK)
        return 2;
    wt_status st = wt_db_add_quote(db, &q);
    if (st != WT_OK) {
        wt_quote_free(&q);
        return fail("creating quotation", st);
    }
    int rc = save_db(db);
    if (rc == 0)
        printf("Created quotation %s\n", q.t.number);
    return rc;
}

static int cmd_quote(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos == 0)
        return usage_error("quote: expected a subcommand");
    const char *sub = a->pos[0];
    bool reading = strcmp(sub, "show") == 0 || strcmp(sub, "find") == 0 ||
                   strcmp(sub, "list") == 0 || strcmp(sub, "print") == 0;
    wt_db db;
    if (open_db(&db, cx->dir, !reading))
        return 1;
    int rc = 0;

    if (strcmp(sub, "new") == 0) {
        rc = quote_new(&db, a);
    } else if (strcmp(sub, "list") == 0) {
        list_ctx lc = {&db, !wt_args_has(a, "all")};
        for (size_t i = 0; i < db.nquotes; i++)
            print_quote_line(&db.quotes[i], &lc);
    } else if (strcmp(sub, "find") == 0) {
        list_ctx lc = {&db, false};
        if (a->npos != 2)
            rc = usage_error("usage: quote find TEXT");
        else if (wt_db_find_quotes(&db, a->pos[1], print_quote_line, &lc) == 0)
            printf("No matching quotations.\n");
    } else {
        wt_quote *q = a->npos >= 2 ? wt_db_quote(&db, a->pos[1]) : NULL;
        if (a->npos < 2) {
            rc = usage_error("expected a quotation number");
        } else if (!q) {
            rc = fail(a->pos[1], WT_ERR_NOT_FOUND);
        } else if (strcmp(sub, "show") == 0) {
            print_quote(&db, q);
        } else if (strcmp(sub, "print") == 0) {
            char name[48];
            snprintf(name, sizeof name, "quote-%s.html", q->t.number);
            char *path = output_path(cx, "quotes", name);
            wt_status st = path ? wt_quote_write(&db, q, path) : WT_ERR_NOMEM;
            if (st != WT_OK)
                rc = fail(path ? path : "quote", st);
            else
                printf("Wrote %s\n", path);
            free(path);
        } else if (strcmp(sub, "remove") == 0) {
            char number[WT_TICKET_NO_LEN + 1];
            WT_SET(number, q->t.number);
            wt_db_remove_quote(&db, number);
            if ((rc = save_db(&db)) == 0)
                printf("Removed quotation %s\n", number);
        } else if (q->ticket_no[0]) {
            fprintf(stderr, "bookr-cli: quotation %s was converted to ticket %s and can't be "
                            "changed\n", q->t.number, q->ticket_no);
            rc = 1;
        } else if (strcmp(sub, "labour") == 0 || strcmp(sub, "flat") == 0 ||
                   strcmp(sub, "stock") == 0 || strcmp(sub, "part") == 0 ||
                   strcmp(sub, "percent") == 0) {
            rc = ticket_charge(&db, &q->t, q, sub, a);
        } else if (strcmp(sub, "edit") == 0) {
            wt_quote copy = *q; /* the charges stay with q */
            if (apply_quote_fields(&copy, a) != WT_OK) {
                rc = 2;
            } else if (wt_quote_validate(&copy) != WT_OK) {
                rc = fail("editing", WT_ERR_INVALID);
            } else {
                *q = copy;
                rc = save_db(&db);
            }
        } else if (strcmp(sub, "uncharge") == 0) {
            int64_t idx;
            if (a->npos != 3 || !parse_count("line", a->pos[2], &idx))
                rc = usage_error("usage: quote uncharge NUMBER LINE");
            else if (wt_ticket_remove_charge(&q->t, (size_t)idx - 1) != WT_OK)
                rc = fail(a->pos[2], WT_ERR_NOT_FOUND);
            else
                rc = save_and_report(&db, &q->t);
        } else if (strcmp(sub, "decline") == 0 || strcmp(sub, "reopen") == 0) {
            q->declined = strcmp(sub, "decline") == 0;
            if ((rc = save_db(&db)) == 0)
                printf("Quotation %s marked %s\n", q->t.number, q->declined ? "declined" : "open");
        } else if (strcmp(sub, "convert") == 0) {
            char tno[WT_TICKET_NO_LEN + 1];
            wt_status st = wt_db_convert_quote(&db, q, wt_date_today(), tno);
            if (st != WT_OK) {
                rc = fail("converting", st);
            } else if ((rc = save_db(&db)) == 0) {
                printf("Quotation %s converted to ticket %s\n", q->t.number, tno);
                const wt_ticket *t = wt_db_ticket(&db, tno);
                for (size_t i = 0; t && i < t->ncharges; i++) {
                    const wt_stock_item *s = t->charges[i].inventory
                                                 ? wt_db_stock(&db, t->charges[i].stock_no)
                                                 : NULL;
                    if (s)
                        warn_low_stock(s);
                }
            }
        } else {
            rc = usage_error("quote: unknown subcommand");
        }
    }
    wt_db_close(&db);
    return rc;
}

/* ------------------------------------------------------------------ stock */

static bool parse_int_opt(const wt_args *a, const char *opt, bool allow_negative, int64_t *out)
{
    const char *v = wt_args_get(a, opt);
    if (!v)
        return true;
    char *end;
    long long n = strtoll(v, &end, 10);
    if (!*v || *end || (!allow_negative && n < 0)) {
        fprintf(stderr, "bookr-cli: --%s must be a whole number%s\n", opt,
                allow_negative ? "" : " (0 or more)");
        return false;
    }
    *out = n;
    return true;
}

static bool apply_stock_fields(wt_stock_item *s, const wt_args *a)
{
    const char *v;
    if (set_text_opt(a, "desc", s->description, sizeof s->description) ||
        set_text_opt(a, "unit", s->unit, sizeof s->unit) ||
        set_text_opt(a, "category", s->category, sizeof s->category))
        return false;
    if ((v = wt_args_get(a, "cost")) && !parse_amount("--cost", v, &s->cost))
        return false;
    if (wt_args_has(a, "flexible"))
        s->price = WT_PRICE_FLEXIBLE;
    if ((v = wt_args_get(a, "price")) && !parse_amount("--price", v, &s->price))
        return false;
    if (!parse_int_opt(a, "qty", true, &s->quantity) ||
        !parse_int_opt(a, "reorder", false, &s->reorder_level) ||
        !parse_int_opt(a, "order-qty", false, &s->order_qty))
        return false;
    if (wt_args_has(a, "no-tax"))
        s->taxable = false;
    if (wt_args_has(a, "tax"))
        s->taxable = true;
    if (wt_args_has(a, "no-web"))
        s->web = false;
    if (wt_args_has(a, "web"))
        s->web = true;
    return true;
}

static void print_stock_item(const wt_db *db, const wt_stock_item *s)
{
    char cost[24], price[32] = "flexible (set when sold)", margin[24];
    money(s->cost, cost);
    printf("Stock %s\n", s->number);
    printf("  Description  %s\n", s->description);
    if (s->category[0]) printf("  Category     %s\n", s->category);
    printf("  In stock     %lld%s%s%s\n", (long long)s->quantity, s->unit[0] ? " " : "", s->unit,
           s->quantity <= s->reorder_level ? "  (LOW)" : "");
    printf("  Reorder at   %lld\n", (long long)s->reorder_level);
    if (s->order_qty)
        printf("  Order qty    %lld\n", (long long)s->order_qty);
    printf("  Cost price   %s\n", cost);
    if (s->price != WT_PRICE_FLEXIBLE) {
        money(s->price, price);
        money(s->price - s->cost, margin);
        printf("  Sales price  %s%s  (margin %s)\n", db->settings.currency, price, margin);
    } else {
        printf("  Sales price  %s\n", price);
    }
    printf("  Taxable      %s\n", s->taxable ? "yes" : "no");
    printf("  On WebLink   %s\n", s->web ? "yes" : "no");
}

static int cmd_stock(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos == 0)
        return usage_error("stock: expected add, edit, show, find, list, low, receive or remove");
    const char *sub = a->pos[0];
    bool writing = strcmp(sub, "add") == 0 || strcmp(sub, "edit") == 0 ||
                   strcmp(sub, "receive") == 0 || strcmp(sub, "remove") == 0;
    wt_db db;
    if (open_db(&db, cx->dir, writing))
        return 1;
    int rc = 0;
    wt_stock_item *item = NULL;

    if (strcmp(sub, "add") == 0) {
        wt_stock_item s;
        wt_stock_init(&s);
        const char *num = wt_args_get(a, "number");
        if (num && !wt_stock_number_valid(num)) {
            rc = usage_error("--number must be 1-14 letters/digits without spaces");
        } else if (!wt_args_get(a, "desc")) {
            rc = usage_error("stock add: --desc is required");
        } else if (!apply_stock_fields(&s, a)) {
            rc = 2;
        } else {
            if (num)
                WT_SET(s.number, num);
            wt_status st = wt_db_add_stock(&db, &s);
            if (st != WT_OK)
                rc = fail("adding stock", st);
            else if ((rc = save_db(&db)) == 0)
                printf("Added stock item %s\n", s.number);
        }
    } else if (strcmp(sub, "list") == 0 || strcmp(sub, "low") == 0) {
        bool low = strcmp(sub, "low") == 0;
        for (size_t i = 0; i < db.nstock; i++) {
            if (!low || db.stock[i].quantity <= db.stock[i].reorder_level)
                print_stock_line(&db.stock[i], NULL);
        }
    } else if (strcmp(sub, "find") == 0) {
        if (a->npos != 2)
            rc = usage_error("usage: stock find TEXT");
        else if (wt_db_find_stock(&db, a->pos[1], print_stock_line, NULL) == 0)
            printf("No matching stock.\n");
    } else if (a->npos < 2) {
        rc = usage_error("expected a stock number or search text");
    } else if (!resolve_item(&db, a->pos[1], &item)) {
        rc = 1;
    } else if (strcmp(sub, "show") == 0) {
        print_stock_item(&db, item);
    } else if (strcmp(sub, "edit") == 0) {
        wt_stock_item copy = *item;
        if (!apply_stock_fields(&copy, a)) {
            rc = 2;
        } else {
            wt_status st = wt_db_update_stock(&db, &copy);
            rc = st == WT_OK ? save_db(&db) : fail("updating stock", st);
        }
    } else if (strcmp(sub, "receive") == 0) {
        int64_t qty;
        wt_stock_item copy = *item;
        const char *v;
        if (a->npos != 3 || !parse_count("quantity", a->pos[2], &qty)) {
            rc = usage_error("usage: stock receive ITEM QTY [--cost C] [--price P]");
        } else if (((v = wt_args_get(a, "cost")) && !parse_amount("--cost", v, &copy.cost)) ||
                   ((v = wt_args_get(a, "price")) && !parse_amount("--price", v, &copy.price))) {
            rc = 2;
        } else {
            copy.quantity += qty;
            wt_status st = wt_db_update_stock(&db, &copy);
            if (st != WT_OK)
                rc = fail("receiving stock", st);
            else if ((rc = save_db(&db)) == 0)
                printf("%s: %lld in stock\n", copy.number, (long long)copy.quantity);
        }
    } else if (strcmp(sub, "remove") == 0) {
        char num[WT_STOCK_NO_LEN + 1];
        WT_SET(num, item->number);
        wt_status st = wt_db_remove_stock(&db, num);
        if (st != WT_OK)
            rc = fail("removing stock", st);
        else if ((rc = save_db(&db)) == 0)
            printf("Removed stock item %s\n", num);
    } else {
        rc = usage_error("stock: unknown subcommand");
    }
    wt_db_close(&db);
    return rc;
}

/* Over-the-counter sale: bookr-cli sell ITEM QTY[@PRICE] ... --method M */
static int cmd_sell(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    const char *method = wt_args_get(a, "method");
    const char *disc = wt_args_get(a, "discount");
    if (a->npos == 0 || a->npos % 2 != 0)
        return usage_error("usage: sell ITEM QTY[@PRICE] [ITEM QTY...] --method M");
    if (!method)
        return usage_error("sell: --method is required (e.g. Cash, Card, \"Post to account\")");

    wt_db db;
    if (open_db(&db, cx->dir, true))
        return 1;
    int rc = 0;
    wt_ticket t;
    wt_ticket_init(&t);
    t.sale = true;
    t.received = wt_date_today();
    t.collected = true;
    t.collect_date = t.received;
    t.closed = true;
    WT_SET(t.description, "Merchandise sale");

    const char *cust = wt_args_get(a, "customer");
    if (!WT_SET(t.payment_method, method)) {
        rc = usage_error("--method is limited to 20 characters");
    } else if (disc && !parse_amount("--discount", disc, &t.discount)) {
        rc = 2;
    } else if (cust) {
        if (!parse_customer_no(cust, &t.customer_no))
            rc = 2;
        else if (!wt_db_customer(&db, t.customer_no))
            rc = fail(cust, WT_ERR_NOT_FOUND);
    } else if (wt_args_get(a, "name")) {
        wt_customer c = {0};
        wt_status st;
        if (apply_customer_fields(&c, a) != WT_OK)
            rc = 2;
        else if ((st = wt_db_add_customer(&db, &c)) != WT_OK)
            rc = fail("adding customer", st);
        else
            t.customer_no = c.number;
    } else {
        t.customer_no = WT_WALK_IN;
    }
    const char *hold = wt_args_get(a, "holder");
    if (rc == 0 && hold && !wt_is_account_method(method))
        rc = usage_error("--holder only goes with --method \"Post to account\"");
    else if (rc == 0 && hold && !parse_customer_no(hold, &t.account_holder))
        rc = 2;
    else if (rc == 0 && wt_is_account_method(method) && !hold && t.customer_no == WT_WALK_IN)
        rc = usage_error("a walk-in sale can only be posted to an account holder: add "
                         "--holder N, or --customer N");

    for (size_t i = 0; rc == 0 && i < a->npos; i += 2) {
        wt_stock_item *item;
        char qtybuf[32];
        int64_t qty;
        wt_cents price = -1;
        WT_SET(qtybuf, a->pos[i + 1]);
        char *at = strchr(qtybuf, '@');
        if (at)
            *at++ = '\0';
        if (!resolve_item(&db, a->pos[i], &item) || !parse_count("quantity", qtybuf, &qty) ||
            (at && !parse_amount("price", at, &price))) {
            rc = 2;
            break;
        }
        wt_status st = wt_db_charge_stock(&db, &t, item->number, qty, price, 0);
        if (st == WT_ERR_INVALID && price < 0 && item->price == WT_PRICE_FLEXIBLE) {
            fprintf(stderr, "bookr-cli: %s has a flexible price: write it as %s %lld@PRICE\n",
                    item->number, a->pos[i], (long long)qty);
            rc = 2;
        } else if (st != WT_OK) {
            rc = fail("adding item", st);
        } else {
            warn_low_stock(item);
        }
    }

    if (rc == 0) {
        wt_status st = wt_db_add_ticket(&db, &t);
        if (st != WT_OK) {
            rc = fail(hold ? hold : "recording sale", st);
        } else if ((rc = save_db(&db)) == 0) {
            wt_ticket *saved = wt_db_ticket(&db, t.number);
            char m[24];
            money(wt_ticket_totals(saved, db.settings.tax_rate_bp).total, m);
            if (wt_ticket_on_account(saved))
                printf("Sale %s: %s posted to account\n", t.number, m);
            else
                printf("Sale %s: %s paid by %s\n", t.number, m, method);
        }
    }
    wt_ticket_free(&t); /* no-op once the db owns the charges */
    wt_db_close(&db);   /* on failure nothing was saved, stock is untouched */
    return rc;
}

/* --------------------------------------------------------------- accounts */

static void print_holder_line(const wt_account_holder *h, void *ctx)
{
    (void)ctx;
    printf("%6u  %-30s  %s\n", (unsigned)h->number, h->name, h->phone);
}

static int cmd_holder(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos == 0)
        return usage_error("holder: expected add, edit, show, list, find or remove");
    const char *sub = a->pos[0];
    bool writing = strcmp(sub, "add") == 0 || strcmp(sub, "edit") == 0 ||
                   strcmp(sub, "remove") == 0;
    wt_db db;
    if (open_db(&db, cx->dir, writing))
        return 1;
    int rc = 0;
    uint32_t no = 0;
    if (strcmp(sub, "add") == 0) {
        wt_account_holder h = {0};
        if (apply_customer_fields(&h, a) != WT_OK) {
            rc = 2;
        } else if (wt_is_blank(h.name)) {
            rc = usage_error("holder add: --name is required");
        } else {
            wt_status st = wt_db_add_holder(&db, &h);
            if (st != WT_OK)
                rc = fail("adding account holder", st);
            else if ((rc = save_db(&db)) == 0)
                printf("Added account holder %u\n", (unsigned)h.number);
        }
    } else if (strcmp(sub, "list") == 0) {
        if (wt_db_find_holders(&db, "", print_holder_line, NULL) == 0)
            printf("No account holders.\n");
    } else if (strcmp(sub, "find") == 0) {
        if (a->npos != 2)
            rc = usage_error("usage: holder find TEXT");
        else if (wt_db_find_holders(&db, a->pos[1], print_holder_line, NULL) == 0)
            printf("No matching account holders.\n");
    } else if (strcmp(sub, "edit") == 0 || strcmp(sub, "show") == 0 ||
               strcmp(sub, "remove") == 0) {
        wt_account_holder *h;
        if (a->npos != 2 || !parse_customer_no(a->pos[1], &no)) {
            rc = usage_error("expected an account holder number");
        } else if (!(h = wt_db_holder(&db, no))) {
            rc = fail(a->pos[1], WT_ERR_NOT_FOUND);
        } else if (strcmp(sub, "show") == 0) {
            print_person("Account holder", h);
            char m[24];
            money(wt_db_account_balance(&db, (wt_account){WT_ACCOUNT_HOLDER, no}), m);
            printf("  Balance   %s\n", m);
        } else if (strcmp(sub, "edit") == 0) {
            wt_account_holder copy = *h;
            if (apply_customer_fields(&copy, a) != WT_OK) {
                rc = 2;
            } else {
                wt_status st = wt_db_update_holder(&db, &copy);
                rc = st == WT_OK ? save_db(&db) : fail("updating account holder", st);
            }
        } else {
            wt_status st = wt_db_remove_holder(&db, no);
            if (st == WT_ERR_CONFLICT) {
                fprintf(stderr, "bookr-cli: account holder %u still owes money\n", (unsigned)no);
                rc = 1;
            } else if (st != WT_OK) {
                rc = fail("removing account holder", st);
            } else if ((rc = save_db(&db)) == 0) {
                printf("Removed account holder %u\n", (unsigned)no);
            }
        }
    } else {
        rc = usage_error("holder: unknown subcommand");
    }
    wt_db_close(&db);
    return rc;
}

/* --customer N or --holder N; prints the problem and returns false. */
static bool parse_account(wt_db *db, const wt_args *a, wt_account *out)
{
    const char *c = wt_args_get(a, "customer"), *h = wt_args_get(a, "holder");
    if ((c != NULL) == (h != NULL)) {
        usage_error("give the account as --customer N or --holder N");
        return false;
    }
    out->kind = c ? WT_ACCOUNT_CUSTOMER : WT_ACCOUNT_HOLDER;
    if (!parse_customer_no(c ? c : h, &out->number))
        return false;
    if (!wt_db_account_record(db, *out)) {
        fail(c ? c : h, WT_ERR_NOT_FOUND);
        return false;
    }
    return true;
}

static void account_name(const wt_db *db, wt_account acct, char *out, size_t outsz)
{
    const wt_customer *r = wt_db_account_record(db, acct);
    snprintf(out, outsz, "%s %u, %s", acct.kind == WT_ACCOUNT_HOLDER ? "account holder" : "customer",
             (unsigned)acct.number, r ? r->name : "(removed)");
}

static void print_account(const wt_db *db, wt_account acct)
{
    char name[128], m[24];
    account_name(db, acct, name, sizeof name);
    money(wt_db_account_balance(db, acct), m);
    printf("Account of %s\n  Balance owed  %s\n", name, m);
    bool any = false;
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (!wt_ticket_on_account(t) || !wt_account_eq(wt_ticket_account(t), acct))
            continue;
        if (!any)
            printf("  Tickets on account\n    Ticket    Closed      Description                     Charged      Due\n");
        any = true;
        char d[11], ch[24], due[24];
        wt_date_format(t->closed_on, d);
        money(wt_ticket_totals(t, db->settings.tax_rate_bp).balance, ch);
        money(wt_db_ticket_due(db, t), due);
        printf("    %s  %s  %-30.30s  %9s  %9s\n", t->number, d, t->description, ch, due);
    }
    if (!any)
        printf("  No tickets on account.\n");
    any = false;
    for (size_t i = 0; i < db->npayments; i++) {
        const wt_payment *p = &db->payments[i];
        if (!wt_account_eq(p->account, acct))
            continue;
        if (!any)
            printf("  Payments\n    ID     Date        Ticket    Method                Amount\n");
        any = true;
        char d[11];
        wt_date_format(p->date, d);
        money(p->amount, m);
        printf("    %-5u  %s  %s  %-20.20s  %9s%s\n", (unsigned)p->id, d, p->ticket, p->method, m,
               p->cancelled ? "  (cancelled)" : "");
    }
}

static bool parse_month(const char *s, int *year, int *month)
{
    wt_date d;
    char buf[16];
    if (strlen(s) == 7 && snprintf(buf, sizeof buf, "%s-01", s) > 0 &&
        wt_date_parse(buf, &d) == WT_OK && wt_date_is_set(d)) {
        *year = d.year;
        *month = d.month;
        return true;
    }
    fprintf(stderr, "bookr-cli: --month: expected YYYY-MM, got \"%s\"\n", s);
    return false;
}

static int cmd_account(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos == 0)
        return usage_error("account: expected list, show, pay or cancel");
    const char *sub = a->pos[0];
    bool writing = strcmp(sub, "pay") == 0 || strcmp(sub, "cancel") == 0;
    wt_db db;
    if (open_db(&db, cx->dir, writing))
        return 1;
    int rc = 0;
    if (strcmp(sub, "list") == 0) {
        /* every account that owes something */
        size_t n = 0;
        for (int pass = 0; pass < 2; pass++) {
            size_t count = pass == 0 ? db.ncustomers : db.nholders;
            for (size_t i = 0; i < count; i++) {
                wt_account acct = pass == 0
                                      ? (wt_account){WT_ACCOUNT_CUSTOMER, db.customers[i].number}
                                      : (wt_account){WT_ACCOUNT_HOLDER, db.holders[i].number};
                wt_cents bal = wt_db_account_balance(&db, acct);
                if (bal == 0)
                    continue;
                char name[128], m[24];
                account_name(&db, acct, name, sizeof name);
                money(bal, m);
                printf("%12s  %s\n", m, name);
                n++;
            }
        }
        if (n == 0)
            printf("No account owes anything.\n");
    } else if (strcmp(sub, "show") == 0) {
        wt_account acct;
        if (!parse_account(&db, a, &acct))
            rc = 2;
        else
            print_account(&db, acct);
    } else if (strcmp(sub, "pay") == 0) {
        /* account pay TICKET [--amount A] --method M [--date YYYY-MM-DD] */
        const char *method = wt_args_get(a, "method"), *amt = wt_args_get(a, "amount");
        const char *date = wt_args_get(a, "date");
        wt_ticket *t;
        wt_payment p = {0};
        p.time = -1;
        p.date = wt_date_today();
        if (a->npos != 2 || !method) {
            rc = usage_error("usage: account pay TICKET --method M [--amount A] [--date D]");
        } else if (!(t = wt_db_ticket(&db, a->pos[1]))) {
            rc = fail(a->pos[1], WT_ERR_NOT_FOUND);
        } else if (!wt_ticket_on_account(t)) {
            fprintf(stderr, "bookr-cli: ticket %s is not on account (close it with --method "
                            "\"Post to account\")\n", t->number);
            rc = 1;
        } else if (amt && !parse_amount("--amount", amt, &p.amount)) {
            rc = 2;
        } else if (date && (wt_date_parse(date, &p.date) != WT_OK || !wt_date_is_set(p.date))) {
            rc = usage_error("--date: expected YYYY-MM-DD");
        } else if (!WT_SET(p.method, method)) {
            rc = usage_error("--method is limited to 20 characters");
        } else {
            wt_cents due = wt_db_ticket_due(&db, t);
            if (!amt)
                p.amount = due;
            p.account = wt_ticket_account(t);
            WT_SET(p.ticket, t->number);
            char m[24], d[24];
            money(due, d);
            wt_status st = wt_db_add_payment(&db, &p);
            if (st == WT_ERR_INVALID && (p.amount <= 0 || p.amount > due)) {
                fprintf(stderr, "bookr-cli: ticket %s has %s due; the amount must be between "
                                "0.01 and that\n", t->number, d);
                rc = 1;
            } else if (st == WT_ERR_INVALID) {
                rc = usage_error("--method must be how the money was paid (Cash, Card...)");
            } else if (st != WT_OK) {
                rc = fail("taking payment", st);
            } else if ((rc = save_db(&db)) == 0) {
                money(p.amount, m);
                money(wt_db_ticket_due(&db, t), d);
                printf("Payment %u: %s for ticket %s by %s; %s still due on it\n",
                       (unsigned)p.id, m, t->number, p.method, d);
            }
        }
    } else if (strcmp(sub, "cancel") == 0) {
        uint32_t id;
        if (a->npos != 2 || !parse_customer_no(a->pos[1], &id)) {
            rc = usage_error("usage: account cancel PAYMENT_ID");
        } else {
            wt_status st = wt_db_cancel_payment(&db, id);
            if (st == WT_ERR_CONFLICT) {
                fprintf(stderr, "bookr-cli: payment %u is already cancelled\n", (unsigned)id);
                rc = 1;
            } else if (st != WT_OK) {
                rc = fail(a->pos[1], st);
            } else if ((rc = save_db(&db)) == 0) {
                printf("Cancelled payment %u\n", (unsigned)id);
            }
        }
    } else {
        rc = usage_error("account: unknown subcommand");
    }
    wt_db_close(&db);
    return rc;
}

/* The output file: --out, or a file named name in the folder sub of the
 * data folder (created). malloc'd, NULL on failure (reported). */
static char *output_path(const cmd_ctx *cx, const char *sub, const char *name)
{
    const char *out = wt_args_get(&cx->args, "out");
    if (out) {
        char *copy = malloc(strlen(out) + 1);
        if (copy)
            strcpy(copy, out);
        return copy;
    }
    char *dir = wt_path_join(cx->dir, sub);
    if (!dir || wt_mkdir(dir) != WT_OK) {
        fprintf(stderr, "bookr-cli: cannot create folder %s\n", dir ? dir : sub);
        free(dir);
        return NULL;
    }
    char *path = wt_path_join(dir, name);
    free(dir);
    return path;
}

static int cmd_invoice(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos == 0)
        return usage_error("usage: invoice TICKET [TICKET...] [--out FILE.html]");
    wt_db db;
    if (open_db(&db, cx->dir, false))
        return 1;
    int rc = 0;
    char name[64], norm[WT_TICKET_NO_LEN + 1];
    if (wt_ticket_normalize_no(a->pos[0], norm) != WT_OK)
        WT_SET(norm, "ticket");
    snprintf(name, sizeof name, "invoice-%s%s.html", norm, a->npos > 1 ? "-combined" : "");
    char *path = output_path(cx, "invoices", name);
    if (!path) {
        rc = 1;
    } else {
        wt_status st = wt_invoice_write(&db, (const char *const *)a->pos, a->npos,
                                        wt_date_today(), path);
        if (st == WT_ERR_CONFLICT)
            rc = usage_error("a combined invoice needs tickets owed by the same account");
        else if (st == WT_ERR_INVALID)
            rc = usage_error("a walk-in sale has nobody to invoice");
        else if (st != WT_OK)
            rc = fail(st == WT_ERR_NOT_FOUND ? "ticket" : path, st);
        else
            printf("Wrote %s\n", path);
    }
    free(path);
    wt_db_close(&db);
    return rc;
}

static int cmd_statement(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    wt_db db;
    if (open_db(&db, cx->dir, false))
        return 1;
    int rc = 0;
    wt_account acct;
    wt_date today = wt_date_today();
    /* default: last month */
    int year = today.month == 1 ? today.year - 1 : today.year;
    int month = today.month == 1 ? 12 : today.month - 1;
    const char *mon = wt_args_get(a, "month");
    if (!parse_account(&db, a, &acct) || (mon && !parse_month(mon, &year, &month))) {
        rc = 2;
    } else {
        char name[64];
        snprintf(name, sizeof name, "statement-%c%u-%04d-%02d.html",
                 acct.kind == WT_ACCOUNT_HOLDER ? 'h' : 'c', (unsigned)acct.number, year, month);
        char *path = output_path(cx, "statements", name);
        if (!path) {
            rc = 1;
        } else {
            wt_status st = wt_statement_write(&db, acct, year, month, today, path);
            if (st != WT_OK) {
                rc = fail(path, st);
            } else {
                wt_statement_totals f = wt_statement_figures(&db, acct, year, month);
                char m[24];
                money(f.closing, m);
                printf("Wrote %s (balance owed at the end of %04d-%02d: %s)\n", path, year, month, m);
            }
            free(path);
        }
    }
    wt_db_close(&db);
    return rc;
}

static int cmd_weblink(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos >= 1 && strcmp(a->pos[0], "password") == 0) {
        wt_db db;
        if (open_db(&db, cx->dir, false))
            return 1;
        bool ok = setup_unlocked(&db);
        wt_db_close(&db);
        if (!ok)
            return 1;
        char pw[256];
        if (!read_secret("FTP password (empty to remove): ", pw, sizeof pw))
            return usage_error("no password given");
        wt_status st = wt_ftp_password_save(pw);
        bool removed = !pw[0];
        SecureZeroMemory(pw, sizeof pw);
        if (st != WT_OK)
            return fail("saving the FTP password", st);
        puts(removed ? "FTP password removed from this PC." : "FTP password saved on this PC.");
        return 0;
    }
    if (a->npos >= 1 && strcmp(a->pos[0], "upload") == 0) {
        wt_db db;
        if (open_db(&db, cx->dir, false))
            return 1;
        char err[400];
        wt_status st = wt_weblink_publish(&db, NULL, err, sizeof err);
        wt_db_close(&db);
        if (st != WT_OK) {
            fprintf(stderr, "bookr-cli: WebLink upload failed: %s\n", err[0] ? err : wt_status_str(st));
            return 1;
        }
        puts("Uploaded the WebLink files.");
        return 0;
    }
    if (a->npos < 1 || strcmp(a->pos[0], "export") != 0)
        return usage_error("usage: weblink export [OUTPUT_FOLDER] | weblink upload | weblink password");
    wt_db db;
    if (open_db(&db, cx->dir, false))
        return 1;
    char *def = a->npos >= 2 ? NULL : wt_path_join(cx->dir, "weblink");
    const char *out = a->npos >= 2 ? a->pos[1] : def;
    int rc = 0;
    if (!out) {
        rc = fail("weblink", WT_ERR_NOMEM);
    } else {
        wt_status st = wt_weblink_export(&db, out);
        if (st != WT_OK)
            rc = fail("weblink export", st);
        else
            printf("Wrote WebLink files (%zu tickets, %zu stock items) to %s\n", db.ntickets,
                   db.nstock, out);
    }
    free(def);
    wt_db_close(&db);
    return rc;
}

/* ------------------------------------------------------------ suppliers */

static void print_supplier_line(const wt_supplier *s, void *ctx)
{
    (void)ctx;
    printf("%6u  %-30s  %s\n", (unsigned)s->number, s->name, s->phone);
}

static int cmd_supplier(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos == 0)
        return usage_error("supplier: expected add, edit, show, list, find or remove");
    const char *sub = a->pos[0];
    bool writing = strcmp(sub, "add") == 0 || strcmp(sub, "edit") == 0 ||
                   strcmp(sub, "remove") == 0;
    wt_db db;
    if (open_db(&db, cx->dir, writing))
        return 1;
    int rc = 0;
    uint32_t no = 0;
    if (strcmp(sub, "add") == 0) {
        wt_supplier s = {0};
        if (apply_customer_fields(&s, a) != WT_OK) {
            rc = 2;
        } else if (wt_is_blank(s.name)) {
            rc = usage_error("supplier add: --name is required");
        } else {
            wt_status st = wt_db_add_supplier(&db, &s);
            if (st != WT_OK)
                rc = fail("adding supplier", st);
            else if ((rc = save_db(&db)) == 0)
                printf("Added supplier %u\n", (unsigned)s.number);
        }
    } else if (strcmp(sub, "list") == 0) {
        if (wt_db_find_suppliers(&db, "", print_supplier_line, NULL) == 0)
            printf("No suppliers.\n");
    } else if (strcmp(sub, "find") == 0) {
        if (a->npos != 2)
            rc = usage_error("usage: supplier find TEXT");
        else if (wt_db_find_suppliers(&db, a->pos[1], print_supplier_line, NULL) == 0)
            printf("No matching suppliers.\n");
    } else if (strcmp(sub, "edit") == 0 || strcmp(sub, "show") == 0 ||
               strcmp(sub, "remove") == 0) {
        wt_supplier *s;
        if (a->npos != 2 || !parse_customer_no(a->pos[1], &no)) {
            rc = usage_error("expected a supplier number");
        } else if (!(s = wt_db_supplier(&db, no))) {
            rc = fail(a->pos[1], WT_ERR_NOT_FOUND);
        } else if (strcmp(sub, "show") == 0) {
            print_person("Supplier", s);
        } else if (strcmp(sub, "edit") == 0) {
            wt_supplier copy = *s;
            if (apply_customer_fields(&copy, a) != WT_OK) {
                rc = 2;
            } else {
                wt_status st = wt_db_update_supplier(&db, &copy);
                rc = st == WT_OK ? save_db(&db) : fail("updating supplier", st);
            }
        } else {
            wt_status st = wt_db_remove_supplier(&db, no);
            if (st == WT_ERR_CONFLICT) {
                fprintf(stderr, "bookr-cli: supplier %u has orders; remove those first\n",
                        (unsigned)no);
                rc = 1;
            } else if (st != WT_OK) {
                rc = fail("removing supplier", st);
            } else if ((rc = save_db(&db)) == 0) {
                printf("Removed supplier %u\n", (unsigned)no);
            }
        }
    } else {
        rc = usage_error("supplier: unknown subcommand");
    }
    wt_db_close(&db);
    return rc;
}

/* --------------------------------------------------------------- orders */

static const char *supplier_name(wt_db *db, uint32_t no)
{
    const wt_supplier *s = wt_db_supplier(db, no);
    return s ? s->name : "(supplier removed)";
}

static void print_order_line(const wt_order *o, void *vctx)
{
    list_ctx *lc = vctx;
    wt_order_state st = wt_order_state_of(o);
    if (lc->open_only && st == WT_ORDER_COMPLETE)
        return;
    char date[11], total[24];
    wt_date_format(o->created, date);
    money(wt_order_total(o), total);
    printf("%s  %s  %-26.26s  %3zu item%s  %10s  %s\n", o->number, date,
           supplier_name(lc->db, o->supplier_no), o->nlines, o->nlines == 1 ? " " : "s", total,
           wt_order_state_name(st));
}

static void print_order(wt_db *db, const wt_order *o)
{
    char date[11], total[24];
    wt_date_format(o->created, date);
    printf("Order %s   %s   %s\n", o->number, date, wt_order_state_name(wt_order_state_of(o)));
    printf("  Supplier  %u %s\n", (unsigned)o->supplier_no, supplier_name(db, o->supplier_no));
    if (o->notes[0])
        printf("  Notes     %s\n", o->notes);
    printf("  #  Stock no.       Their code            Description                     "
           "Ordered  Recvd      Cost\n");
    for (size_t i = 0; i < o->nlines; i++) {
        const wt_order_line *l = &o->lines[i];
        char cost[24];
        money(l->cost, cost);
        printf("  %zu  %-14s  %-20s  %-30s  %7lld  %5lld  %8s\n", i + 1, l->stock_no,
               l->supplier_code, l->description, (long long)l->qty, (long long)l->received,
               cost);
    }
    money(wt_order_total(o), total);
    printf("  Total %s\n", total);
}

/* --price P, --markup PCT, or neither (keep the price). */
static bool parse_price_rule(const wt_args *a, wt_price_rule *out)
{
    const char *p = wt_args_get(a, "price"), *m = wt_args_get(a, "markup");
    *out = (wt_price_rule){WT_PRICE_KEEP, 0};
    if (p && m) {
        usage_error("give --price or --markup, not both");
        return false;
    }
    if (p) {
        out->kind = WT_PRICE_SET;
        return parse_amount("--price", p, &out->value);
    }
    if (m) {
        out->kind = WT_PRICE_MARKUP;
        return parse_amount("--markup", m, &out->value); /* 40 -> 4000 bp */
    }
    return true;
}

/* LINE: 1-based line number, or the stock number on the order. */
static bool order_line_index(const wt_order *o, const char *s, size_t *out)
{
    for (size_t i = 0; i < o->nlines; i++) {
        if (strcmp(o->lines[i].stock_no, s) == 0) {
            *out = i;
            return true;
        }
    }
    char *end;
    unsigned long n = strtoul(s, &end, 10);
    if (*s && !*end && n >= 1 && n <= o->nlines) {
        *out = n - 1;
        return true;
    }
    fprintf(stderr, "bookr-cli: order %s has no line %s\n", o->number, s);
    return false;
}

static int order_subcommand(cmd_ctx *cx, wt_db *db, wt_order *o)
{
    const wt_args *a = &cx->args;
    const char *sub = a->pos[0];
    wt_date today = wt_date_today();
    const char *v;
    if (strcmp(sub, "show") == 0) {
        print_order(db, o);
        return 0;
    }
    if (strcmp(sub, "print") == 0) {
        char name[48];
        snprintf(name, sizeof name, "order-%s.html", o->number);
        char *path = output_path(cx, "orders", name);
        if (!path)
            return 1;
        wt_status st = wt_order_write(db, o, path);
        int rc = st == WT_OK ? (printf("Wrote %s\n", path), 0) : fail(path, st);
        free(path);
        return rc;
    }
    if (strcmp(sub, "remove") == 0) {
        char num[WT_ORDER_NO_LEN + 1];
        WT_SET(num, o->number);
        wt_status st = wt_db_remove_order(db, num);
        if (st == WT_ERR_CONFLICT) {
            fprintf(stderr, "bookr-cli: items on order %s have been received\n", num);
            return 1;
        }
        if (st != WT_OK)
            return fail("removing order", st);
        int rc = save_db(db);
        if (rc == 0)
            printf("Removed order %s\n", num);
        return rc;
    }
    if (strcmp(sub, "notes") == 0) {
        if (a->npos != 3)
            return usage_error("usage: order notes NUMBER TEXT");
        if (!WT_SET(o->notes, a->pos[2]))
            return usage_error("the notes are too long");
        return save_db(db);
    }
    if (strcmp(sub, "add") == 0) {
        if (a->npos < 3 || a->npos > 4)
            return usage_error("usage: order add NUMBER ITEM [QTY] [--cost C] [--code CODE]");
        wt_stock_item *s;
        if (!resolve_item(db, a->pos[2], &s))
            return 1;
        int64_t qty = 0;
        wt_cents cost = -1;
        if ((a->npos == 4 && !parse_count("QTY", a->pos[3], &qty)) ||
            ((v = wt_args_get(a, "cost")) && !parse_amount("--cost", v, &cost)))
            return 2;
        wt_status st = wt_db_order_add_item(db, o, s->number, qty, cost,
                                            wt_args_get(a, "code"));
        if (st == WT_ERR_DUPLICATE) {
            fprintf(stderr, "bookr-cli: %s is already on order %s; use order set\n",
                    s->number, o->number);
            return 1;
        }
        if (st != WT_OK)
            return fail("adding the item", st);
        int rc = save_db(db);
        if (rc == 0) {
            const wt_order_line *l = &o->lines[o->nlines - 1];
            char cost_s[24];
            money(l->cost, cost_s);
            printf("Order %s line %zu: %lld x %s (their code %s) at %s\n", o->number, o->nlines,
                   (long long)l->qty, l->description, l->supplier_code, cost_s);
        }
        return rc;
    }
    if (strcmp(sub, "set") == 0 || strcmp(sub, "unline") == 0 ||
        strcmp(sub, "receive") == 0) {
        size_t i;
        if (a->npos < 3)
            return usage_error("expected an order line (number or stock number)");
        if (!order_line_index(o, a->pos[2], &i))
            return 2;
        wt_order_line *l = &o->lines[i];
        wt_status st;
        if (strcmp(sub, "set") == 0) {
            int64_t qty = l->qty;
            wt_cents cost = l->cost;
            if (!parse_int_opt(a, "qty", false, &qty) ||
                ((v = wt_args_get(a, "cost")) && !parse_amount("--cost", v, &cost)))
                return 2;
            st = wt_db_order_set_line(db, o, i, qty, cost, wt_args_get(a, "code"));
            if (st == WT_ERR_INVALID) {
                fprintf(stderr, "bookr-cli: quantity must be at least %lld (already "
                        "received) and at least 1\n", (long long)(l->received ? l->received : 1));
                return 1;
            }
        } else if (strcmp(sub, "unline") == 0) {
            st = wt_db_order_remove_line(db, o, i);
            if (st == WT_ERR_CONFLICT) {
                fprintf(stderr, "bookr-cli: some of that line has been received\n");
                return 1;
            }
        } else {
            int64_t qty = 0;
            wt_cents cost = -1;
            wt_price_rule rule;
            if ((a->npos == 4 && !parse_count("QTY", a->pos[3], &qty)) ||
                ((v = wt_args_get(a, "cost")) && !parse_amount("--cost", v, &cost)) ||
                !parse_price_rule(a, &rule))
                return 2;
            st = wt_db_order_receive(db, o, i, qty, cost, rule, today);
            if (st == WT_ERR_INVALID) {
                fprintf(stderr, "bookr-cli: only %lld of that line are outstanding\n",
                        (long long)(l->qty - l->received));
                return 1;
            }
            if (st == WT_ERR_NOT_FOUND) {
                fprintf(stderr, "bookr-cli: stock item %s has been removed\n", l->stock_no);
                return 1;
            }
        }
        if (st != WT_OK)
            return fail("changing the order", st);
        int rc = save_db(db);
        if (rc == 0 && strcmp(sub, "receive") == 0) {
            const wt_stock_item *s = wt_db_stock(db, l->stock_no);
            printf("Received %s: %lld of %lld; %lld now in stock\n", l->description,
                   (long long)l->received, (long long)l->qty,
                   (long long)(s ? s->quantity : 0));
        }
        return rc;
    }
    if (strcmp(sub, "receive-all") == 0) {
        wt_price_rule rule;
        if (!parse_price_rule(a, &rule))
            return 2;
        if (rule.kind == WT_PRICE_SET)
            return usage_error("receive-all takes --markup, not --price");
        size_t n = 0;
        wt_status st = wt_db_order_receive_all(db, o, rule, today, &n);
        if (st != WT_OK)
            return fail("receiving", st);
        int rc = save_db(db);
        if (rc == 0)
            printf("Received %zu line%s on order %s (%s)\n", n, n == 1 ? "" : "s", o->number,
                   wt_order_state_name(wt_order_state_of(o)));
        return rc;
    }
    return usage_error("order: unknown subcommand");
}

static int cmd_order(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos == 0)
        return usage_error("order: expected a subcommand");
    const char *sub = a->pos[0];
    bool reading = strcmp(sub, "show") == 0 || strcmp(sub, "find") == 0 ||
                   strcmp(sub, "list") == 0 || strcmp(sub, "print") == 0;
    wt_db db;
    if (open_db(&db, cx->dir, !reading))
        return 1;
    int rc = 0;
    if (strcmp(sub, "new") == 0) {
        uint32_t sup;
        const char *v = wt_args_get(a, "supplier");
        if (!v || !parse_customer_no(v, &sup)) {
            rc = usage_error("usage: order new --supplier N [--notes TEXT]");
        } else {
            wt_order o;
            wt_order_init(&o);
            o.supplier_no = sup;
            if (set_text_opt(a, "notes", o.notes, sizeof o.notes) != WT_OK) {
                rc = 2;
            } else {
                wt_status st = wt_db_add_order(&db, &o);
                if (st != WT_OK)
                    rc = fail(st == WT_ERR_NOT_FOUND ? "supplier" : "creating the order", st);
                else if ((rc = save_db(&db)) == 0)
                    printf("Created order %s to %s\n", o.number, supplier_name(&db, sup));
            }
            wt_order_free(&o);
        }
    } else if (strcmp(sub, "list") == 0) {
        list_ctx lc = {&db, !wt_args_has(a, "all")};
        uint32_t sup = 0;
        const char *v = wt_args_get(a, "supplier");
        if (v && !parse_customer_no(v, &sup))
            rc = usage_error("--supplier needs a supplier number");
        for (size_t i = 0; rc == 0 && i < db.norders; i++)
            if (!sup || db.orders[i].supplier_no == sup)
                print_order_line(&db.orders[i], &lc);
    } else if (strcmp(sub, "find") == 0) {
        list_ctx lc = {&db, false};
        if (a->npos != 2)
            rc = usage_error("usage: order find TEXT");
        else if (wt_db_find_orders(&db, a->pos[1], print_order_line, &lc) == 0)
            printf("No matching orders.\n");
    } else {
        wt_order *o = a->npos >= 2 ? wt_db_order(&db, a->pos[1]) : NULL;
        if (a->npos < 2)
            rc = usage_error("expected an order number");
        else if (!o)
            rc = fail(a->pos[1], WT_ERR_NOT_FOUND);
        else
            rc = order_subcommand(cx, &db, o);
    }
    wt_db_close(&db);
    return rc;
}

/* ------------------------------------------------------------- scheduler */

/* An employee by number or name. */
static wt_employee *find_employee_arg(wt_db *db, const char *s)
{
    if (wt_all_digits(s) && strlen(s) < 10)
        return wt_db_employee(db, (uint32_t)strtoul(s, NULL, 10));
    const wt_employee *e = wt_db_employee_named(db, s);
    return e ? wt_db_employee(db, e->number) : NULL;
}

static bool employee_opt(wt_db *db, const wt_args *a, bool required, uint32_t *out)
{
    const char *v = wt_args_get(a, "employee");
    if (!v) {
        if (required)
            usage_error("--employee is required (number or name)");
        *out = 0;
        return !required;
    }
    const wt_employee *e = find_employee_arg(db, v);
    if (!e) {
        fprintf(stderr, "bookr-cli: no employee \"%s\"\n", v);
        return false;
    }
    *out = e->number;
    return true;
}

static bool date_opt(const wt_args *a, const char *opt, wt_date dflt, wt_date *out)
{
    const char *v = wt_args_get(a, opt);
    if (!v) {
        *out = dflt;
        return true;
    }
    if (strcmp(v, "today") == 0) {
        *out = wt_date_today();
        return true;
    }
    if (wt_date_parse(v, out) != WT_OK || !wt_date_valid(*out)) {
        fprintf(stderr, "bookr-cli: --%s: \"%s\" is not a date (YYYY-MM-DD)\n", opt, v);
        return false;
    }
    return true;
}

static bool time_opt(const wt_args *a, const char *opt, bool required, int *out)
{
    const char *v = wt_args_get(a, opt);
    if (!v) {
        if (required) {
            fprintf(stderr, "bookr-cli: --%s is required (HH:MM)\n", opt);
            return false;
        }
        return true;
    }
    int m;
    if (strcmp(v, "24:00") == 0) {
        *out = WT_DAY_MINUTES;
        return true;
    }
    if (wt_time_parse(v, &m) != WT_OK || m < 0) {
        fprintf(stderr, "bookr-cli: --%s: \"%s\" is not a time (HH:MM)\n", opt, v);
        return false;
    }
    *out = m;
    return true;
}

static void hhmm(int m, char out[6])
{
    if (m >= WT_DAY_MINUTES)
        memcpy(out, "24:00", 6);
    else
        wt_time_format(m, out);
}

static const char *employee_name(const wt_db *db, uint32_t n)
{
    if (n == 0)
        return "everyone";
    for (size_t i = 0; i < db->nemployees; i++)
        if (db->employees[i].number == n)
            return db->employees[i].name;
    return "?";
}

static bool apply_employee_fields(wt_employee *e, const wt_args *a)
{
    const char *v;
    if (set_text_opt(a, "name", e->name, sizeof e->name))
        return false;
    if ((v = wt_args_get(a, "commission")) && !parse_amount("--commission", v, &e->commission_bp))
        return false;
    if ((v = wt_args_get(a, "off")) && wt_days_parse(v, &e->off_days) != WT_OK) {
        fprintf(stderr, "bookr-cli: --off: days such as Sat,Sun (or \"\" for none)\n");
        return false;
    }
    return true;
}

static int cmd_employee(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos == 0)
        return usage_error("employee: expected add, edit, list or remove");
    const char *sub = a->pos[0];
    bool writing = strcmp(sub, "list") != 0;
    wt_db db;
    if (open_db(&db, cx->dir, writing))
        return 1;
    int rc = 0;
    if (strcmp(sub, "add") == 0) {
        wt_employee e = {0};
        if (!apply_employee_fields(&e, a)) {
            rc = 2;
        } else if (!e.name[0]) {
            rc = usage_error("employee add: --name is required");
        } else {
            wt_status st = wt_db_add_employee(&db, &e);
            if (st == WT_ERR_DUPLICATE)
                rc = usage_error("there is already an employee of that name");
            else if (st != WT_OK)
                rc = fail("adding employee", st);
            else if ((rc = save_db(&db)) == 0)
                printf("Added employee %u, %s\n", (unsigned)e.number, e.name);
        }
    } else if (strcmp(sub, "list") == 0) {
        if (!db.nemployees)
            printf("No employees.\n");
        for (size_t i = 0; i < db.nemployees; i++) {
            const wt_employee *e = &db.employees[i];
            char com[24], days[28];
            wt_format_fixed2(e->commission_bp, com);
            wt_days_format(e->off_days, days);
            printf("%3u  %-30s  commission %6s%%  %s%s\n", (unsigned)e->number, e->name, com,
                   days[0] ? "off " : "", days);
        }
    } else if (strcmp(sub, "edit") == 0 || strcmp(sub, "remove") == 0) {
        wt_employee *e = a->npos == 2 ? find_employee_arg(&db, a->pos[1]) : NULL;
        if (a->npos != 2) {
            rc = usage_error("expected an employee number or name");
        } else if (!e) {
            rc = fail(a->pos[1], WT_ERR_NOT_FOUND);
        } else if (strcmp(sub, "edit") == 0) {
            wt_employee copy = *e;
            if (!apply_employee_fields(&copy, a)) {
                rc = 2;
            } else {
                wt_status st = wt_db_update_employee(&db, &copy);
                rc = st == WT_OK ? save_db(&db) : fail("updating employee", st);
            }
        } else {
            uint32_t no = e->number;
            wt_status st = wt_db_remove_employee(&db, no);
            if (st == WT_ERR_CONFLICT) {
                if (wt_db_employee_has_clocks(&db, no))
                    fprintf(stderr, "bookr-cli: employee %u has time clock entries\n",
                            (unsigned)no);
                else
                    fprintf(stderr,
                            "bookr-cli: work is booked for employee %u; remove it first\n",
                            (unsigned)no);
                rc = 1;
            } else if (st != WT_OK) {
                rc = fail("removing employee", st);
            } else if ((rc = save_db(&db)) == 0) {
                printf("Removed employee %u\n", (unsigned)no);
            }
        }
    } else {
        rc = usage_error("employee: expected add, edit, list or remove");
    }
    wt_db_close(&db);
    return rc;
}

static int cmd_holiday(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos == 0)
        return usage_error("holiday: expected add, list or remove");
    const char *sub = a->pos[0];
    wt_db db;
    if (open_db(&db, cx->dir, strcmp(sub, "list") != 0))
        return 1;
    int rc = 0;
    if (strcmp(sub, "add") == 0) {
        wt_holiday h = {0};
        if (!wt_args_get(a, "from")) {
            rc = usage_error("usage: holiday add --from DATE [--to DATE] [--employee E] [--note T]");
        } else if (!date_opt(a, "from", h.from, &h.from) || !date_opt(a, "to", h.from, &h.to) ||
                   !employee_opt(&db, a, false, &h.employee) ||
                   set_text_opt(a, "note", h.note, sizeof h.note)) {
            rc = 2;
        } else {
            wt_status st = wt_db_add_holiday(&db, &h);
            if (st == WT_ERR_INVALID)
                rc = usage_error("the holiday ends before it starts");
            else if (st != WT_OK)
                rc = fail("adding holiday", st);
            else if ((rc = save_db(&db)) == 0)
                printf("Added holiday %u for %s\n", (unsigned)h.number,
                       employee_name(&db, h.employee));
        }
    } else if (strcmp(sub, "list") == 0) {
        if (!db.nholidays)
            printf("No holidays.\n");
        for (size_t i = 0; i < db.nholidays; i++) {
            const wt_holiday *h = &db.holidays[i];
            char from[11], to[11];
            wt_date_format(h->from, from);
            wt_date_format(h->to, to);
            printf("%3u  %s to %s  %-20s  %s\n", (unsigned)h->number, from, to,
                   employee_name(&db, h->employee), h->note);
        }
    } else if (strcmp(sub, "remove") == 0) {
        uint32_t no;
        if (a->npos != 2 || !parse_customer_no(a->pos[1], &no))
            rc = usage_error("usage: holiday remove NUMBER");
        else if (wt_db_remove_holiday(&db, no) != WT_OK)
            rc = fail(a->pos[1], WT_ERR_NOT_FOUND);
        else
            rc = save_db(&db);
    } else {
        rc = usage_error("holiday: expected add, list or remove");
    }
    wt_db_close(&db);
    return rc;
}

static int cmd_break(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos == 0)
        return usage_error("break: expected add, list or remove");
    const char *sub = a->pos[0];
    wt_db db;
    if (open_db(&db, cx->dir, strcmp(sub, "list") != 0))
        return 1;
    int rc = 0;
    if (strcmp(sub, "add") == 0) {
        wt_break b = {0};
        if (!time_opt(a, "start", true, &b.start) || !time_opt(a, "end", true, &b.end) ||
            !date_opt(a, "date", b.date, &b.date) || !employee_opt(&db, a, false, &b.employee) ||
            set_text_opt(a, "desc", b.description, sizeof b.description)) {
            rc = 2;
        } else {
            wt_status st = wt_db_add_break(&db, &b);
            if (st == WT_ERR_INVALID)
                rc = usage_error("the break ends before it starts");
            else if (st != WT_OK)
                rc = fail("adding break", st);
            else if ((rc = save_db(&db)) == 0)
                printf("Added break %u\n", (unsigned)b.number);
        }
    } else if (strcmp(sub, "list") == 0) {
        if (!db.nbreaks)
            printf("No scheduled breaks.\n");
        for (size_t i = 0; i < db.nbreaks; i++) {
            const wt_break *b = &db.breaks[i];
            char day[11] = "every day", s[6], e[6];
            if (wt_date_is_set(b->date))
                wt_date_format(b->date, day);
            hhmm(b->start, s);
            hhmm(b->end, e);
            printf("%3u  %-10s  %s-%s  %-20s  %s\n", (unsigned)b->number, day, s, e,
                   employee_name(&db, b->employee), b->description);
        }
    } else if (strcmp(sub, "remove") == 0) {
        uint32_t no;
        if (a->npos != 2 || !parse_customer_no(a->pos[1], &no))
            rc = usage_error("usage: break remove NUMBER");
        else if (wt_db_remove_break(&db, no) != WT_OK)
            rc = fail(a->pos[1], WT_ERR_NOT_FOUND);
        else
            rc = save_db(&db);
    } else {
        rc = usage_error("break: expected add, list or remove");
    }
    wt_db_close(&db);
    return rc;
}

static void print_period(const wt_db *db, const wt_period *p, bool with_date)
{
    char s[6], e[6], date[11];
    hhmm(p->start, s);
    hhmm(p->end, e);
    wt_date_format(p->date, date);
    const wt_ticket *t = NULL;
    for (size_t i = 0; p->ticket_no[0] && i < db->ntickets; i++)
        if (strcmp(db->tickets[i].number, p->ticket_no) == 0)
            t = &db->tickets[i];
    printf("%4u  %s%s%s-%s  %-12s  %-9s %s%s%s\n", (unsigned)p->number, with_date ? date : "",
           with_date ? "  " : "", s, e, employee_name(db, p->employee),
           p->ticket_no[0] ? p->ticket_no : "-", t ? t->description : "",
           t && p->notes[0] ? " - " : "", p->notes);
}

static int period_cmp(const void *x, const void *y)
{
    const wt_period *a = x, *b = y;
    int d = wt_date_compare(a->date, b->date);
    if (d)
        return d;
    if (a->employee != b->employee)
        return a->employee < b->employee ? -1 : 1;
    return (a->start > b->start) - (a->start < b->start);
}

/* Periods matching a filter, sorted, printed. */
static void print_periods(const wt_db *db, wt_date from, wt_date to, uint32_t employee)
{
    wt_period *list = calloc(db->nperiods + 1, sizeof *list);
    size_t n = 0;
    for (size_t i = 0; list && i < db->nperiods; i++) {
        const wt_period *p = &db->periods[i];
        if (wt_date_compare(p->date, from) >= 0 && wt_date_compare(p->date, to) <= 0 &&
            (!employee || p->employee == employee))
            list[n++] = *p;
    }
    if (list)
        qsort(list, n, sizeof *list, period_cmp);
    if (!n)
        printf("No work booked.\n");
    for (size_t i = 0; i < n; i++)
        print_period(db, &list[i], wt_date_compare(from, to) != 0);
    free(list);
}

static void report_unavailable(const wt_db *db, const wt_period *p, uint32_t skip)
{
    char why[160];
    if (wt_db_unavailable(db, p->employee, p->date, p->start, p->end, skip, why))
        fprintf(stderr, "bookr-cli: %s\n", why);
    else
        fprintf(stderr, "bookr-cli: that time is not available\n");
}

static int cmd_schedule(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    const char *sub = a->npos ? a->pos[0] : "show";
    bool writing = strcmp(sub, "add") == 0 || strcmp(sub, "move") == 0 ||
                   strcmp(sub, "remove") == 0 || strcmp(sub, "labour") == 0;
    wt_db db;
    if (open_db(&db, cx->dir, writing))
        return 1;
    int rc = 0;
    wt_date today = wt_date_today();
    if (strcmp(sub, "show") == 0) {
        wt_date d;
        uint32_t emp;
        if (!date_opt(a, "date", today, &d) || !employee_opt(&db, a, false, &emp)) {
            rc = 2;
        } else {
            char ds[11];
            wt_date_format(d, ds);
            printf("%s %s\n", wt_weekday_name(wt_date_weekday(d)), ds);
            print_periods(&db, d, d, emp);
        }
    } else if (strcmp(sub, "week") == 0) {
        wt_date d;
        uint32_t emp;
        if (!date_opt(a, "date", today, &d) || !employee_opt(&db, a, false, &emp)) {
            rc = 2;
        } else {
            wt_date mon = wt_date_add_days(d, -wt_date_weekday(d));
            print_periods(&db, mon, wt_date_add_days(mon, 6), emp);
        }
    } else if (strcmp(sub, "add") == 0) {
        wt_period p = {0};
        if (!employee_opt(&db, a, true, &p.employee) || !date_opt(a, "date", today, &p.date) ||
            !time_opt(a, "start", true, &p.start) || !time_opt(a, "end", true, &p.end) ||
            set_text_opt(a, "ticket", p.ticket_no, sizeof p.ticket_no) ||
            set_text_opt(a, "notes", p.notes, sizeof p.notes)) {
            rc = 2;
        } else {
            wt_status st = wt_db_add_period(&db, &p);
            if (st == WT_ERR_CONFLICT) {
                report_unavailable(&db, &p, 0);
                rc = 1;
            } else if (st == WT_ERR_INVALID) {
                rc = usage_error("the work ends before it starts");
            } else if (st != WT_OK) {
                rc = fail(p.ticket_no[0] ? p.ticket_no : "booking work", st);
            } else if (wt_args_has(a, "labour") &&
                       (st = wt_db_period_to_labour(&db, p.number)) != WT_OK) {
                rc = fail("adding the labour to the ticket", st);
            } else if ((rc = save_db(&db)) == 0) {
                printf("Booked %u: ", (unsigned)p.number);
                print_period(&db, &p, true);
            }
        }
    } else if (strcmp(sub, "move") == 0 || strcmp(sub, "remove") == 0 ||
               strcmp(sub, "labour") == 0) {
        uint32_t no;
        wt_period *cur;
        if (a->npos != 2 || !parse_customer_no(a->pos[1], &no)) {
            rc = usage_error("expected the number of the booked work (schedule show lists them)");
        } else if (!(cur = wt_db_period(&db, no))) {
            rc = fail(a->pos[1], WT_ERR_NOT_FOUND);
        } else if (strcmp(sub, "remove") == 0) {
            wt_db_remove_period(&db, no);
            rc = save_db(&db);
        } else if (strcmp(sub, "labour") == 0) {
            wt_status st = wt_db_period_to_labour(&db, no);
            rc = st == WT_OK ? save_db(&db) : fail("adding the labour to the ticket", st);
        } else {
            wt_period p = *cur;
            if (!employee_opt(&db, a, false, &p.employee) ||
                !date_opt(a, "date", p.date, &p.date) || !time_opt(a, "start", false, &p.start) ||
                !time_opt(a, "end", false, &p.end) ||
                set_text_opt(a, "notes", p.notes, sizeof p.notes)) {
                rc = 2;
            } else {
                if (!p.employee)
                    p.employee = cur->employee;
                wt_status st = wt_db_update_period(&db, &p);
                if (st == WT_ERR_CONFLICT) {
                    report_unavailable(&db, &p, no);
                    rc = 1;
                } else {
                    rc = st == WT_OK ? save_db(&db) : fail("moving the work", st);
                }
            }
        }
    } else if (strcmp(sub, "worksheet") == 0) {
        wt_date d;
        uint32_t emp;
        if (!employee_opt(&db, a, true, &emp) || !date_opt(a, "date", today, &d)) {
            rc = 2;
        } else {
            const char *out = wt_args_get(a, "out");
            char name[64], ds[11];
            wt_date_format(d, ds);
            snprintf(name, sizeof name, "worksheet-%u-%s.html", (unsigned)emp, ds);
            char *path = out ? NULL : wt_path_join(db.dir, "worksheets");
            if (path)
                wt_mkdir(path);
            char *file = out ? NULL : (path ? wt_path_join(path, name) : NULL);
            wt_status st = wt_worksheet_write(&db, emp, d, wt_args_has(a, "details"),
                                              out ? out : file);
            if (st != WT_OK)
                rc = fail("writing the worksheet", st);
            else
                printf("Worksheet written to %s\n", out ? out : file);
            free(file);
            free(path);
        }
    } else {
        rc = usage_error("schedule: expected show, week, add, move, remove, labour or worksheet");
    }
    wt_db_close(&db);
    return rc;
}

/* ---------------------------------------------------------- service contracts */

static bool pct_opt(const wt_args *a, const char *opt, int64_t *bp)
{
    const char *v = wt_args_get(a, opt);
    if (!v)
        return true;
    if (wt_parse_fixed2(v, bp) != WT_OK || *bp < 0 || *bp > 10000) {
        fprintf(stderr, "bookr-cli: --%s must be a percentage from 0 to 100\n", opt);
        return false;
    }
    return true;
}

static bool apply_contract_fields(wt_db *db, wt_contract *c, const wt_args *a)
{
    const char *v;
    if ((v = wt_args_get(a, "customer"))) {
        if (!parse_customer_no(v, &c->customer_no))
            return false;
        if (!wt_db_customer(db, c->customer_no)) {
            fprintf(stderr, "bookr-cli: no customer %s\n", v);
            return false;
        }
    }
    if (set_text_opt(a, "desc", c->description, sizeof c->description) ||
        set_text_opt(a, "notes", c->notes, sizeof c->notes) ||
        !date_opt(a, "start", c->start, &c->start) || !date_opt(a, "end", c->end, &c->end) ||
        !pct_opt(a, "labour-discount", &c->labour_bp) ||
        !pct_opt(a, "parts-discount", &c->parts_bp))
        return false;
    if ((v = wt_args_get(a, "fee")) && !parse_amount("--fee", v, &c->fee))
        return false;
    return true;
}

static void print_contract_line(const wt_db *db, const wt_contract *c)
{
    const wt_customer *cu = NULL;
    for (size_t i = 0; i < db->ncustomers; i++)
        if (db->customers[i].number == c->customer_no)
            cu = &db->customers[i];
    char s[11], e[11], due[24];
    wt_date_format(c->start, s);
    wt_date_format(c->end, e);
    money(wt_db_contract_due(db, c), due);
    printf("%s  %-22.22s  %-28.28s  %s to %s  due %9s  %s\n", c->number, cu ? cu->name : "?",
           c->description, s, e, due,
           wt_contract_state_name(wt_contract_state_on(c, wt_date_today())));
}

static void print_contract(const wt_db *db, const wt_contract *c)
{
    print_contract_line(db, c);
    char lab[24], parts[24], fee[24], paid[24], cost[24];
    wt_format_fixed2(c->labour_bp, lab);
    wt_format_fixed2(c->parts_bp, parts);
    money(c->fee, fee);
    money(wt_db_contract_paid(db, c), paid);
    money(wt_db_contract_cost(db, c), cost);
    printf("  discounts: labour %s%%, parts %s%%\n  fee %s, paid %s, discount given %s\n", lab,
           parts, fee, paid, cost);
    if (c->cancelled) {
        char d[11];
        wt_date_format(c->cancelled_on, d);
        printf("  cancelled from %s\n", d);
    }
    if (c->notes[0])
        printf("  notes: %s\n", c->notes);
    for (size_t i = 0; i < db->ncontract_payments; i++) {
        const wt_contract_payment *p = &db->contract_payments[i];
        if (strcmp(p->contract, c->number) != 0)
            continue;
        char d[11], m[24];
        wt_date_format(p->date, d);
        money(p->amount, m);
        printf("  payment %u  %s  %9s  %s%s\n", (unsigned)p->id, d, m, p->method,
               p->cancelled ? "  (cancelled)" : "");
    }
}

/* ---------------------------------------------------------------- lay-bys */

static void print_layby_line(const wt_db *db, const wt_layby *l)
{
    const wt_customer *c = wt_db_customer((wt_db *)db, l->customer_no);
    char price[24], due[24], d[11];
    money(l->price, price);
    money(wt_db_layby_due(db, l), due);
    wt_date_format(l->created, d);
    printf("%s  %s  %-9s  %-22.22s  %-26.26s  %10s  due %10s\n", l->number, d,
           wt_layby_state_name(wt_layby_state_of(l)), c ? c->name : "?", l->description, price,
           due);
}

static int cmd_layby(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    const char *sub = a->npos ? a->pos[0] : "list";
    bool reading = strcmp(sub, "list") == 0 || strcmp(sub, "show") == 0 ||
                   strcmp(sub, "print") == 0;
    wt_db db;
    if (open_db(&db, cx->dir, !reading))
        return 1;
    int rc = 0;
    if (strcmp(sub, "list") == 0) {
        bool all = wt_args_has(a, "all");
        size_t shown = 0;
        for (size_t i = 0; i < db.nlaybys; i++)
            if (all || wt_layby_state_of(&db.laybys[i]) == WT_LAYBY_OPEN) {
                print_layby_line(&db, &db.laybys[i]);
                shown++;
            }
        if (!shown)
            printf(all ? "No lay-bys.\n" : "No open lay-bys (--all shows every one).\n");
    } else if (strcmp(sub, "new") == 0) {
        wt_layby l = {0};
        const char *cust = wt_args_get(a, "customer"), *stock = wt_args_get(a, "stock"),
                   *desc = wt_args_get(a, "desc"), *price = wt_args_get(a, "price"),
                   *pay = wt_args_get(a, "pay"), *method = wt_args_get(a, "method"),
                   *serial = wt_args_get(a, "serial");
        int64_t first = 0;
        if (!cust || (!stock && !desc))
            rc = usage_error("layby new --customer N (--stock S | --desc D) [--price P] "
                             "[--pay A --method M] [--serial X]");
        else if (!parse_customer_no(cust, &l.customer_no) ||
                 (price && !parse_amount("--price", price, &l.price)) ||
                 (pay && !parse_amount("--pay", pay, &first)))
            rc = 1;
        else {
            if (stock) {
                wt_stock_item *s = wt_db_stock(&db, stock);
                if (!s) {
                    rc = fail(stock, WT_ERR_NOT_FOUND);
                    goto done;
                }
                WT_SET(l.stock_no, s->number);
                if (!price) {
                    if (s->price == WT_PRICE_FLEXIBLE) {
                        rc = usage_error("this item has no set price: give --price");
                        goto done;
                    }
                    l.price = s->price;
                }
            } else if (!price) {
                rc = usage_error("give --price");
                goto done;
            }
            if (desc)
                WT_SET(l.description, desc);
            if (serial)
                WT_SET(l.serial, serial);
            wt_status st = wt_db_add_layby(&db, &l, first, first ? (method ? method : "Cash") : NULL);
            if (st == WT_ERR_INVALID)
                rc = usage_error("the first payment must be no more than the price");
            else if (st != WT_OK)
                rc = fail("starting the lay-by", st);
            else if ((rc = save_db(&db)) == 0)
                print_layby_line(&db, wt_db_layby(&db, l.number));
        }
    } else if (strcmp(sub, "cancel-payment") == 0) {
        char *end = NULL;
        unsigned long id = a->npos == 2 ? strtoul(a->pos[1], &end, 10) : 0;
        if (a->npos != 2 || !end || *end || id == 0 || id > UINT32_MAX)
            rc = usage_error("layby cancel-payment PAYMENT-ID (layby show lists them)");
        else {
            wt_status st = wt_db_cancel_layby_payment(&db, (uint32_t)id);
            if (st == WT_ERR_CONFLICT)
                rc = usage_error("the item has been released: its payments stand");
            else
                rc = st == WT_OK ? save_db(&db) : fail("cancelling the payment", st);
        }
    } else {
        wt_layby *l = a->npos == 2 ? wt_db_layby(&db, a->pos[1]) : NULL;
        if (a->npos != 2) {
            rc = usage_error("layby: expected list, new, show, pay, cancel-payment, release, "
                             "cancel or print");
        } else if (!l) {
            rc = fail(a->pos[1], WT_ERR_NOT_FOUND);
        } else if (strcmp(sub, "show") == 0) {
            print_layby_line(&db, l);
            if (l->serial[0])
                printf("  serial %s\n", l->serial);
            for (size_t i = 0; i < db.nlayby_payments; i++) {
                const wt_layby_payment *p = &db.layby_payments[i];
                if (strcmp(p->layby, l->number) != 0)
                    continue;
                char d[11], m[24];
                wt_date_format(p->date, d);
                money(p->amount, m);
                printf("  payment %u  %s  %10s  %s%s\n", (unsigned)p->id, d, m, p->method,
                       p->cancelled ? "  (cancelled)" : "");
            }
        } else if (strcmp(sub, "pay") == 0) {
            wt_layby_payment p = {0};
            const char *amt = wt_args_get(a, "amount"), *method = wt_args_get(a, "method");
            WT_SET(p.layby, l->number);
            WT_SET(p.method, method ? method : "Cash");
            if (!amt) {
                p.amount = wt_db_layby_due(&db, l); /* the rest */
            } else if (!parse_amount("--amount", amt, &p.amount)) {
                rc = 1;
                goto done;
            }
            wt_status st = wt_db_add_layby_payment(&db, &p);
            if (st == WT_ERR_CONFLICT)
                rc = usage_error("the lay-by is released or cancelled");
            else if (st == WT_ERR_INVALID)
                rc = usage_error("the amount must be more than 0 and no more than is due");
            else if (st != WT_OK)
                rc = fail("taking the payment", st);
            else if ((rc = save_db(&db)) == 0)
                print_layby_line(&db, wt_db_layby(&db, p.layby));
        } else if (strcmp(sub, "release") == 0) {
            wt_status st = wt_db_release_layby(&db, l->number);
            if (st == WT_ERR_CONFLICT)
                rc = usage_error("it isn't paid in full yet");
            else
                rc = st == WT_OK ? save_db(&db) : fail("releasing", st);
        } else if (strcmp(sub, "cancel") == 0) {
            wt_status st = wt_db_cancel_layby(&db, l->number);
            if (st == WT_ERR_CONFLICT)
                rc = usage_error("payments stand on it: cancel (refund) them first");
            else
                rc = st == WT_OK ? save_db(&db) : fail("cancelling", st);
        } else if (strcmp(sub, "print") == 0) {
            char name[48];
            snprintf(name, sizeof name, "layby-%s.html", l->number);
            char *path = output_path(cx, "statements", name);
            if (!path) {
                rc = 1;
            } else {
                wt_status st = wt_layby_write(&db, l, path);
                rc = st == WT_OK ? (printf("Wrote %s\n", path), 0) : fail(path, st);
                free(path);
            }
        } else {
            rc = usage_error("layby: expected list, new, show, pay, cancel-payment, release, "
                             "cancel or print");
        }
    }
done:
    wt_db_close(&db);
    return rc;
}

static int cmd_contract(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos == 0)
        return usage_error("contract: expected new, list, show, edit, pay, unpay, cancel, "
                           "remove or print");
    const char *sub = a->pos[0];
    bool reading = strcmp(sub, "list") == 0 || strcmp(sub, "show") == 0 ||
                   strcmp(sub, "print") == 0;
    wt_db db;
    if (open_db(&db, cx->dir, !reading))
        return 1;
    int rc = 0;
    wt_date today = wt_date_today();
    if (strcmp(sub, "new") == 0) {
        wt_contract c = {0};
        c.start = today;
        if (!apply_contract_fields(&db, &c, a)) {
            rc = 2;
        } else if (!c.customer_no || !c.description[0]) {
            rc = usage_error("contract new: --customer and --desc are required");
        } else {
            if (!wt_args_get(a, "end")) { /* a year by default */
                wt_date next = {c.start.year + 1, c.start.month, c.start.day};
                if (!wt_date_valid(next))
                    next.day--; /* 29 February */
                c.end = wt_date_add_days(next, -1);
            }
            wt_status st = wt_db_add_contract(&db, &c);
            if (st == WT_ERR_INVALID)
                rc = usage_error("check the dates (the end must be on or after the start)");
            else if (st != WT_OK)
                rc = fail("adding contract", st);
            else if ((rc = save_db(&db)) == 0)
                print_contract_line(&db, &c);
        }
    } else if (strcmp(sub, "list") == 0) {
        bool all = wt_args_has(a, "all");
        size_t shown = 0;
        for (size_t i = 0; i < db.ncontracts; i++) {
            wt_contract_state s = wt_contract_state_on(&db.contracts[i], today);
            if (all || s == WT_CONTRACT_ACTIVE || s == WT_CONTRACT_FUTURE) {
                print_contract_line(&db, &db.contracts[i]);
                shown++;
            }
        }
        if (!shown)
            printf(all ? "No service contracts.\n" : "No current service contracts (--all for all).\n");
    } else if (strcmp(sub, "unpay") == 0) {
        uint32_t id;
        if (a->npos != 2 || !parse_customer_no(a->pos[1], &id)) {
            rc = usage_error("usage: contract unpay PAYMENT_NUMBER");
        } else {
            wt_status st = wt_db_cancel_contract_payment(&db, id);
            rc = st == WT_OK ? save_db(&db) : fail(a->pos[1], st);
        }
    } else {
        wt_contract *c = a->npos == 2 ? wt_db_contract(&db, a->pos[1]) : NULL;
        if (a->npos != 2) {
            rc = usage_error("expected a contract number (C0000001, C1 or 1)");
        } else if (!c) {
            rc = fail(a->pos[1], WT_ERR_NOT_FOUND);
        } else if (strcmp(sub, "show") == 0) {
            print_contract(&db, c);
        } else if (strcmp(sub, "edit") == 0) {
            wt_contract copy = *c;
            if (!apply_contract_fields(&db, &copy, a)) {
                rc = 2;
            } else {
                wt_status st = wt_db_update_contract(&db, &copy);
                if (st == WT_ERR_CONFLICT)
                    rc = usage_error("a cancelled contract can't be changed");
                else if (st == WT_ERR_INVALID)
                    rc = usage_error("check the dates, and that the fee is not below what has "
                                     "been paid");
                else
                    rc = st == WT_OK ? save_db(&db) : fail("updating contract", st);
            }
        } else if (strcmp(sub, "pay") == 0) {
            wt_contract_payment p = {0};
            WT_SET(p.contract, c->number);
            p.amount = wt_db_contract_due(&db, c);
            const char *v = wt_args_get(a, "amount");
            WT_SET(p.method, "Cash");
            if ((v && !parse_amount("--amount", v, &p.amount)) ||
                set_text_opt(a, "method", p.method, sizeof p.method) ||
                !date_opt(a, "date", today, &p.date)) {
                rc = 2;
            } else {
                wt_status st = wt_db_add_contract_payment(&db, &p);
                if (st == WT_ERR_CONFLICT)
                    rc = usage_error("the contract is cancelled");
                else if (st == WT_ERR_INVALID)
                    rc = usage_error("the amount must be from 0.01 up to what is due");
                else if (st != WT_OK)
                    rc = fail("taking the payment", st);
                else if ((rc = save_db(&db)) == 0) {
                    char m[24];
                    money(p.amount, m);
                    printf("Payment %u: %s by %s\n", (unsigned)p.id, m, p.method);
                }
            }
        } else if (strcmp(sub, "cancel") == 0) {
            wt_date d;
            if (!date_opt(a, "date", today, &d)) {
                rc = 2;
            } else {
                wt_status st = wt_db_cancel_contract(&db, c->number, d);
                rc = st == WT_OK ? save_db(&db) : fail("cancelling", st);
            }
        } else if (strcmp(sub, "remove") == 0) {
            wt_status st = wt_db_remove_contract(&db, c->number);
            if (st == WT_ERR_CONFLICT)
                rc = usage_error("payments have been taken on it: cancel it instead");
            else
                rc = st == WT_OK ? save_db(&db) : fail("removing", st);
        } else if (strcmp(sub, "print") == 0) {
            char name[48];
            snprintf(name, sizeof name, "contract-%s.html", c->number);
            char *path = output_path(cx, "contracts", name);
            if (!path) {
                rc = 1;
            } else {
                wt_status st = wt_contract_write(&db, c, path);
                rc = st == WT_OK ? (printf("Wrote %s\n", path), 0) : fail(path, st);
                free(path);
            }
        } else {
            rc = usage_error("contract: expected new, list, show, edit, pay, unpay, cancel, "
                             "remove or print");
        }
    }
    wt_db_close(&db);
    return rc;
}

/* ------------------------------------------------------------------ reports */

/* ------------------------------------------------------------ time clock */

static void print_clock(wt_db *db, const wt_clock *k)
{
    char ond[11], ont[6], offt[6] = "     ", rate[24], dur[24];
    wt_date_format(k->on_date, ond);
    wt_time_format(k->on_time, ont);
    bool on = wt_clock_is_on(k);
    if (!on)
        wt_time_format(k->off_time, offt);
    wt_format_fixed2(k->rate, rate);
    wt_minutes_format(wt_clock_minutes(k, wt_date_today(), wt_time_now()), dur);
    const wt_employee *e = wt_db_employee(db, k->employee);
    char more[16] = "";
    if (!on && wt_date_compare(k->off_date, k->on_date) != 0)
        snprintf(more, sizeof more, " (+%ldd)", wt_date_diff_days(k->on_date, k->off_date));
    printf("%4u  %s %s-%s%s  %-12s  %s  %-16s %8s  %s/h%s\n", (unsigned)k->number, ond, ont,
           offt, more, e ? e->name : "?", k->ticket_no, k->labour, dur, rate,
           on ? "  CLOCKED ON" : k->labour_added ? "  on ticket" : "");
}

static bool clock_time_opt(const wt_args *a, const char *opt, int *out)
{
    if (!wt_args_get(a, opt))
        return true;
    if (!time_opt(a, opt, false, out))
        return false;
    if (*out >= WT_DAY_MINUTES) {
        fprintf(stderr, "bookr-cli: --%s: use 00:00 to 23:59\n", opt);
        return false;
    }
    return true;
}

static int cmd_clock(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    const char *sub = a->npos ? a->pos[0] : "now";
    bool writing = strcmp(sub, "now") != 0 && strcmp(sub, "list") != 0;
    wt_db db;
    if (open_db(&db, cx->dir, writing))
        return 1;
    int rc = 0;
    wt_date today = wt_date_today();
    int now = wt_time_now();
    if (strcmp(sub, "now") == 0) {
        size_t n = 0;
        for (size_t i = 0; i < db.nclocks; i++)
            if (wt_clock_is_on(&db.clocks[i])) {
                print_clock(&db, &db.clocks[i]);
                n++;
            }
        if (!n)
            printf("Nobody is clocked on.\n");
    } else if (strcmp(sub, "list") == 0) {
        uint32_t emp;
        wt_date from, to;
        const char *tk = wt_args_get(a, "ticket");
        char tno[WT_TICKET_NO_LEN + 1] = "";
        if (!employee_opt(&db, a, false, &emp) || !date_opt(a, "from", (wt_date){0, 0, 0}, &from) ||
            !date_opt(a, "to", (wt_date){0, 0, 0}, &to)) {
            rc = 2;
        } else if (tk && wt_ticket_normalize_no(tk, tno) != WT_OK) {
            rc = fail(tk, WT_ERR_NOT_FOUND);
        } else {
            size_t n = 0;
            for (size_t i = 0; i < db.nclocks; i++) {
                const wt_clock *k = &db.clocks[i];
                if ((emp && k->employee != emp) || (tno[0] && strcmp(k->ticket_no, tno) != 0) ||
                    (wt_date_is_set(from) && wt_date_compare(k->on_date, from) < 0) ||
                    (wt_date_is_set(to) && wt_date_compare(k->on_date, to) > 0))
                    continue;
                print_clock(&db, k);
                n++;
            }
            if (!n)
                printf("No time clock entries.\n");
        }
    } else if (strcmp(sub, "on") == 0) {
        wt_clock k = {0};
        k.rate = db.settings.labour_rate;
        WT_SET(k.labour, "Labour");
        k.on_time = now;
        const char *v;
        if (!employee_opt(&db, a, true, &k.employee) || !date_opt(a, "date", today, &k.on_date) ||
            !clock_time_opt(a, "start", &k.on_time) ||
            ((v = wt_args_get(a, "rate")) && !parse_amount("--rate", v, &k.rate)) ||
            set_text_opt(a, "desc", k.labour, sizeof k.labour)) {
            rc = 2;
        } else if (!(v = wt_args_get(a, "ticket"))) {
            rc = usage_error("clock on: --ticket is required");
        } else if (!WT_SET(k.ticket_no, v) || !k.labour[0]) {
            rc = usage_error("clock on: the ticket number or --desc is not valid");
        } else {
            wt_status st = wt_db_clock_on(&db, &k);
            const wt_clock *cur = wt_db_clocked_on(&db, k.employee);
            if (st == WT_ERR_DUPLICATE && cur) {
                fprintf(stderr, "bookr-cli: already clocked on to ticket %s; clock off first\n",
                        cur->ticket_no);
                rc = 1;
            } else if (st == WT_ERR_CONFLICT) {
                rc = usage_error("that ticket is closed");
            } else if (st != WT_OK) {
                rc = fail(v, st);
            } else if ((rc = save_db(&db)) == 0) {
                printf("Clocked on: ");
                print_clock(&db, &k);
            }
        }
    } else if (strcmp(sub, "off") == 0) {
        uint32_t emp, no = 0;
        wt_date d;
        int t = now;
        if (!employee_opt(&db, a, true, &emp) || !date_opt(a, "date", today, &d) ||
            !clock_time_opt(a, "end", &t)) {
            rc = 2;
        } else {
            wt_status st = wt_db_clock_off(&db, emp, d, t, &no);
            if (st == WT_ERR_NOT_FOUND) {
                rc = usage_error("that employee is not clocked on");
            } else if (st == WT_ERR_INVALID) {
                rc = usage_error("that is before they clocked on");
            } else if (st != WT_OK) {
                rc = fail("clocking off", st);
            } else if (wt_args_has(a, "labour") &&
                       (st = wt_db_clock_to_labour(&db, no)) != WT_OK) {
                rc = fail(st == WT_ERR_CONFLICT ? "adding the labour (the ticket is closed)"
                          : st == WT_ERR_INVALID ? "adding the labour (no time worked)"
                                                 : "adding the labour",
                          st);
            } else if ((rc = save_db(&db)) == 0) {
                printf("Clocked off: ");
                print_clock(&db, wt_db_clock(&db, no));
            }
        }
    } else if (strcmp(sub, "edit") == 0 || strcmp(sub, "labour") == 0 ||
               strcmp(sub, "remove") == 0) {
        uint32_t no;
        wt_clock *cur;
        if (a->npos != 2 || !parse_customer_no(a->pos[1], &no)) {
            rc = usage_error("expected an entry number (clock list shows them)");
        } else if (!(cur = wt_db_clock(&db, no))) {
            rc = fail(a->pos[1], WT_ERR_NOT_FOUND);
        } else if (strcmp(sub, "remove") == 0) {
            wt_status st = wt_db_remove_clock(&db, no);
            rc = st == WT_OK ? save_db(&db) : fail("removing", st);
        } else if (strcmp(sub, "labour") == 0) {
            wt_status st = wt_db_clock_to_labour(&db, no);
            if (st == WT_ERR_DUPLICATE)
                rc = usage_error(wt_clock_is_on(cur) ? "still clocked on: clock off first"
                                                     : "the labour is already on the ticket");
            else if (st == WT_ERR_CONFLICT)
                rc = usage_error("that ticket is closed");
            else if (st == WT_ERR_INVALID)
                rc = usage_error("no time was worked");
            else if (st != WT_OK)
                rc = fail("adding the labour", st);
            else if ((rc = save_db(&db)) == 0)
                printf("Added the labour to ticket %s\n", cur->ticket_no);
        } else {
            wt_clock k = *cur;
            const char *v;
            uint32_t emp = 0;
            if (!employee_opt(&db, a, false, &emp) || !date_opt(a, "date", k.on_date, &k.on_date) ||
                !clock_time_opt(a, "start", &k.on_time) ||
                ((v = wt_args_get(a, "rate")) && !parse_amount("--rate", v, &k.rate)) ||
                set_text_opt(a, "desc", k.labour, sizeof k.labour) ||
                set_text_opt(a, "ticket", k.ticket_no, sizeof k.ticket_no)) {
                rc = 2;
            } else {
                if (emp)
                    k.employee = emp;
                if (wt_args_get(a, "end") || wt_args_get(a, "to")) {
                    if (!wt_date_is_set(k.off_date)) {
                        k.off_date = k.on_date;
                        k.off_time = now;
                    }
                    if (!date_opt(a, "to", k.off_date, &k.off_date) ||
                        !clock_time_opt(a, "end", &k.off_time))
                        rc = 2;
                }
                if (rc == 0) {
                    wt_status st = wt_db_update_clock(&db, &k);
                    if (st == WT_ERR_CONFLICT)
                        rc = usage_error("the labour is already on the ticket, so the entry "
                                         "can't be changed");
                    else if (st == WT_ERR_INVALID)
                        rc = usage_error("it would end before it starts");
                    else if (st == WT_ERR_DUPLICATE)
                        rc = usage_error("that employee is already clocked on to another job");
                    else if (st != WT_OK)
                        rc = fail("changing the entry", st);
                    else if ((rc = save_db(&db)) == 0)
                        print_clock(&db, wt_db_clock(&db, no));
                }
            }
        }
    } else {
        rc = usage_error("clock: expected on, off, now, list, edit, labour or remove");
    }
    wt_db_close(&db);
    return rc;
}

/* -------------------------------------------------------------- passwords */

/* Read a line without showing it when typed at a console; from a pipe (for
 * scripts) it is read as it comes. False at end of input. */
static bool read_secret(const char *prompt, char *out, size_t size)
{
    fprintf(stderr, "%s", prompt);
    fflush(stderr);
    out[0] = '\0';
#ifdef _WIN32
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode;
    if (GetConsoleMode(in, &mode)) {
        SetConsoleMode(in, (mode & ~(DWORD)ENABLE_ECHO_INPUT) | ENABLE_LINE_INPUT);
        wchar_t w[WT_PASSWORD_MAX + 8];
        DWORD got = 0;
        BOOL ok = ReadConsoleW(in, w, (DWORD)(WT_ARRAY_LEN(w) - 1), &got, NULL);
        SetConsoleMode(in, mode);
        fprintf(stderr, "\n");
        if (!ok)
            return false;
        while (got && (w[got - 1] == L'\n' || w[got - 1] == L'\r'))
            got--;
        w[got] = 0;
        if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)size, NULL, NULL))
            out[0] = '\0';
        SecureZeroMemory(w, sizeof w);
        return true;
    }
#endif
    if (!fgets(out, (int)size, stdin))
        return false;
    out[strcspn(out, "\r\n")] = '\0';
    return true;
}

/* When the data folder has a setup password, ask for it. */
static bool setup_unlocked(const wt_db *db)
{
    if (!wt_db_has_setup_password(db))
        return true;
    char pw[WT_PASSWORD_MAX + 8];
    bool ok = read_secret("Setup password: ", pw, sizeof pw) && wt_db_check_setup_password(db, pw);
    memset(pw, 0, sizeof pw);
    if (!ok)
        fprintf(stderr, "bookr-cli: that is not the setup password\n");
    return ok;
}

static int cmd_password(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    const char *sub = a->npos ? a->pos[0] : "status";
    bool writing = strcmp(sub, "status") != 0;
    wt_db db;
    if (open_db(&db, cx->dir, writing))
        return 1;
    int rc = 0;
    if (strcmp(sub, "status") == 0) {
        char prot[256];
        wt_areas_format(db.protect, prot, sizeof prot);
        printf("Setup password: %s\n", wt_db_has_setup_password(&db) ? "set" : "none");
        printf("Also protected: %s\n", prot[0] ? prot : "(nothing else)");
        printf("Areas: ");
        for (int i = 1; i < WT_AREA_COUNT; i++)
            printf("%s%s", i > 1 ? ", " : "", wt_area_key((wt_area)i));
        printf("\n");
    } else if (!setup_unlocked(&db)) {
        rc = 1;
    } else if (strcmp(sub, "set") == 0) {
        char p1[WT_PASSWORD_MAX + 8], p2[WT_PASSWORD_MAX + 8];
        if (!read_secret("New setup password: ", p1, sizeof p1) ||
            !read_secret("Type it again: ", p2, sizeof p2)) {
            rc = usage_error("no password given");
        } else if (strcmp(p1, p2) != 0) {
            rc = usage_error("the two passwords are different");
        } else if (wt_password_validate(p1) != WT_OK) {
            rc = usage_error("a password is 4 to 64 characters");
        } else {
            wt_status st = wt_db_set_setup_password(&db, p1);
            rc = st == WT_OK ? save_db(&db) : fail("setting the password", st);
            if (rc == 0)
                printf("Setup password set.\n");
        }
        memset(p1, 0, sizeof p1);
        memset(p2, 0, sizeof p2);
    } else if (strcmp(sub, "clear") == 0) {
        wt_db_set_setup_password(&db, NULL);
        if ((rc = save_db(&db)) == 0)
            printf("Setup password removed: nothing is protected.\n");
    } else if (strcmp(sub, "protect") == 0) {
        unsigned bits;
        if (a->npos != 2 || wt_areas_parse(a->pos[1], &bits) != WT_OK) {
            rc = usage_error("password protect AREA,AREA... (\"password status\" lists them; "
                             "\"\" for none)");
        } else {
            db.protect = bits;
            rc = save_db(&db);
        }
    } else {
        rc = usage_error("password: expected status, set, clear or protect");
    }
    wt_db_close(&db);
    return rc;
}

/* ----------------------------------------------------------------- backup */

static void print_info(const char *folder, const wt_backup_info *i)
{
    printf("%s\n", folder);
    if (i->made[0])
        printf("  made %s%s%s\n", i->made, i->version[0] ? " by Bookr " : "", i->version);
    printf("  %zu data files: %zu tickets, %zu customers, %zu stock items\n", i->files, i->tickets,
           i->customers, i->stock);
}

/* Keep a copy of the data (in backups\PREFIX date), save the change and
 * close. The data files on disk are still the old ones until the save. */
static int keep_and_save(wt_db *db, const char *prefix, char *kept, size_t keptsz)
{
    wt_status st = wt_backup_keep(db->dir, prefix, WT_VERSION, kept, keptsz);
    if (st != WT_OK) {
        wt_db_close(db);
        return fail("keeping a copy of the data first", st);
    }
    st = wt_db_save(db);
    if (st == WT_OK)
        publish_after_save(db);
    wt_db_close(db);
    return st == WT_OK ? 0 : fail("saving", st);
}

static int open_for_big_change(wt_db *db, const char *dir)
{
    if (open_db(db, dir, true))
        return 1;
    if (!setup_unlocked(db)) {
        wt_db_close(db);
        return 1;
    }
    return 0;
}

static int cmd_import(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    const char *cust = wt_args_get(a, "customers");
    const char *tick = wt_args_get(a, "tickets");
    if (a->npos != 1 || strcmp(a->pos[0], "old") != 0 || (!cust && !tick))
        return usage_error("import old [--customers customers.dat] [--tickets ticket.dat] --yes");
    if (!wt_args_has(a, "yes")) {
        fprintf(stderr, "bookr-cli: importing first deletes every customer and ticket here "
                        "(with their quotations, contracts, lay-bys and account payments). "
                        "Add --yes to go ahead.\n");
        return 1;
    }
    wt_db db;
    char kept[1024];
    if (open_for_big_change(&db, cx->dir))
        return 1;
    wt_import_result r;
    wt_status st = wt_import_old(&db, cust, tick, &r);
    if (st != WT_OK) {
        wt_db_close(&db);
        if (r.problem[0]) {
            if (r.bad_record)
                fprintf(stderr, "bookr-cli: %s, record %zu: %s\n", r.bad_file, r.bad_record,
                        r.problem);
            else if (r.bad_file)
                fprintf(stderr, "bookr-cli: %s: %s\n", r.bad_file, r.problem);
            else
                fprintf(stderr, "bookr-cli: %s\n", r.problem);
            fprintf(stderr, "Nothing was changed.\n");
            return 1;
        }
        return fail("importing", st);
    }
    if (keep_and_save(&db, "Before import", kept, sizeof kept))
        return 1;
    printf("Removed %zu customers and %zu tickets.\n", r.removed_customers, r.removed_tickets);
    printf("Imported %zu customers and %zu tickets (%zu closed).\n", r.customers, r.tickets,
           r.closed);
    if (r.skipped_customers || r.skipped_tickets || r.bad_records)
        printf("Left out: %zu repeated customer numbers, %zu repeated ticket numbers, %zu "
               "records that couldn't be read.\n",
               r.skipped_customers, r.skipped_tickets, r.bad_records);
    if (r.bad_record)
        printf("The first record that couldn't be read: %s, record %zu.\n", r.bad_file,
               r.bad_record);
    printf("The data as it was before is kept in %s\n", kept);
    return 0;
}

static int cmd_reset(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    const char *what = a->npos == 1 ? a->pos[0] : "";
    bool cust = strcmp(what, "customers") == 0, tick = strcmp(what, "tickets") == 0;
    if (!cust && !tick)
        return usage_error("reset customers|tickets --yes");
    if (!wt_args_has(a, "yes")) {
        fprintf(stderr, "bookr-cli: this deletes all %s. Add --yes to go ahead.\n",
                cust ? "customers and their tickets, quotations, contracts and lay-bys"
                     : "tickets");
        return 1;
    }
    wt_db db;
    char kept[1024];
    if (open_for_big_change(&db, cx->dir))
        return 1;
    size_t nc = db.ncustomers, nt = db.ntickets;
    wt_status st = wt_db_reset(&db, cust, tick);
    if (st != WT_OK) {
        wt_db_close(&db);
        return fail("resetting", st);
    }
    if (keep_and_save(&db, "Before reset", kept, sizeof kept))
        return 1;
    if (cust)
        printf("Deleted %zu customers and %zu tickets.\n", nc, nt);
    else
        printf("Deleted %zu tickets.\n", nt);
    printf("The data as it was before is kept in %s\n", kept);
    return 0;
}

static int cmd_backup(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    const char *sub = a->npos ? a->pos[0] : "";
    char folder[1024];
    wt_backup_info info;
    if (strcmp(sub, "make") == 0) {
        const char *dest = a->npos > 1 ? a->pos[1] : NULL;
        wt_db db;
        if (!dest) {
            if (open_db(&db, cx->dir, false))
                return 1;
            static char saved[241];
            wt_strcpy(saved, sizeof saved, db.settings.backup_folder);
            wt_db_close(&db);
            dest = saved[0] ? saved : NULL;
        }
        if (!dest)
            return usage_error("backup make FOLDER (or set backup_folder in settings)");
        wt_status st = wt_backup_make(cx->dir, dest, WT_VERSION, folder, sizeof folder);
        if (st == WT_ERR_INVALID)
            return usage_error("back up to another folder, not the data folder itself");
        if (st != WT_OK)
            return fail("backing up", st);
        if (wt_backup_check(folder, &info) == WT_OK) {
            printf("Backed up to ");
            print_info(folder, &info);
        }
        return 0;
    }
    if (strcmp(sub, "check") == 0) {
        if (a->npos != 2)
            return usage_error("backup check FOLDER");
        wt_status st = wt_backup_check(a->pos[1], &info);
        if (st == WT_ERR_NOT_FOUND) {
            fprintf(stderr, "bookr-cli: %s has no Bookr data in it\n", a->pos[1]);
            return 1;
        }
        if (st != WT_OK)
            return fail("reading the backup", st);
        print_info(a->pos[1], &info);
        return 0;
    }
    if (strcmp(sub, "restore") == 0) {
        if (a->npos != 2)
            return usage_error("backup restore FOLDER");
        wt_db db;
        if (open_db(&db, cx->dir, false))
            return 1;
        bool ok = setup_unlocked(&db);
        wt_db_close(&db);
        if (!ok)
            return 1;
        wt_status st = wt_backup_restore(cx->dir, a->pos[1], WT_VERSION, folder, sizeof folder);
        if (st == WT_ERR_NOT_FOUND) {
            fprintf(stderr, "bookr-cli: %s has no Bookr data in it\n", a->pos[1]);
            return 1;
        }
        if (st == WT_ERR_INVALID)
            return usage_error("that is the data folder itself");
        if (st != WT_OK)
            return fail("restoring", st);
        printf("Restored from %s.\nThe data as it was before is kept in %s\n", a->pos[1], folder);
        return 0;
    }
    return usage_error("backup: expected make, check or restore");
}

/* ---------------------------------------------------- email and notices */

static void account_of(const wt_settings *s, wt_smtp_account *a, char *pw, size_t pwsize)
{
    wt_smtp_password_load(pw, pwsize);
    a->host = s->smtp_host;
    a->port = s->smtp_port;
    a->security = (wt_smtp_security)s->smtp_security;
    a->user = s->smtp_user;
    a->password = pw;
    a->from = s->smtp_from;
    a->from_name = s->shop_name;
}

static int send_mail(const wt_settings *s, const char *to, const char *subject, const char *body)
{
    char pw[256], err[600];
    wt_smtp_account a;
    account_of(s, &a, pw, sizeof pw);
    wt_status st = wt_smtp_send(&a, to, subject, body, err, sizeof err);
    memset(pw, 0, sizeof pw);
    if (st != WT_OK) {
        fprintf(stderr, "bookr-cli: email not sent: %s\n", err[0] ? err : wt_status_str(st));
        return 1;
    }
    return 0;
}

static int cmd_email(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    const char *sub = a->npos ? a->pos[0] : "";
    if (strcmp(sub, "password") == 0) {
        wt_db db;
        if (open_db(&db, cx->dir, false))
            return 1;
        bool ok = setup_unlocked(&db);
        wt_db_close(&db);
        if (!ok)
            return 1;
        char pw[256];
        if (!read_secret("Email account password (empty to remove): ", pw, sizeof pw))
            return usage_error("no password given");
        wt_status st = wt_smtp_password_save(pw);
        memset(pw, 0, sizeof pw);
        if (st != WT_OK)
            return fail("saving the password", st);
        printf("Saved for this Windows user on this PC.\n");
        return 0;
    }
    if (strcmp(sub, "test") == 0) {
        if (a->npos != 2)
            return usage_error("email test ADDRESS");
        wt_db db;
        if (open_db(&db, cx->dir, false))
            return 1;
        char body[300];
        snprintf(body, sizeof body,
                 "This is a test message from Bookr at %s.\nThe email account is set up "
                 "correctly.\n",
                 db.settings.shop_name);
        int rc = send_mail(&db.settings, a->pos[1], "Bookr test message", body);
        if (rc == 0)
            printf("Sent a test message to %s.\n", a->pos[1]);
        wt_db_close(&db);
        return rc;
    }
    return usage_error("email: expected password or test");
}

static int cmd_notify(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    if (a->npos != 1)
        return usage_error("notify TICKET [--kind ready|update] [--by email|whatsapp|text|phoned]");
    wt_note_kind kind = WT_NOTE_READY;
    wt_note_method by = WT_NOTE_EMAIL;
    const char *k = wt_args_get(a, "kind"), *b = wt_args_get(a, "by");
    if (k && !wt_note_kind_parse(k, &kind))
        return usage_error("--kind is ready or update");
    if (b && !wt_note_method_parse(b, &by))
        return usage_error("--by is email, whatsapp, text or phoned");
    wt_db db;
    if (open_db(&db, cx->dir, true))
        return 1;
    int rc = 0;
    wt_ticket *t = wt_db_ticket(&db, a->pos[0]);
    const wt_customer *c = t ? wt_db_customer(&db, t->customer_no) : NULL;
    char msg[1024], subject[400], num[24];
    if (!t || !c) {
        rc = fail(a->pos[0], WT_ERR_NOT_FOUND);
        goto done;
    }
    wt_db_note_message(&db, t->number, kind, msg, sizeof msg);
    const char *phone = c->phone[0] ? c->phone : c->mobile;
    if (by == WT_NOTE_EMAIL) {
        if (!c->email[0]) {
            fprintf(stderr, "bookr-cli: %s has no email address\n", c->name);
            rc = 1;
            goto done;
        }
        wt_note_fields f = {c->name, t->number, t->description, t->status, "", db.settings.shop_name,
                            db.settings.shop_phone};
        wt_note_fill(db.settings.notify_subject, &f, subject, sizeof subject);
        if ((rc = send_mail(&db.settings, c->email, subject, msg)) != 0)
            goto done;
        printf("Emailed %s <%s>:\n%s\n", c->name, c->email, msg);
    } else if (by == WT_NOTE_WHATSAPP) {
        char enc[3200];
        if (!wt_phone_international(phone, db.settings.notify_country, num, sizeof num)) {
            fprintf(stderr, "bookr-cli: %s has no usable phone number\n", c->name);
            rc = 1;
            goto done;
        }
        wt_url_encode(msg, enc, sizeof enc);
        printf("https://wa.me/%s?text=%s\n", num, enc);
    } else {
        printf("%s%s%s\n%s\n", c->name, phone[0] ? ", " : "", phone, msg);
    }
    wt_status st = wt_db_log_notification(&db, t->number, kind, by);
    rc = st == WT_OK ? save_db(&db) : fail("logging it", st);
done:
    wt_db_close(&db);
    return rc;
}

static int cmd_report(cmd_ctx *cx)
{
    const wt_args *a = &cx->args;
    size_t nrep;
    const wt_report_def *defs = wt_reports(&nrep);
    if (a->npos == 0 || strcmp(a->pos[0], "list") == 0) {
        const char *group = "";
        for (size_t i = 0; i < nrep; i++) {
            if (strcmp(group, defs[i].group) != 0) {
                group = defs[i].group;
                printf("%s%s\n", i ? "\n" : "", group);
            }
            printf("  %-18s %s%s%s%s%s\n", defs[i].id, defs[i].name,
                   (defs[i].params & WT_RP_PERIOD) ? " [--from --to]" : "",
                   (defs[i].params & WT_RP_CUSTOMER) ? " --customer N" : "",
                   (defs[i].params & WT_RP_EMPLOYEE) ? " [--employee E]" : "",
                   (defs[i].params & WT_RP_SEARCH)   ? " --search TEXT"
                   : (defs[i].params & WT_RP_TICKET) ? " --search TICKET"
                                                     : "");
            if (defs[i].options) {
                printf("  %-18s   --option:", "");
                char label[64];
                for (int k = 0; wt_report_option(&defs[i], k, label, sizeof label); k++)
                    printf(" %d = %s%s", k + 1, label, k ? "" : " (default)");
                printf("\n");
            }
        }
        return 0;
    }
    if (a->npos != 1)
        return usage_error("usage: report NAME [--from DATE] [--to DATE] [--customer N] "
                           "[--option N] [--search TEXT] [--out FILE.html] [--csv FILE.csv]");
    const wt_report_def *d = wt_report_find(a->pos[0]);
    if (!d)
        return usage_error("no such report: \"report list\" shows them");
    wt_report_args ra = {0};
    wt_date unset = {0, 0, 0};
    const char *v;
    if (!date_opt(a, "from", unset, &ra.from) || !date_opt(a, "to", unset, &ra.to))
        return 2;
    if ((v = wt_args_get(a, "customer")) && !parse_customer_no(v, &ra.customer))
        return 2;
    if ((v = wt_args_get(a, "option"))) {
        char *end;
        long n = strtol(v, &end, 10);
        char label[64];
        if (*end || n < 1 || !wt_report_option(d, (int)n - 1, label, sizeof label))
            return usage_error("--option: a number from the report's options (report list)");
        ra.option = (int)n - 1;
    }
    if (set_text_opt(a, "search", ra.search, sizeof ra.search))
        return 2;

    wt_db db;
    if (open_db(&db, cx->dir, false))
        return 1;
    if ((d->params & WT_RP_EMPLOYEE) && !employee_opt(&db, a, false, &ra.employee)) {
        wt_db_close(&db);
        return 2;
    }
    wt_report r;
    wt_status st = wt_report_run(&db, d, &ra, &r);
    int rc = 0;
    if (st == WT_ERR_INVALID)
        rc = usage_error((d->params & WT_RP_CUSTOMER) ? "this report needs --customer N"
                         : (d->params & WT_RP_SEARCH)   ? "this report needs --search TEXT"
                         : (d->params & WT_RP_TICKET)   ? "this report needs --search with a ticket number"
                                                      : "--from must be on or before --to");
    else if (st == WT_ERR_NOT_FOUND)
        rc = fail((d->params & WT_RP_EMPLOYEE) ? "employee" : "customer", st);
    else if (st != WT_OK)
        rc = fail("running the report", st);
    if (rc == 0) {
        const char *html = wt_args_get(a, "out"), *csv = wt_args_get(a, "csv");
        if (!html && !csv)
            wt_report_print_text(&r, stdout);
        if (html) {
            st = wt_report_write_html(&db, &r, html);
            rc = st == WT_OK ? (printf("Wrote %s\n", html), 0) : fail(html, st);
        }
        if (rc == 0 && csv) {
            st = wt_report_write_csv(&r, csv);
            rc = st == WT_OK ? (printf("Wrote %s\n", csv), 0) : fail(csv, st);
        }
    }
    wt_report_free(&r);
    wt_db_close(&db);
    return rc;
}

static void print_help(void)
{
    fputs("Bookr " WT_VERSION " - work ticket tracking\n"
         "\n"
         "usage: bookr-cli [-d DATA_FOLDER] COMMAND ...\n"
         "  The data folder defaults to $BOOKR_DATA, then ./data\n"
         "\n"
         "setup\n"
         "  init                                   create the data folder\n"
         "  settings [show]                        list settings\n"
         "  settings set KEY VALUE                 e.g. settings set tax_rate 20\n"
         "\n"
         "customers\n"
         "  customer add --name N [--contact --addr1 --addr2 --addr3 --postcode\n"
         "               --phone --mobile --email --number]\n"
         "  customer edit NUMBER [fields as for add]\n"
         "  customer show NUMBER                   details and ticket history\n"
         "  customer find TEXT                     number, name, address, or last 4 phone digits\n"
         "  customer remove NUMBER                 refused while tickets are open\n"
         "  customer prune                         remove customers with no tickets\n"
         "\n"
         "tickets\n"
         "  ticket new (--customer N | --name N [customer fields]) --desc D\n"
         "             [--make --model --serial --passcode --work --notes --status --priority\n"
         "              --collect YYYY-MM-DD --collect-time HH:MM\n"
         "              --estimate AMT --deposit AMT --deposit-method M --received DATE --number XXXXXXXX]\n"
         "  ticket list [--all]                    open tickets (or all)\n"
         "  ticket find TEXT [--open]              number, description, make or customer\n"
         "  ticket show NUMBER                     leading zeros optional: 178 = 00000178\n"
         "  ticket edit NUMBER [--desc --make --model --serial --passcode --work --status --estimate\n"
         "                      --collect --collect-time --priority (toggles)]\n"
         "  ticket status NUMBER TEXT              e.g. \"Waiting for parts\"\n"
         "  ticket delete NUMBER --yes             delete it; its stock goes back into stock\n"
         "  ticket history NUMBER                  who changed what on it, and when\n"
         "  ticket complete NUMBER                 work done, ready for collection\n"
         "  ticket pending NUMBER                  undo \"complete\"\n"
         "  ticket note NUMBER TEXT                add a line to the notes\n"
         "  ticket labour NUMBER TIME [--rate R --desc D --employee E --no-tax]\n"
         "                                         TIME as 90, 1:30 or 1h30\n"
         "  ticket flat NUMBER AMOUNT --desc D [--no-tax]          standard labour\n"
         "  ticket stock NUMBER ITEM QTY [--price P --discount PCT]   from inventory\n"
         "  ticket part NUMBER QTY PRICE --desc D [--stock-no S --discount PCT --no-tax]\n"
         "                                         non-inventory part\n"
         "  ticket percent NUMBER PCT --desc D [--with-stock --no-tax]  e.g. shop supplies\n"
         "  ticket uncharge NUMBER LINE            remove a charge line (stock goes back)\n"
         "  ticket collected NUMBER [--collect DATE --collect-time HH:MM]\n"
         "  ticket close NUMBER --method M [--discount AMOUNT]\n"
         "       [--holder N]                      with --method \"Post to account\": bill\n"
         "                                         account holder N, not the customer\n"
         "  ticket reopen NUMBER                   refused once account payments are taken\n"
         "  ticket print NUMBER [--printer NAME | --out FILE | --text]\n"
         "                                         booking slip for the receipt printer\n"
         "  printer test [--printer NAME | --out FILE | --text]\n"
         "\n"
          , stdout);
    puts("stock                                    ITEM = stock number or search text\n"
         "  stock add --desc D [--number N --unit U --category C --cost C\n"
         "                      --price P | --flexible --qty Q --reorder R --order-qty Q\n"
         "                      --no-tax --no-web]     --order-qty: how many to order\n"
         "                                         no price + markup setting = priced from cost\n"
         "  stock edit ITEM [fields as for add, --tax, --web]\n"
         "  stock show ITEM\n"
         "  stock find TEXT                        number, description or category\n"
         "  stock list                             everything\n"
         "  stock low                              at or below reorder level\n"
         "  stock receive ITEM QTY [--cost C --price P]   delivery in\n"
         "  stock remove ITEM\n"
         "\n"
         "sales\n"
         "  sell ITEM QTY[@PRICE] [ITEM QTY ...] --method M [--discount AMOUNT]\n"
         "       [--customer N | --name N [customer fields]]   walk-in if neither\n"
         "       [--holder N]                      account holder, for \"Post to account\"\n"
         "\n"
         "accounts                                 tickets closed by \"Post to account\"\n"
         "  holder add --name N [customer fields]  account holder (e.g. a manufacturer\n"
         "                                         paying for warranty work)\n"
         "  holder edit|show|remove N\n"
         "  holder list | holder find TEXT\n"
         "  account list                           every account that owes money\n"
         "  account show --customer N | --holder N tickets due and payments\n"
         "  account pay TICKET --method M [--amount A --date YYYY-MM-DD]\n"
         "                                         whole amount due unless --amount\n"
         "  account cancel PAYMENT_ID\n"
         "  invoice TICKET [TICKET...] [--out FILE] printable HTML; several = combined\n"
         "                                         (default DATA/invoices/)\n"
         "  statement --customer N | --holder N [--month YYYY-MM] [--out FILE]\n"
         "                                         monthly statement, default last month\n"
         "                                         (default DATA/statements/)\n"
         "\n");
    puts("quotations                               NUMBER = Q0000001, Q1 or 1\n"
         "  quote new --customer N | --name NAME --desc D [--make M] [--model M]\n"
         "            [--serial S] [--work W] [--notes N] [--valid YYYY-MM-DD]\n"
         "                                         valid for quote_days (setting) by default\n"
         "  quote list [--all]                     open ones, or all\n"
         "  quote find TEXT | show NUMBER\n"
         "  quote edit NUMBER [same fields as new]\n"
         "  quote labour|flat|stock|part|percent NUMBER ...   as for tickets; quoted stock\n"
         "                                         stays in stock until converted\n"
         "  quote uncharge NUMBER LINE\n"
         "  quote print NUMBER [--out FILE]        printable HTML (default DATA/quotes/)\n"
         "  quote convert NUMBER                   make a work ticket from it\n"
         "  quote decline NUMBER | reopen NUMBER | remove NUMBER\n");
    puts("stock orders                             NUMBER = P0000001, P1 or 1\n"
         "  supplier add --name N [customer fields]\n"
         "  supplier edit|show|remove N | supplier list | supplier find TEXT\n"
         "  order new --supplier N [--notes TEXT]\n"
         "  order list [--all] [--supplier N]      not yet complete, or all\n"
         "  order find TEXT | show NUMBER\n"
         "  order add NUMBER ITEM [QTY] [--cost C] [--code THEIR_CODE]\n"
         "                                         QTY: the item's order qty; cost: its cost;\n"
         "                                         code: as on the last order to them\n"
         "  order set NUMBER LINE [--qty Q] [--cost C] [--code CODE]\n"
         "  order unline NUMBER LINE               LINE = line number or stock number\n"
         "  order receive NUMBER LINE [QTY] [--cost C] [--price P | --markup PCT]\n"
         "                                         adds to stock; all outstanding by default\n"
         "  order receive-all NUMBER [--markup PCT]   prices kept unless --markup\n"
         "  order notes NUMBER TEXT | print NUMBER [--out FILE] | remove NUMBER\n");
    puts("scheduler                                E = employee number or name; DATE = YYYY-MM-DD or today\n"
         "  employee add --name N [--commission PCT] [--off Sat,Sun]\n"
         "  employee edit E [same options] | employee list | employee remove E\n"
         "  holiday add --from DATE [--to DATE] [--employee E] [--note T]   no --employee: shop closed\n"
         "  holiday list | holiday remove NUMBER\n"
         "  break add --start HH:MM --end HH:MM [--date DATE] [--employee E] [--desc T]\n"
         "                                         no --date: every day; no --employee: everyone\n"
         "  break list | break remove NUMBER\n"
         "  schedule [show] [--date DATE] [--employee E]   one day's work\n"
         "  schedule week [--date DATE] [--employee E]\n"
         "  schedule add --employee E --start HH:MM --end HH:MM [--date DATE] [--ticket T]\n"
         "               [--notes TEXT] [--labour]   --labour: also add the time to the ticket\n"
         "  schedule move N [--employee E] [--date DATE] [--start HH:MM] [--end HH:MM] [--notes T]\n"
         "  schedule labour N | schedule remove N\n"
         "  schedule worksheet --employee E [--date DATE] [--details] [--out FILE]\n"
         "                                         printable day sheet (default DATA/worksheets/)\n"
         "time clock                               times default to now\n"
         "  clock on --employee E --ticket T [--desc LABOUR] [--rate R] [--date DATE --start HH:MM]\n"
         "  clock off --employee E [--date DATE --end HH:MM] [--labour]   --labour: add it to the ticket\n"
         "  clock [now]                            who is clocked on\n"
         "  clock list [--employee E] [--ticket T] [--from DATE] [--to DATE]\n"
         "  clock edit N [--employee E] [--ticket T] [--desc D] [--rate R] [--date DATE]\n"
         "               [--start HH:MM] [--to DATE] [--end HH:MM]   --to, --end: the clock-off\n"
         "  clock labour N | clock remove N\n"
         "passwords                                asks for passwords without showing them\n"
         "  password [status]                      is there a setup password; what it protects\n"
         "  password set | password clear          need the current setup password, if any\n"
         "  password protect AREA,AREA...          also needing it in the program: reports,\n"
         "                                         accounts, stock, orders, contracts, staff,\n"
         "                                         timeclock, remove\n"
         "  settings set also asks for the setup password once one is set\n"
         "backup\n"
         "  backup make [FOLDER]                   copy the data into a new dated folder\n"
         "                                         inside FOLDER (default: backup_folder)\n"
         "  backup check FOLDER                    what a backup holds, and that it reads\n"
         "  backup restore FOLDER                  replace the data with a backup; the data\n"
         "                                         as it was goes to the backups folder\n"
         );
    puts(         "import and reset\n"
         "  import old [--customers FILE] [--tickets FILE] --yes\n"
         "                                         replace all customers and tickets with\n"
         "                                         those in the old WorkTracer's files\n"
         "  reset customers --yes                  delete all customers and everything of theirs\n"
         "  reset tickets --yes                    delete all tickets\n"
         "  both ask for the setup password and keep a copy in the backups folder first\n"
         "customer notifications\n"
         "  notify TICKET [--kind ready|update] [--by email|whatsapp|text|phoned]\n"
         "                                         email sends it; whatsapp prints a wa.me link;\n"
         "                                         text and phoned print it; all are logged\n"
         "  email password                         the email account's password on this PC\n"
         "  email test ADDRESS                     send a test message\n"
         "lay-bys (an item paid for in instalments, kept until paid)\n"
         "  layby [list] [--all]                   open lay-bys (or every one)\n"
         "  layby new --customer N (--stock S | --desc D) [--price P]\n"
         "            [--pay A --method M] [--serial X]   takes the item out of stock\n"
         "  layby show L | layby print L           its payments | a statement page\n"
         "  layby pay L [--amount A] [--method M]  the rest, by default\n"
         "  layby cancel-payment ID                not once released\n"
         "  layby release L                        once paid in full\n"
         "  layby cancel L                         once its payments are cancelled; the\n"
         "                                         item goes back in stock\n"
         "  settings: smtp_host smtp_port smtp_security (starttls|tls|none) smtp_user\n"
         "            smtp_from notify_subject notify_ready notify_update notify_country\n");
    puts("service contracts                        NUMBER = C0000001, C1 or 1\n"
         "  contract new --customer N --desc D [--start DATE] [--end DATE] [--fee F]\n"
         "               [--labour-discount PCT] [--parts-discount PCT] [--notes T]\n"
         "                                         a year from today by default; the\n"
         "                                         customer's repairs booked in while it\n"
         "                                         runs get the discounts\n"
         "  contract list [--all] | show NUMBER | edit NUMBER [same options]\n"
         "  contract pay NUMBER [--amount A] [--method M] [--date DATE]   all that is due\n"
         "  contract unpay PAYMENT | cancel NUMBER [--date DATE] | remove NUMBER\n"
         "  contract print NUMBER [--out FILE]     printable HTML (default DATA/contracts/)");
    puts("reports\n"
         "  report list                            the reports and their options\n"
         "  report NAME [--from DATE] [--to DATE] [--customer N] [--option N]\n"
         "              [--search TEXT] [--out FILE.html] [--csv FILE.csv]\n"
         "                                         printed as text unless --out or --csv");
    puts("weblink\n"
         "  weblink export [FOLDER]                write upload.dat, sname.dat, webstock.dat\n"
         "                                         and currency.dat for the WebLink PHP pages\n"
         "                                         (.dat.php with weblink_protect yes)\n"
         "                                         (default DATA/weblink)\n"
         "  weblink upload                         write them and send them to the FTP server\n"
         "                                         set with: settings set ftp_host HOST, ftp_port,\n"
         "                                         ftp_user, ftp_folder, ftp_auto yes|no,\n"
         "                                         ftp_tls yes|no (FTPS)\n"
         "  weblink password                       set the FTP password on this PC");
}

static int run(int argc, char **argv, const char *env_dir)
{
    wt_registry_migrate();
    const char *dir = env_dir;
    int i = 1;
    if (i + 1 < argc && strcmp(argv[i], "-d") == 0) {
        dir = argv[i + 1];
        i += 2;
    }
    if (!dir || !*dir)
        dir = "data";
    if (i >= argc || strcmp(argv[i], "help") == 0 || strcmp(argv[i], "--help") == 0) {
        print_help();
        return i >= argc ? 2 : 0;
    }
    if (strcmp(argv[i], "--version") == 0) {
        puts("bookr-cli " WT_VERSION);
        return 0;
    }

    static const struct {
        const char *name;
        int (*fn)(cmd_ctx *);
    } commands[] = {
        {"init", cmd_init},       {"settings", cmd_settings}, {"customer", cmd_customer},
        {"ticket", cmd_ticket},   {"stock", cmd_stock},       {"sell", cmd_sell},
        {"weblink", cmd_weblink}, {"holder", cmd_holder},    {"account", cmd_account},
        {"invoice", cmd_invoice}, {"statement", cmd_statement}, {"printer", cmd_printer},
        {"quote", cmd_quote},     {"supplier", cmd_supplier}, {"order", cmd_order},
        {"employee", cmd_employee}, {"holiday", cmd_holiday}, {"break", cmd_break},
        {"schedule", cmd_schedule},
        {"contract", cmd_contract},
        {"clock", cmd_clock},
        {"password", cmd_password},
        {"backup", cmd_backup},
        {"import", cmd_import},
        {"reset", cmd_reset},
        {"notify", cmd_notify},
        {"layby", cmd_layby},
        {"email", cmd_email},
        {"report", cmd_report},
    };

    const char *cmd = argv[i++];
    for (size_t k = 0; k < WT_ARRAY_LEN(commands); k++) {
        if (strcmp(commands[k].name, cmd) != 0)
            continue;
        cmd_ctx cx = {.dir = dir};
        char err[128];
        if (!wt_args_parse(&cx.args, argc - i, argv + i, OPTIONS, WT_ARRAY_LEN(OPTIONS), err,
                           sizeof err))
            return usage_error(err);
        if (k != 0 && !wt_file_exists(dir)) {
            fprintf(stderr, "bookr-cli: data folder %s does not exist (run: bookr-cli init)\n", dir);
            return 1;
        }
        return commands[k].fn(&cx);
    }
    return usage_error("unknown command");
}

#ifdef _WIN32
/* Windows hands main() its arguments in the ANSI code page, which mangles
 * names like "Zoë" or "£". Fetch the UTF-16 command line instead and
 * convert everything to UTF-8, which is what the data files hold, and make
 * the console print UTF-8. */
static char *narrow(const wchar_t *w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = n > 0 ? malloc((size_t)n) : NULL;
    if (s)
        WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}

int main(void)
{
    SetConsoleOutputCP(CP_UTF8);
    int argc;
    wchar_t **wargv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!wargv)
        return fail("reading the command line", WT_ERR_NOMEM);
    char **argv = calloc((size_t)argc + 1, sizeof *argv);
    bool ok = argv != NULL;
    for (int i = 0; ok && i < argc; i++)
        ok = (argv[i] = narrow(wargv[i])) != NULL;
    LocalFree(wargv);

    const wchar_t *wenv = _wgetenv(L"BOOKR_DATA");
    char *env = wenv ? narrow(wenv) : NULL;
    int rc = ok ? run(argc, argv, env) : fail("reading the command line", WT_ERR_NOMEM);

    free(env);
    for (int i = 0; argv && i < argc; i++)
        free(argv[i]);
    free(argv);
    return rc;
}
#else
int main(int argc, char **argv)
{
    return run(argc, argv, getenv("BOOKR_DATA"));
}
#endif
