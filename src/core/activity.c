/* Bookr - the activity log. See activity.h.
 *
 * The "what" column:
 *   new        booked in (field "sale" for a counter sale)
 *   deleted    the ticket was deleted
 *   set        field changed from old to new (see k_fields; money in cents,
 *              dates as YYYY-MM-DD, times as minutes, yes/no for ticks;
 *              the device password is never written, only that it changed)
 *   customer   moved to another customer: old and new are their names
 *   charge+    charge added: new = description, field = amount in cents
 *   charge-    charge removed: the same
 *   note+      note added: new = the note
 *   note-      note deleted: old = the note
 *   note~      note changed: old -> new
 *   checklist  booking-in checklist changed: old and new letters (booking.h)
 *   approval   the customer's answer to the estimate: field = price in cents,
 *              old = "waiting", "approved", "declined" or "cleared",
 *              new = who, and how
 *   notified   the customer was notified: field = what about, new = how
 *              (the keys in notify.h)
 *   closed     closed: new = payment method, field = total in cents
 *   reopened   reopened
 *   payment+   payment taken: new = method, field = amount in cents
 *   payment-   payment cancelled: the same */
#include "activity.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "booking.h"
#include "i18n.h"
#include "strutil.h"
#include "tsv.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#define F_ACTIVITY "activity.tsv"

typedef enum { T_TEXT, T_SECRET, T_MONEY, T_DATE, T_TIME, T_BOOL } field_type;

static const struct {
    const char *key;
    const char *label;
    field_type type;
    size_t offset;
} k_fields[] = {
    {"manufacturer", TR_NOOP("Manufacturer"), T_TEXT, offsetof(wt_ticket, manufacturer)},
    {"model", TR_NOOP("Model"), T_TEXT, offsetof(wt_ticket, model)},
    {"serial", TR_NOOP("Serial number"), T_TEXT, offsetof(wt_ticket, serial)},
    {"password", TR_NOOP("Password"), T_SECRET, offsetof(wt_ticket, device_password)},
    {"description", TR_NOOP("Brief description"), T_TEXT, offsetof(wt_ticket, description)},
    {"work", TR_NOOP("Work required"), T_TEXT, offsetof(wt_ticket, work_required)},
    {"status", TR_NOOP("Status"), T_TEXT, offsetof(wt_ticket, status)},
    {"priority", TR_NOOP("Priority"), T_BOOL, offsetof(wt_ticket, priority)},
    {"completed", TR_NOOP("Work complete"), T_BOOL, offsetof(wt_ticket, completed)},
    {"collect_date", TR_NOOP("Collect on"), T_DATE, offsetof(wt_ticket, collect_date)},
    {"collect_time", TR_NOOP("Collection time"), T_TIME, offsetof(wt_ticket, collect_time)},
    {"collected", TR_NOOP("Collected"), T_BOOL, offsetof(wt_ticket, collected)},
    {"estimate", TR_NOOP("Estimated cost"), T_MONEY, offsetof(wt_ticket, estimate)},
    {"deposit", TR_NOOP("Deposit"), T_MONEY, offsetof(wt_ticket, deposit)},
    {"deposit_method", TR_NOOP("Deposit method"), T_TEXT, offsetof(wt_ticket, deposit_method)},
    {"discount", TR_NOOP("Discount"), T_MONEY, offsetof(wt_ticket, discount)},
    {"condition", TR_NOOP("Existing damage"), T_TEXT, offsetof(wt_ticket, condition)},
};

/* ------------------------------------------------------------ snapshot */

static uint32_t last_note(const wt_db *db)
{
    uint32_t last = 0;
    for (size_t i = 0; i < db->nnotes; i++)
        if (db->notes[i].number > last)
            last = db->notes[i].number;
    return last;
}

void wt_db_set_actor(wt_db *db, const char *who)
{
    WT_SET(db->actor, who ? who : "");
}

void wt_computer_name(char *out, size_t size)
{
    out[0] = '\0';
#ifdef _WIN32
    wchar_t w[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD n = MAX_COMPUTERNAME_LENGTH + 1;
    if (GetComputerNameW(w, &n) &&
        !WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)size, NULL, NULL))
        out[0] = '\0';
#else
    if (gethostname(out, size) != 0)
        out[0] = '\0';
    out[size - 1] = '\0';
#endif
}

