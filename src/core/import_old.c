/* Bookr - import from the original program's customers.dat and
 * ticket.dat. See import_old.h for the layouts. */
#include "import_old.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fsutil.h"
#include "strutil.h"

/* 0x80-0x9F in Windows-1252; 0 = unused (kept as '?'). */
static const uint16_t k_cp1252_hi[32] = {
    0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178};

void wt_cp1252_to_utf8(const char *in, size_t len, char *out)
{
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned c = (unsigned char)in[i];
        if (c == 0)
            break;
        if (c >= 0x80 && c < 0xA0)
            c = k_cp1252_hi[c - 0x80] ? k_cp1252_hi[c - 0x80] : '?';
        if (c < 0x80) {
            out[o++] = (char)c;
        } else if (c < 0x800) {
            out[o++] = (char)(0xC0 | (c >> 6));
            out[o++] = (char)(0x80 | (c & 0x3F));
        } else {
            out[o++] = (char)(0xE0 | (c >> 12));
            out[o++] = (char)(0x80 | ((c >> 6) & 0x3F));
            out[o++] = (char)(0x80 | (c & 0x3F));
        }
    }
    out[o] = '\0';
}

typedef struct {
    char *data;
    size_t len;
} blob;

static wt_status read_all(const char *path, blob *b)
{
    FILE *f = wt_fopen(path, "rb");
    if (!f)
        return WT_ERR_IO;
    size_t cap = 1 << 16, n = 0;
    char *p = malloc(cap);
    wt_status st = WT_OK;
    while (p) {
        if (n == cap) {
            char *q = realloc(p, cap * 2);
            if (!q) {
                free(p);
                p = NULL;
                break;
            }
            p = q;
            cap *= 2;
        }
        size_t got = fread(p + n, 1, cap - n, f);
        n += got;
        if (got == 0) {
            if (ferror(f))
                st = WT_ERR_IO;
            break;
        }
    }
    fclose(f);
    if (!p)
        return WT_ERR_NOMEM;
    if (st != WT_OK) {
        free(p);
        return st;
    }
    b->data = p;
    b->len = n;
    return WT_OK;
}

/* Field [from, to) of a record, converted and trimmed. */
static void field(const char *rec, size_t reclen, size_t from, size_t to, char *out, size_t outsz)
{
    char buf[3 * 300 + 1];
    if (from >= reclen) {
        out[0] = '\0';
        return;
    }
    if (to > reclen)
        to = reclen;
    if (to - from > 300)
        to = from + 300;
    wt_cp1252_to_utf8(rec + from, to - from, buf);
    wt_strcpy(out, outsz, wt_trim(buf));
}

static bool parse_u32(const char *s, uint32_t *out)
{
    if (!*s || strlen(s) > 9)
        return false;
    for (const char *p = s; *p; p++)
        if (!isdigit((unsigned char)*p))
            return false;
    *out = (uint32_t)strtoul(s, NULL, 10);
    return true;
}

/* "dd/mm/yy" (+ optional "HH.MM"). Blank -> unset, true. */
static bool parse_when(const char *s, wt_date *d, int *minutes)
{
    memset(d, 0, sizeof *d);
    if (minutes)
        *minutes = -1;
    if (!*s)
        return true;
    int dd, mm, yy, h, mi;
    char extra;
    int n = sscanf(s, "%2d/%2d/%2d%2d.%2d%c", &dd, &mm, &yy, &h, &mi, &extra);
    if (n != 3 && n != 5)
        return false;
    d->year = 2000 + yy;
    d->month = mm;
    d->day = dd;
    if (!wt_date_valid(*d))
        return false;
    if (n == 5 && minutes && h >= 0 && h < 24 && mi >= 0 && mi < 60)
        *minutes = h * 60 + mi;
    return true;
}

static bool parse_money(const char *s, wt_cents *out)
{
    *out = 0;
    if (!*s)
        return true;
    int64_t v;
    if (wt_parse_fixed2(s, &v) != WT_OK)
        return false;
    *out = v;
    return true;
}

