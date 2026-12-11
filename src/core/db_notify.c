/* Bookr - the notification log (notifications.tsv) and building a
 * ticket's message. */
#include "db_priv.h"

#include "money.h"
#include "strutil.h"
#include "tsv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* number, date, time, ticket, customer, kind, method */
wt_status wtp_note_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 7)
        return WT_ERR_PARSE;
    wt_notification e = {0};
    char *end;
    unsigned long num = strtoul(f[0], &end, 10), cust;
    long t = strtol(f[2], NULL, 10);
    if (*end || num == 0 || wt_date_parse(f[1], &e.date) != WT_OK || t < 0 ||
        t >= 1440 || !WT_SET(e.ticket_no, f[3]) || !wt_note_kind_parse(f[5], &e.kind) ||
        !wt_note_method_parse(f[6], &e.method))
        return WT_ERR_PARSE;
    cust = strtoul(f[4], &end, 10);
    if (*end)
        return WT_ERR_PARSE;
    e.number = (uint32_t)num;
    e.time = (int)t;
    e.customer_no = (uint32_t)cust;
    wt_status st = wtp_grow((void **)&db->notes, &db->capnotes, db->nnotes + 1, sizeof *db->notes);
    if (st == WT_OK)
        db->notes[db->nnotes++] = e;
    return st;
}

wt_status wtp_save_notes(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-notifications", WT_FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->nnotes; i++) {
        const wt_notification *e = &db->notes[i];
        char num[12], date[11], time[8], cust[12];
        snprintf(num, sizeof num, "%lu", (unsigned long)e->number);
        wt_date_format(e->date, date);
        snprintf(time, sizeof time, "%d", e->time);
        snprintf(cust, sizeof cust, "%lu", (unsigned long)e->customer_no);
        const char *row[] = {num, date, time, e->ticket_no, cust, wt_note_kind_key(e->kind),
                             wt_note_method_key(e->method)};
        st = wt_tsv_write_row(fp, row, 7);
    }
    return st;
}

wt_status wt_db_log_notification(wt_db *db, const char *ticket_no, wt_note_kind kind,
                                 wt_note_method method)
{
    const wt_ticket *t = wt_db_ticket(db, ticket_no);
    if (!t)
        return WT_ERR_NOT_FOUND;
    if (kind >= WT_NOTE_KIND_COUNT || method >= WT_NOTE_METHOD_COUNT)
        return WT_ERR_INVALID;
    wt_notification e = {0};
    for (size_t i = 0; i < db->nnotes; i++)
        if (db->notes[i].number > e.number)
            e.number = db->notes[i].number;
    e.number++;
    e.date = wt_date_today();
    e.time = wt_time_now();
    WT_SET(e.ticket_no, t->number);
    e.customer_no = t->customer_no;
    e.kind = kind;
    e.method = method;
    wt_status st = wtp_grow((void **)&db->notes, &db->capnotes, db->nnotes + 1, sizeof *db->notes);
    if (st == WT_OK)
        db->notes[db->nnotes++] = e;
    return st;
}

const wt_notification *wt_db_last_notification(const wt_db *db, const char *ticket_no)
{
    const wt_notification *last = NULL;
    for (size_t i = 0; i < db->nnotes; i++)
        if (strcmp(db->notes[i].ticket_no, ticket_no) == 0)
            last = &db->notes[i];
    return last;
}

wt_status wt_db_note_message(const wt_db *db, const char *ticket_no, wt_note_kind kind,
                             char *out, size_t size)
{
    const wt_ticket *t = wt_db_ticket((wt_db *)db, ticket_no);
    if (!t)
        return WT_ERR_NOT_FOUND;
    const wt_customer *c = wt_db_customer((wt_db *)db, t->customer_no);
    const wt_settings *s = &db->settings;
    char item[80], bal[40], amt[24];
    if (t->manufacturer[0] || t->model[0])
        snprintf(item, sizeof item, "%s%s%s", t->manufacturer,
                 t->manufacturer[0] && t->model[0] ? " " : "", t->model);
    else
        wt_strcpy(item, sizeof item, t->description);
    wt_totals tot = wt_ticket_totals(t, s->tax_rate_bp);
    wt_cents owed = tot.balance - wt_db_ticket_paid(db, t->number);
    if (owed < 0)
        owed = 0;
    wt_format_fixed2(owed, amt);
    snprintf(bal, sizeof bal, "%s%s", s->currency, amt);
    wt_note_fields f = {c ? c->name : "", t->number, item, t->status[0] ? t->status : "in progress",
                        bal, s->shop_name, s->shop_phone};
    const char *tmpl = kind == WT_NOTE_READY ? s->notify_ready : s->notify_update;
    wt_note_fill(tmpl, &f, out, size);
    wt_trim(out); /* an empty {shop_phone} at the end leaves a space */
    return WT_OK;
}