void wtp_activity_free(wt_db *db)
{
    for (size_t i = 0; i < db->nlog_tickets; i++)
        wt_ticket_free(&db->log_tickets[i]);
    free(db->log_tickets);
    free(db->log_payments);
    db->log_tickets = NULL;
    db->log_payments = NULL;
    db->nlog_tickets = db->nlog_payments = 0;
    db->log_snapshot = false;
}

wt_status wtp_activity_snapshot(wt_db *db)
{
    wtp_activity_free(db);
    if (db->ntickets) {
        db->log_tickets = calloc(db->ntickets, sizeof *db->log_tickets);
        if (!db->log_tickets)
            return WT_ERR_NOMEM;
        for (size_t i = 0; i < db->ntickets; i++) {
            wt_status st = wt_ticket_copy(&db->log_tickets[i], &db->tickets[i]);
            db->nlog_tickets = i + 1; /* freed by wtp_activity_free either way */
            if (st != WT_OK) {
                wtp_activity_free(db);
                return st;
            }
        }
    }
    if (db->npayments) {
        db->log_payments = malloc(db->npayments * sizeof *db->log_payments);
        if (!db->log_payments) {
            wtp_activity_free(db);
            return WT_ERR_NOMEM;
        }
        memcpy(db->log_payments, db->payments, db->npayments * sizeof *db->payments);
        db->nlog_payments = db->npayments;
    }
    db->log_note = last_note(db);
    db->log_snapshot = true;
    return WT_OK;
}

/* -------------------------------------------------------------- writing */

typedef struct {
    FILE *fp;
    const wt_db *db;
    char date[11], time[6];
    wt_status st;
    size_t lines;
} writer;

static void put(writer *w, const char *ticket, const char *what, const char *field,
                const char *old_value, const char *new_value)
{
    if (w->st != WT_OK)
        return;
    const char *who = w->db->actor[0] ? w->db->actor : "Bookr";
    const char *row[] = {w->date, w->time, ticket, who, what,
                         field ? field : "", old_value ? old_value : "",
                         new_value ? new_value : ""};
    w->st = wt_tsv_write_row(w->fp, row, WT_ARRAY_LEN(row));
    w->lines++;
}

static void cents_text(wt_cents v, char out[24])
{
    snprintf(out, 24, "%lld", (long long)v);
}

static void field_value(const wt_ticket *t, size_t i, char *out, size_t size)
{
    const char *p = (const char *)t + k_fields[i].offset;
    switch (k_fields[i].type) {
    case T_TEXT:
    case T_SECRET:
        wt_strcpy(out, size, p);
        break;
    case T_MONEY: {
        wt_cents v;
        memcpy(&v, p, sizeof v);
        char b[24];
        cents_text(v, b);
        wt_strcpy(out, size, b);
        break;
    }
    case T_DATE: {
        wt_date d;
        memcpy(&d, p, sizeof d);
        char b[11] = "";
        if (wt_date_is_set(d))
            wt_date_format(d, b);
        wt_strcpy(out, size, b);
        break;
    }
    case T_TIME: {
        int m;
        memcpy(&m, p, sizeof m);
        if (m < 0)
            out[0] = '\0';
        else
            snprintf(out, size, "%d", m);
        break;
    }
    case T_BOOL: {
        bool b;
        memcpy(&b, p, sizeof b);
        wt_strcpy(out, size, b ? "yes" : "no");
        break;
    }
    }
}

static const char *customer_name(const wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->ncustomers; i++) {
        if (db->customers[i].number == number)
            return db->customers[i].name;
    }
    return "";
}

/* A charge as words, for matching and for the log. */
static void charge_text(const wt_charge *c, char *out, size_t size)
{
    if (c->kind == WT_CHARGE_LABOUR_HOURLY) {
        snprintf(out, size, "%s (%lld:%02lld)", c->description, (long long)(c->quantity / 60),
                 (long long)(c->quantity % 60));
    } else if (c->kind == WT_CHARGE_STOCK && c->quantity != 1) {
        snprintf(out, size, "%lld x %s", (long long)c->quantity, c->description);
    } else {
        wt_strcpy(out, size, c->description);
    }
}

static bool same_charge(const wt_charge *a, const wt_charge *b)
{
    return a->kind == b->kind && a->quantity == b->quantity && a->unit == b->unit &&
           a->discount_bp == b->discount_bp && strcmp(a->description, b->description) == 0 &&
           strcmp(a->stock_no, b->stock_no) == 0;
}