/* Next CR LF separated record; false at the end. */
static bool next_record(const blob *b, size_t *pos, const char **rec, size_t *len)
{
    while (*pos < b->len) {
        size_t start = *pos, end = start;
        while (end < b->len && !(b->data[end] == '\r' && end + 1 < b->len && b->data[end + 1] == '\n'))
            end++;
        *pos = end < b->len ? end + 2 : end;
        if (end > start) {
            *rec = b->data + start;
            *len = end - start;
            return true;
        }
    }
    return false;
}

static void problem(wt_import_result *r, const char *file, size_t rec, const char *msg)
{
    r->bad_file = file;
    r->bad_record = rec;
    snprintf(r->problem, sizeof r->problem, "%s", msg);
}

typedef struct {
    wt_customer c;
    bool blank;    /* no name in the file */
    bool used;     /* referred to by a ticket */
} new_cust;

static new_cust *find_new(new_cust *v, size_t n, uint32_t number)
{
    for (size_t i = 0; i < n; i++)
        if (v[i].c.number == number)
            return &v[i];
    return NULL;
}

/* A customer made earlier in this import for tickets with no customer
 * number, matched on the name (ignoring case). */
static new_cust *find_by_name(new_cust *v, size_t n, const char *name)
{
    for (size_t i = 0; i < n; i++) {
        if (v[i].c.number != 0)
            continue;
        const char *a = v[i].c.name, *b = name;
        while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b))
            a++, b++;
        if (!*a && !*b)
            return &v[i];
    }
    return NULL;
}

/* Notes: line breaks are CR 0x02 (or a lone CR); trailing blanks dropped. */
static void notes_field(const char *rec, size_t len, size_t from, char *out, size_t outsz)
{
    out[0] = '\0';
    if (from >= len)
        return;
    size_t n = len - from;
    char *tmp = malloc(n + 1), *utf = malloc(3 * n + 1);
    if (!tmp || !utf) {
        free(tmp);
        free(utf);
        return;
    }
    size_t o = 0;
    for (size_t i = from; i < len; i++) {
        char ch = rec[i];
        if (ch == '\r') {
            tmp[o++] = '\n';
            if (i + 1 < len && rec[i + 1] == '\x02')
                i++;
        } else if (ch == '\x02' || ch == '\n') {
            tmp[o++] = '\n';
        } else if ((unsigned char)ch >= 0x20 || ch == '\t') {
            tmp[o++] = ch;
        }
    }
    wt_cp1252_to_utf8(tmp, o, utf);
    /* trim each line's trailing blanks and the text's ends */
    size_t w = 0, line_start = 0;
    for (size_t i = 0;; i++) {
        char ch = utf[i];
        if (ch == '\n' || ch == '\0') {
            size_t e = w;
            while (e > line_start && utf[e - 1] == ' ')
                e--;
            w = e;
            if (ch == '\0')
                break;
            utf[w++] = '\n';
            line_start = w;
        } else {
            utf[w++] = ch;
        }
    }
    utf[w] = '\0';
    wt_strcpy(out, outsz, wt_trim(utf));
    free(tmp);
    free(utf);
}