/* Charges in one list that the other doesn't have (as many times as they
 * are missing), logged as what. */
static void charges_missing(writer *w, const wt_ticket *t, const wt_ticket *from,
                            const wt_ticket *other, const char *what)
{
    bool *used = calloc(other->ncharges + 1, 1);
    if (!used) {
        w->st = WT_ERR_NOMEM;
        return;
    }
    for (size_t i = 0; i < from->ncharges; i++) {
        bool found = false;
        for (size_t j = 0; j < other->ncharges && !found; j++) {
            if (!used[j] && same_charge(&from->charges[i], &other->charges[j]))
                used[j] = found = true;
        }
        if (!found) {
            const wt_charge *c = &from->charges[i];
            char desc[120], amount[24] = "";
            charge_text(c, desc, sizeof desc);
            if (c->kind != WT_CHARGE_PERCENT)
                cents_text(wt_charge_amount(c), amount);
            put(w, t->number, what, amount, NULL, desc);
        }
    }
    free(used);
}

/* The notes as a list of notes: each line is one, and a line starting with a
 * space or tab belongs to the note above it. Returns the count; *out holds
 * NUL-separated notes in one block (free it). */
static size_t split_notes(const char *notes, char ***out)
{
    *out = NULL;
    size_t len = strlen(notes), n = 0, cap = 0;
    char **list = NULL;
    const char *p = notes;
    while (p < notes + len) {
        const char *e = p;
        /* one note: up to a line break that isn't followed by an indent */
        for (;;) {
            while (*e && *e != '\n')
                e++;
            if (*e == '\n' && (e[1] == ' ' || e[1] == '\t'))
                e++;
            else
                break;
        }
        size_t l = (size_t)(e - p);
        while (l && (p[l - 1] == '\r' || p[l - 1] == ' '))
            l--;
        if (l) {
            if (n == cap) {
                cap = cap ? cap * 2 : 8;
                char **g = realloc(list, cap * sizeof *g);
                if (!g)
                    break;
                list = g;
            }
            char *s = malloc(l + 1);
            if (!s)
                break;
            memcpy(s, p, l);
            s[l] = '\0';
            list[n++] = s;
        }
        p = *e ? e + 1 : e;
    }
    *out = list;
    return n;
}

static void free_list(char **list, size_t n)
{
    for (size_t i = 0; i < n; i++)
        free(list[i]);
    free(list);
}

static void notes_changed(writer *w, const wt_ticket *a, const wt_ticket *b)
{
    if (strcmp(a->notes, b->notes) == 0)
        return;
    char **was, **now;
    size_t nwas = split_notes(a->notes, &was), nnow = split_notes(b->notes, &now);
    bool *kept_was = calloc(nwas + 1, 1), *kept_now = calloc(nnow + 1, 1);
    if (!kept_was || !kept_now) {
        w->st = WT_ERR_NOMEM;
    } else {
        for (size_t i = 0; i < nwas; i++) {
            for (size_t j = 0; j < nnow; j++) {
                if (!kept_now[j] && strcmp(was[i], now[j]) == 0) {
                    kept_was[i] = kept_now[j] = true;
                    break;
                }
            }
        }
        size_t gone = 0, added = 0;
        for (size_t i = 0; i < nwas; i++)
            gone += !kept_was[i];
        for (size_t j = 0; j < nnow; j++)
            added += !kept_now[j];
        /* as many gone as added: each was changed into the next one */
        size_t i = 0, j = 0;
        if (gone == added) {
            for (; i < nwas; i++) {
                if (kept_was[i])
                    continue;
                while (kept_now[j])
                    j++;
                put(w, b->number, "note~", NULL, was[i], now[j++]);
            }
        } else {
            for (; i < nwas; i++) {
                if (!kept_was[i])
                    put(w, b->number, "note-", NULL, was[i], NULL);
            }
            for (; j < nnow; j++) {
                if (!kept_now[j])
                    put(w, b->number, "note+", NULL, NULL, now[j]);
            }
        }
    }
    free(kept_was);
    free(kept_now);
    free_list(was, nwas);
    free_list(now, nnow);
}

static const char *const k_approvals[] = {"cleared", "waiting", "approved", "declined"};

static void approval_changed(writer *w, const wt_ticket *t)
{
    char price[24] = "", who[100];
    if (t->approval != WT_APPROVAL_NONE)
        cents_text(t->approval_amount, price);
    snprintf(who, sizeof who, "%s%s%s", t->approval_by,
             t->approval_by[0] && t->approval_method[0] ? ", " : "", t->approval_method);
    put(w, t->number, "approval", price, k_approvals[t->approval], who);
}

static void ticket_changed(writer *w, const wt_ticket *a, const wt_ticket *b)
{
    const char *no = b->number;
    if (a->customer_no != b->customer_no)
        put(w, no, "customer", NULL, customer_name(w->db, a->customer_no),
            customer_name(w->db, b->customer_no));
    for (size_t i = 0; i < WT_ARRAY_LEN(k_fields); i++) {
        char x[WT_LONG_TEXT], y[WT_LONG_TEXT];
        field_value(a, i, x, sizeof x);
        field_value(b, i, y, sizeof y);
        if (strcmp(x, y) == 0)
            continue;
        if (k_fields[i].type == T_SECRET && !y[0] && b->collected &&
            w->db->settings.clear_passwords)
            continue; /* forgotten by Bookr on collection, not changed by anyone */
        if (k_fields[i].type == T_SECRET)
            put(w, no, "set", k_fields[i].key, NULL, NULL);
        else
            put(w, no, "set", k_fields[i].key, x, y);
    }
    if (strcmp(a->checklist, b->checklist) != 0)
        put(w, no, "checklist", NULL, a->checklist, b->checklist);
    if (a->approval != b->approval || a->approval_amount != b->approval_amount ||
        strcmp(a->approval_by, b->approval_by) != 0 ||
        strcmp(a->approval_method, b->approval_method) != 0)
        approval_changed(w, b);
    charges_missing(w, b, a, b, "charge-");
    charges_missing(w, b, b, a, "charge+");
    notes_changed(w, a, b);
    if (!a->closed && b->closed) {
        char total[24];
        cents_text(wt_ticket_totals(b, w->db->settings.tax_rate_bp).total, total);
        put(w, no, "closed", total, NULL, b->payment_method);
    } else if (a->closed && !b->closed) {
        put(w, no, "reopened", NULL, NULL, NULL);
    }
}

static const wt_payment *payment_by_id(const wt_payment *list, size_t n, uint32_t id)
{
    for (size_t i = 0; i < n; i++) {
        if (list[i].id == id)
            return &list[i];
    }
    return NULL;
}

wt_status wtp_activity_record(wt_db *db)
{
    if (!db->log_snapshot)
        return WT_OK;
    char *path = wt_path_join(db->dir, F_ACTIVITY);
    if (!path)
        return WT_ERR_NOMEM;
    if (db->log_cleared) {
        /* the tickets were cleared (and perhaps imported afresh): the old log
         * goes, and the import isn't logged line by line */
        wt_remove(path);
        free(path);
        db->log_cleared = false;
        return wtp_activity_snapshot(db);
    }
    bool fresh = !wt_file_exists(path);
    FILE *fp = wt_fopen(path, "ab");
    free(path);
    if (!fp)
        return WT_ERR_IO;
    writer w = {fp, db, "", "", WT_OK, 0};
    wt_date_format(wt_date_today(), w.date);
    snprintf(w.time, sizeof w.time, "%d", wt_time_now());
    if (fresh)
        w.st = wt_tsv_write_header(fp, "bookr-activity", 1);

    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *b = &db->tickets[i], *a = NULL;
        for (size_t j = 0; j < db->nlog_tickets && !a; j++) {
            if (strcmp(db->log_tickets[j].number, b->number) == 0)
                a = &db->log_tickets[j];
        }
        if (a)
            ticket_changed(&w, a, b);
        else
            put(&w, b->number, "new", b->sale ? "sale" : NULL, NULL, NULL);
    }
    for (size_t j = 0; j < db->nlog_tickets; j++) {
        const char *no = db->log_tickets[j].number;
        bool kept = false;
        for (size_t i = 0; i < db->ntickets && !kept; i++)
            kept = strcmp(db->tickets[i].number, no) == 0;
        if (!kept)
            put(&w, no, "deleted", NULL, NULL, NULL);
    }
    for (size_t i = 0; i < db->npayments; i++) {
        const wt_payment *p = &db->payments[i];
        const wt_payment *was = payment_by_id(db->log_payments, db->nlog_payments, p->id);
        char amount[24];
        cents_text(p->amount, amount);
        if (!was && !p->cancelled)
            put(&w, p->ticket, "payment+", amount, NULL, p->method);
        else if (p->cancelled && (!was || !was->cancelled))
            put(&w, p->ticket, "payment-", amount, NULL, p->method);
    }
    for (size_t i = 0; i < db->nnotes; i++) {
        const wt_notification *e = &db->notes[i];
        if (e->number > db->log_note)
            put(&w, e->ticket_no, "notified", wt_note_kind_key(e->kind), NULL,
                wt_note_method_key(e->method));
    }

    if (fclose(fp) != 0 && w.st == WT_OK)
        w.st = WT_ERR_IO;
    if (w.st != WT_OK)
        return w.st;
    /* a second save in the same session logs only what changed after this */
    return wtp_activity_snapshot(db);
}