wt_status wt_import_old(wt_db *db, const char *customers_path, const char *tickets_path,
                        wt_import_result *r)
{
    memset(r, 0, sizeof *r);
    blob cb = {0}, tb = {0};
    new_cust *nc = NULL;
    wt_ticket *nt = NULL;
    size_t nnc = 0, nnt = 0;
    size_t good_customers = 0, good_tickets = 0;
    wt_status st = WT_OK;

    if (customers_path && (st = read_all(customers_path, &cb)) != WT_OK) {
        problem(r, customers_path, 0, "The customers file could not be read.");
        goto out;
    }
    if (tickets_path && (st = read_all(tickets_path, &tb)) != WT_OK) {
        problem(r, tickets_path, 0, "The tickets file could not be read.");
        goto out;
    }

    /* ---- customers ---- */
    {
        size_t pos = 0, recno = 0, len;
        const char *rec;
        /* a customer record is at least 48 bytes and a ticket 219, so this
         * is room for every customer, including ones made from tickets */
        nc = calloc(cb.len / 48 + tb.len / 219 + 2, sizeof *nc);
        if (!nc) {
            st = WT_ERR_NOMEM;
            goto out;
        }
        while (cb.data && next_record(&cb, &pos, &rec, &len)) {
            recno++;
            char num[16], name[61], phones[3 * 28 + 1];
            field(rec, len, 2, 10, num, sizeof num);
            field(rec, len, 16, 46, name, sizeof name);
            field(rec, len, 46, 74, phones, sizeof phones);
            uint32_t n;
            if (len < 46 || !parse_u32(num, &n) || n == 0) {
                if (!r->bad_records++)
                    problem(r, customers_path, recno,
                            "This doesn't look like a customers.dat record from the old "
                            "WorkTracer.");
                continue;
            }
            if (find_new(nc, nnc, n)) { /* the same number again: keep the first */
                r->skipped_customers++;
                continue;
            }
            good_customers++;
            new_cust *x = &nc[nnc++];
            x->c.number = n;
            x->blank = name[0] == '\0';
            WT_SET(x->c.name, x->blank ? "(no name)" : name);
            if (strlen(phones) < sizeof x->c.phone) {
                WT_SET(x->c.phone, phones);
            } else {
                char *slash = strchr(phones, '/');
                if (slash) {
                    *slash = '\0';
                    WT_SET(x->c.phone, wt_trim(phones));
                    WT_SET(x->c.mobile, wt_trim(slash + 1));
                } else {
                    WT_SET(x->c.phone, phones);
                }
            }
        }
    }

    /* ---- tickets ---- */
    {
        size_t pos = 0, recno = 0, len;
        const char *rec;
        nt = calloc(tb.len / 219 + 1, sizeof *nt);
        if (!nt) {
            st = WT_ERR_NOMEM;
            goto out;
        }
        while (tb.data && next_record(&tb, &pos, &rec, &len)) {
            recno++;
            char num[16], cust[16], cname[61], in[32], coll[32], closed[32];
            char fault[3 * 40 + 1], make[3 * 35 + 1], model[3 * 35 + 1], total[16], dep[16];
            field(rec, len, 6, 14, num, sizeof num);
            field(rec, len, 14, 22, cust, sizeof cust);
            field(rec, len, 28, 58, cname, sizeof cname);
            field(rec, len, 58, 71, in, sizeof in);
            field(rec, len, 71, 84, coll, sizeof coll);
            field(rec, len, 84, 97, closed, sizeof closed);
            field(rec, len, 97, 137, fault, sizeof fault);
            field(rec, len, 137, 172, make, sizeof make);
            field(rec, len, 172, 207, model, sizeof model);
            field(rec, len, 207, 217, total, sizeof total);
            field(rec, len, 217, 227, dep, sizeof dep);

            wt_ticket *t = &nt[nnt];
            wt_ticket_init(t);
            nnt++;
            uint32_t tn, cn;
            wt_cents tot, depo;
            if (len < 217 || !parse_u32(num, &tn) || tn == 0 || !parse_u32(cust, &cn) ||
                !parse_when(in, &t->received, &t->received_time) || !wt_date_is_set(t->received) ||
                !parse_when(coll, &t->collect_date, &t->collect_time) ||
                !parse_when(closed, &t->closed_on, NULL) || !parse_money(total, &tot) ||
                !parse_money(dep, &depo) || tot < 0 || depo < 0) {
                if (!r->bad_records++)
                    problem(r, tickets_path, recno,
                            "This doesn't look like a ticket.dat record from the old "
                            "WorkTracer.");
                wt_ticket_free(t);
                nnt--;
                continue;
            }
            snprintf(t->number, sizeof t->number, "%08u", (unsigned)tn);
            t->customer_no = cn; /* 0: none in the file; given one below */
            bool dup = false;
            for (size_t i = 0; i + 1 < nnt && !dup; i++)
                dup = strcmp(nt[i].number, t->number) == 0;
            if (dup) { /* the same number again: keep the first */
                r->skipped_tickets++;
                wt_ticket_free(t);
                nnt--;
                continue;
            }
            good_tickets++;
            WT_SET(t->description, fault[0] ? fault : "(no description)");
            WT_SET(t->manufacturer, make);
            WT_SET(t->model, model);
            notes_field(rec, len, 227, t->work_required, sizeof t->work_required);
            t->deposit = depo;
            if (depo > 0)
                WT_SET(t->deposit_method, "Imported");
            if (len > 4 && rec[4] == '1') {
                t->closed = t->completed = t->collected = true;
                if (!wt_date_is_set(t->closed_on))
                    t->closed_on = t->received;
                WT_SET(t->payment_method, "Imported");
            } else {
                memset(&t->closed_on, 0, sizeof t->closed_on);
            }
            t->estimate = tot; /* the old total, as an estimated cost */

            /* its customer: in the file, or made from the name on the ticket */
            const char *who = cname[0] ? cname : "(no name)";
            new_cust *x = cn ? find_new(nc, nnc, cn) : find_by_name(nc, nnc, who);
            if (x && cn == 0) {
                t->customer_no = 0x80000000u | (uint32_t)(x - nc);
            } else if (x) {
                x->used = true;
                if (x->blank && cname[0]) {
                    WT_SET(x->c.name, cname);
                    x->blank = false;
                }
            } else {
                x = &nc[nnc++];
                memset(x, 0, sizeof *x);
                x->c.number = cn;
                x->used = true;
                WT_SET(x->c.name, cname[0] ? cname : "(no name)");
                if (cn == 0)
                    t->customer_no = 0x80000000u | (uint32_t)(nnc - 1);
            }
        }
    }

    /* Tickets with no customer number: number their customers after the
     * highest one in use. */
    {
        uint32_t top = 0;
        for (size_t i = 0; i < nnc; i++)
            if (nc[i].c.number > top)
                top = nc[i].c.number;
        for (size_t i = 0; i < nnc; i++)
            if (nc[i].c.number == 0)
                nc[i].c.number = ++top;
        for (size_t i = 0; i < nnt; i++)
            if (nt[i].customer_no & 0x80000000u)
                nt[i].customer_no = nc[nt[i].customer_no & 0x7fffffffu].c.number;
    }

    /* A file with nothing usable in it isn't an old WorkTracer file. */
    if ((cb.data && cb.len && !good_customers) || (tb.data && tb.len && !good_tickets)) {
        if (!r->problem[0])
            problem(r, cb.data && !good_customers ? customers_path : tickets_path, 0,
                    "There are no records in it that the old WorkTracer could have written.");
        st = WT_ERR_PARSE;
        goto out;
    }

    /* ---- replace what is here ---- */
    r->removed_customers = db->ncustomers;
    r->removed_tickets = db->ntickets;
    if ((st = wt_db_reset(db, true, true)) != WT_OK)
        goto out;
    for (size_t i = 0; i < nnc; i++) {
        new_cust *x = &nc[i];
        if (x->blank && !x->used)
            continue; /* an empty slot in the old file */
        st = wt_db_add_customer(db, &x->c);
        if (st == WT_ERR_INVALID || st == WT_ERR_DUPLICATE) {
            r->bad_records++;
            continue;
        }
        if (st != WT_OK)
            goto out;
        r->customers++;
    }
    for (size_t i = 0; i < nnt; i++) {
        wt_ticket *t = &nt[i];
        bool closed = t->closed;
        st = wt_db_add_ticket(db, t);
        if (st == WT_ERR_INVALID || st == WT_ERR_DUPLICATE || st == WT_ERR_NOT_FOUND) {
            r->bad_records++;
            continue;
        }
        if (st != WT_OK)
            goto out;
        r->tickets++;
        if (closed)
            r->closed++;
    }
    st = WT_OK;

out:
    if (nt) {
        for (size_t i = 0; i < nnt; i++)
            wt_ticket_free(&nt[i]);
        free(nt);
    }
    free(nc);
    free(cb.data);
    free(tb.data);
    return st;
}