/* -------------------------------------------------------------- reading */

typedef struct {
    const char *ticket;
    wt_activity *list;
    size_t n, cap;
} reader;

static char *dup_text(const char *s)
{
    size_t l = strlen(s);
    char *d = malloc(l + 1);
    if (d)
        memcpy(d, s, l + 1);
    return d;
}

static wt_status activity_row(const char *const *f, size_t nf, size_t line_no, void *ctx)
{
    (void)line_no;
    reader *r = ctx;
    if (nf < 8)
        return WT_OK; /* a line cut short (a crash while appending): skip it */
    char no[WT_TICKET_NO_LEN + 1];
    if (wt_ticket_normalize_no(f[2], no) != WT_OK)
        return WT_OK;
    if (r->ticket && strcmp(no, r->ticket) != 0)
        return WT_OK;
    if (r->n == r->cap) {
        size_t cap = r->cap ? r->cap * 2 : 16;
        wt_activity *g = realloc(r->list, cap * sizeof *g);
        if (!g)
            return WT_ERR_NOMEM;
        r->list = g;
        r->cap = cap;
    }
    wt_activity *a = &r->list[r->n];
    memset(a, 0, sizeof *a);
    if (wt_date_parse(f[0], &a->date) != WT_OK)
        return WT_OK;
    a->time = atoi(f[1]);
    WT_SET(a->ticket, no);
    WT_SET(a->who, f[3]);
    WT_SET(a->what, f[4]);
    WT_SET(a->field, f[5]);
    a->old_value = dup_text(f[6]);
    a->new_value = dup_text(f[7]);
    if (!a->old_value || !a->new_value) {
        free(a->old_value);
        free(a->new_value);
        return WT_ERR_NOMEM;
    }
    r->n++;
    return WT_OK;
}

wt_status wt_activity_load(const char *dir, const char *ticket, wt_activity **out, size_t *n)
{
    *out = NULL;
    *n = 0;
    char norm[WT_TICKET_NO_LEN + 1];
    reader r = {NULL, NULL, 0, 0};
    if (ticket && ticket[0]) {
        if (wt_ticket_normalize_no(ticket, norm) != WT_OK)
            return WT_ERR_INVALID;
        r.ticket = norm;
    }
    char *path = wt_path_join(dir, F_ACTIVITY);
    if (!path)
        return WT_ERR_NOMEM;
    wt_status st = wt_tsv_read(path, activity_row, &r);
    free(path);
    if (st != WT_OK) {
        wt_activity_free(r.list, r.n);
        return st;
    }
    *out = r.list;
    *n = r.n;
    return WT_OK;
}

void wt_activity_free(wt_activity *list, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        free(list[i].old_value);
        free(list[i].new_value);
    }
    free(list);
}

/* ---------------------------------------------------------------- words */

static void money_text(const wt_settings *s, const char *cents, char out[40])
{
    char *end;
    long long v = strtoll(cents, &end, 10);
    if (!cents[0] || *end) {
        out[0] = '\0';
        return;
    }
    char b[24];
    wt_format_fixed2(v, b);
    snprintf(out, 40, "%s%s", s->currency, b);
}

/* A value as shown, at most about 80 characters, line breaks as spaces. */
static void shown(const char *v, char *out, size_t size)
{
    size_t o = 0, chars = 0;
    for (const char *p = v; *p && o + 4 < size; p++) {
        if (chars >= 80) {
            memcpy(out + o, "\xE2\x80\xA6", 3); /* … */
            o += 3;
            break;
        }
        char c = *p == '\r' || *p == '\n' || *p == '\t' ? ' ' : *p;
        if (c == ' ' && o && out[o - 1] == ' ')
            continue;
        out[o++] = c;
        if (((unsigned char)c & 0xC0) != 0x80)
            chars++;
    }
    out[o] = '\0';
}

static void value_text(const wt_settings *s, field_type type, const char *v, char *out,
                       size_t size)
{
    if (!v[0]) {
        wt_strcpy(out, size, TR("(blank)"));
        return;
    }
    switch (type) {
    case T_MONEY: {
        char m[40];
        money_text(s, v, m);
        wt_strcpy(out, size, m);
        break;
    }
    case T_DATE: {
        wt_date d;
        char b[11];
        if (wt_date_parse(v, &d) == WT_OK) {
            /* the order the shop writes dates in, with the full year */
            if (s->date_order == WT_DATE_MDY)
                snprintf(b, sizeof b, "%02d/%02d/%04d", d.month, d.day, d.year);
            else
                snprintf(b, sizeof b, "%02d/%02d/%04d", d.day, d.month, d.year);
            wt_strcpy(out, size, b);
        } else {
            wt_strcpy(out, size, v);
        }
        break;
    }
    case T_TIME: {
        char t[6];
        wt_time_format(atoi(v), t);
        wt_strcpy(out, size, t);
        break;
    }
    default:
        shown(v, out, size);
        break;
    }
}

/* "Booking-in checklist: Buttons: Fault, Flash: Works", the changed items. */
static void checklist_text(const char *was, const char *now, char *out, size_t size)
{
    char list[900] = "";
    size_t len = 0;
    for (size_t i = 0; i < WT_CHECK_COUNT; i++) {
        wt_check_answer a = wt_check_get(now, i);
        if (a == wt_check_get(was, i))
            continue;
        int n = snprintf(list + len, sizeof list - len, "%s%s: %s", len ? ", " : "",
                         TR(wt_check_items[i]),
                         a == WT_CHECK_BLANK ? TR("(blank)") : TR(wt_check_answer_label(a)));
        if (n < 0 || (size_t)n >= sizeof list - len) {
            list[len] = '\0';
            break;
        }
        len += (size_t)n;
    }
    snprintf(out, size, TR("Booking-in checklist: %s"), list);
}

void wt_activity_text(const wt_activity *a, const wt_settings *s, char *out, size_t size)
{
    const char *o = a->old_value ? a->old_value : "", *n = a->new_value ? a->new_value : "";
    char x[400], y[400], m[40];
    const char *w = a->what;
    if (strcmp(w, "new") == 0) {
        wt_strcpy(out, size, strcmp(a->field, "sale") == 0 ? TR("Sale") : TR("Booked in"));
    } else if (strcmp(w, "deleted") == 0) {
        wt_strcpy(out, size, TR("Ticket deleted"));
    } else if (strcmp(w, "customer") == 0) {
        value_text(s, T_TEXT, o, x, sizeof x);
        value_text(s, T_TEXT, n, y, sizeof y);
        snprintf(out, size, TR("Customer: %s \xE2\x86\x92 %s"), x, y);
    } else if (strcmp(w, "set") == 0) {
        size_t i = 0;
        while (i < WT_ARRAY_LEN(k_fields) && strcmp(k_fields[i].key, a->field) != 0)
            i++;
        if (i == WT_ARRAY_LEN(k_fields)) {
            snprintf(out, size, "%s: %s \xE2\x86\x92 %s", a->field, o, n);
            return;
        }
        const char *label = TR(k_fields[i].label);
        if (strcmp(a->field, "serial") == 0 && s->serial_label[0])
            label = s->serial_label;
        else if (strcmp(a->field, "collect_date") == 0 && s->collect_label[0])
            label = s->collect_label;
        bool yes = strcmp(n, "yes") == 0;
        switch (k_fields[i].type) {
        case T_SECRET:
            snprintf(out, size, TR("%s changed"), label);
            break;
        case T_BOOL:
            if (strcmp(a->field, "completed") == 0)
                wt_strcpy(out, size, yes ? TR("Marked work complete") : TR("Work complete unticked"));
            else if (strcmp(a->field, "priority") == 0)
                wt_strcpy(out, size, yes ? TR("Marked as priority") : TR("Priority removed"));
            else
                wt_strcpy(out, size, yes ? TR("Marked collected") : TR("Collected unticked"));
            break;
        default:
            value_text(s, k_fields[i].type, o, x, sizeof x);
            value_text(s, k_fields[i].type, n, y, sizeof y);
            snprintf(out, size, "%s: %s \xE2\x86\x92 %s", label, x, y);
            break;
        }
    } else if (strcmp(w, "checklist") == 0) {
        checklist_text(o, n, out, size);
    } else if (strcmp(w, "approval") == 0) {
        money_text(s, a->field, m);
        shown(n, x, sizeof x);
        if (strcmp(o, "approved") == 0)
            snprintf(out, size, TR("Estimate approved: %s, %s"), m, x);
        else if (strcmp(o, "declined") == 0)
            snprintf(out, size, TR("Estimate declined: %s, %s"), m, x);
        else if (strcmp(o, "waiting") == 0)
            snprintf(out, size, TR("Asked the customer to approve %s"), m);
        else
            wt_strcpy(out, size, TR("Estimate approval cleared"));
    } else if (strcmp(w, "charge+") == 0 || strcmp(w, "charge-") == 0) {
        shown(n, x, sizeof x);
        money_text(s, a->field, m);
        snprintf(out, size, w[6] == '+' ? TR("Charge added: %s %s") : TR("Charge removed: %s %s"),
                 x, m);
    } else if (strcmp(w, "note+") == 0) {
        shown(n, x, sizeof x);
        snprintf(out, size, TR("Note added: %s"), x);
    } else if (strcmp(w, "note-") == 0) {
        shown(o, x, sizeof x);
        snprintf(out, size, TR("Note deleted: %s"), x);
    } else if (strcmp(w, "note~") == 0) {
        shown(o, x, sizeof x);
        shown(n, y, sizeof y);
        snprintf(out, size, TR("Note changed: %s \xE2\x86\x92 %s"), x, y);
    } else if (strcmp(w, "notified") == 0) {
        wt_note_kind k;
        wt_note_method by;
        const char *about = wt_note_kind_parse(a->field, &k) ? wt_note_kind_label(k) : a->field;
        const char *how = wt_note_method_parse(n, &by) ? wt_note_method_label(by) : n;
        snprintf(out, size, TR("Customer notified: %s (%s)"), TR(about), TR(how));
    } else if (strcmp(w, "closed") == 0) {
        money_text(s, a->field, m);
        snprintf(out, size, TR("Ticket closed: %s, %s"), m, n);
    } else if (strcmp(w, "reopened") == 0) {
        wt_strcpy(out, size, TR("Ticket reopened"));
    } else if (strcmp(w, "payment+") == 0 || strcmp(w, "payment-") == 0) {
        money_text(s, a->field, m);
        snprintf(out, size, w[7] == '+' ? TR("Payment taken: %s, %s") : TR("Payment cancelled: %s, %s"),
                 m, n);
    } else {
        snprintf(out, size, "%s %s %s %s", w, a->field, o, n);
    }
    /* trailing ", " when a method is blank */
    size_t l = strlen(out);
    if (l >= 2 && strcmp(out + l - 2, ", ") == 0)
        out[l - 2] = '\0';
}

/* ------------------------------------------------------------- counters */

bool wt_ticket_booked_later(const wt_ticket *a, const wt_ticket *b)
{
    int c = wt_date_compare(a->received, b->received);
    if (c != 0)
        return c > 0;
    if (a->received_time != b->received_time)
        return a->received_time > b->received_time;
    return strcmp(a->number, b->number) > 0;
}

void wt_ticket_counts_get(const wt_db *db, const char *dir, wt_date today, wt_ticket_counts *out)
{
    memset(out, 0, sizeof *out);
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (t->sale)
            continue;
        out->in_progress += wt_ticket_in_progress(t);
        out->booked_today += wt_date_compare(t->received, today) == 0;
        if (!out->last || wt_ticket_booked_later(t, out->last))
            out->last = t;
    }
    wt_activity *log = NULL;
    size_t n = 0;
    if (wt_activity_load(dir, NULL, &log, &n) != WT_OK)
        return;
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (!t->completed || t->sale)
            continue;
        for (size_t j = n; j-- > 0;) { /* newest first: the last time it was ticked */
            const wt_activity *a = &log[j];
            if (strcmp(a->ticket, t->number) != 0 || strcmp(a->field, "completed") != 0)
                continue;
            out->completed_today += strcmp(a->new_value, "yes") == 0 && wt_date_compare(a->date, today) == 0;
            break;
        }
    }
    wt_activity_free(log, n);
}
