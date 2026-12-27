#include "weblink.h"

#include "fsutil.h"
#include "strutil.h"

#include <stdlib.h>
#include <string.h>

#define NOTES_MAX 999 /* the length prefix is 3 digits */

/* Copy s into out (cap bytes incl. NUL) with CR/LF/TAB flattened to spaces,
 * cut to at most max bytes on a UTF-8 boundary. Returns the byte length. */
static size_t flatten(const char *s, char *out, size_t max)
{
    size_t n = strlen(s);
    if (n > max) {
        n = max;
        while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80)
            n--;
    }
    for (size_t i = 0; i < n; i++)
        out[i] = (s[i] == '\r' || s[i] == '\n' || s[i] == '\t') ? ' ' : s[i];
    out[n] = '\0';
    return n;
}

static int put_field(FILE *fp, const char *s, size_t width)
{
    char tmp[256];
    size_t n = flatten(s, tmp, width < sizeof tmp ? width : sizeof tmp - 1);
    if (fputs(tmp, fp) < 0)
        return -1;
    for (; n < width; n++) {
        if (fputc(' ', fp) == EOF)
            return -1;
    }
    return 0;
}

/* Right-aligned (numbers). Values wider than the field are cut. */
static int put_right(FILE *fp, const char *s, size_t width)
{
    size_t n = strlen(s);
    if (n >= width)
        return put_field(fp, s, width);
    for (; n < width; n++) {
        if (fputc(' ', fp) == EOF)
            return -1;
    }
    return fputs(s, fp) < 0 ? -1 : 0;
}

static const wt_customer *owner(const wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->ncustomers; i++) {
        if (db->customers[i].number == number)
            return &db->customers[i];
    }
    return NULL;
}

wt_status wt_weblink_write_record(FILE *fp, const wt_db *db, const wt_ticket *t)
{
    const wt_settings *s = &db->settings;
    const wt_customer *c = owner(db, t->customer_no);

    char notes[NOTES_MAX + 1];
    size_t nlen = flatten(t->notes, notes, NOTES_MAX);

    char received[9], cdate[9], ctime[9] = "", total[24], tel[5];
    wt_date_format_short(t->received, s->date_order, received);
    wt_date_format_short(t->collect_date, s->date_order, cdate);
    if (wt_date_is_set(t->collect_date))
        wt_time_format(t->collect_time, ctime);

    wt_totals tot = wt_ticket_totals(t, s->tax_rate_bp);
    wt_format_fixed2(tot.total, total);

    /* result.php refuses a blank tel field, so tickets without a phone
     * number simply cannot be looked up online. */
    if (!c || !(wt_last_digits(c->phone, 4, tel) || wt_last_digits(c->mobile, 4, tel)))
        memcpy(tel, "    ", 5);

    int bad = fprintf(fp, "%03u", (unsigned)nlen) < 0;
    bad = bad || put_field(fp, t->number, 8);
    bad = bad || put_field(fp, received, 8);
    bad = bad || put_right(fp, total, 10);
    bad = bad || put_field(fp, c ? c->name : "", 30);
    bad = bad || put_field(fp, t->description, 40);
    bad = bad || put_field(fp, t->serial, 20);
    /* a closed ticket shows as closed, whatever its last status was */
    const char *status = !t->closed ? t->status : t->collected ? "Collected" : "Closed";
    /* the page's field holds 20: a whole phrase rather than one cut short */
    if (wt_strcasecmp(status, "Beyond Economical Repair") == 0)
        status = "Beyond Econ. Repair";
    bad = bad || put_field(fp, status, 20);
    bad = bad || put_field(fp, cdate, 8);
    bad = bad || put_field(fp, ctime, 8);
    bad = bad || put_field(fp, tel, 4);
    bad = bad || put_field(fp, t->collected ? s->collected_label : s->collect_label, 20);
    bad = bad || fputs(notes, fp) < 0;
    /* Bookr addition: the estimated cost, as "E" and 10 bytes right
     * aligned, only when there is one */
    if (t->estimate > 0) {
        char est[24];
        wt_format_fixed2(t->estimate, est);
        bad = bad || fputc('E', fp) == EOF;
        bad = bad || put_right(fp, est, 10);
    }
    /* Bookr addition: the make and model, as "M" and 30 bytes each, only
     * when either is set */
    if (t->manufacturer[0] || t->model[0]) {
        bad = bad || fputc('M', fp) == EOF;
        bad = bad || put_field(fp, t->manufacturer, 30);
        bad = bad || put_field(fp, t->model, 30);
    }
    bad = bad || fputs("\r\n", fp) < 0;
    return bad ? WT_ERR_IO : WT_OK;
}

static const char *const k_plain[WT_WEBLINK_FILE_COUNT] = {"upload.dat", "sname.dat",
                                                           "webstock.dat", "currency.dat"};
static const char *const k_protected[WT_WEBLINK_FILE_COUNT] = {
    "upload.dat.php", "sname.dat.php", "webstock.dat.php", "currency.dat.php"};

const char *const *wt_weblink_names(bool protect)
{
    return protect ? k_protected : k_plain;
}

/* The first line of a protected file. Asked for directly, the web server runs
 * it as PHP and sends nothing; __halt_compiler() keeps PHP from ever reading
 * the data after it. The WebLink pages skip this line. */
#define GUARD "<?php http_response_code(404); exit; __halt_compiler(); ?>\n"

static wt_status open_file(wt_atomic_file *af, const wt_db *db, const char *path)
{
    wt_status st = wt_atomic_open(af, path);
    if (st == WT_OK && db->settings.weblink_protect && fputs(GUARD, af->fp) < 0)
        st = WT_ERR_IO;
    return st;
}

static wt_status write_upload(const wt_db *db, const char *path)
{
    wt_atomic_file af = {0};
    wt_status st = open_file(&af, db, path);
    for (size_t i = 0; st == WT_OK && i < db->ntickets; i++)
        st = wt_weblink_write_record(af.fp, db, &db->tickets[i]);
    if (st != WT_OK) {
        if (af.fp)
            wt_atomic_abort(&af);
        return st;
    }
    return wt_atomic_commit(&af);
}

wt_status wt_weblink_write_stock_record(FILE *fp, const wt_stock_item *s)
{
    char price[24] = "", qty[24];
    if (s->price != WT_PRICE_FLEXIBLE)
        wt_format_fixed2(s->price, price);
    snprintf(qty, sizeof qty, "%lld", (long long)(s->quantity > 0 ? s->quantity : 0));
    int bad = put_field(fp, s->number, 14);
    bad = bad || put_field(fp, s->description, 30);
    bad = bad || put_field(fp, s->unit, 16);
    bad = bad || put_field(fp, price, 10);
    bad = bad || put_field(fp, qty, 8);
    bad = bad || put_field(fp, s->category, 20);
    bad = bad || fputc('\n', fp) == EOF;
    return bad ? WT_ERR_IO : WT_OK;
}

static wt_status write_webstock(const wt_db *db, const char *path)
{
    wt_atomic_file af = {0};
    wt_status st = open_file(&af, db, path);
    for (size_t i = 0; st == WT_OK && i < db->nstock; i++) {
        if (db->stock[i].web)
            st = wt_weblink_write_stock_record(af.fp, &db->stock[i]);
    }
    if (st != WT_OK) {
        if (af.fp)
            wt_atomic_abort(&af);
        return st;
    }
    return wt_atomic_commit(&af);
}

/* A small file holding one flattened, length-limited text value. */
static wt_status write_text_file(const wt_db *db, const char *path, const char *text, size_t max)
{
    wt_atomic_file af = {0};
    wt_status st = open_file(&af, db, path);
    if (st != WT_OK) {
        if (af.fp)
            wt_atomic_abort(&af);
        return st;
    }
    char buf[64];
    flatten(text, buf, max < sizeof buf ? max : sizeof buf - 1);
    if (fputs(buf, af.fp) < 0) {
        wt_atomic_abort(&af);
        return WT_ERR_IO;
    }
    return wt_atomic_commit(&af);
}

wt_status wt_weblink_export(const wt_db *db, const char *out_dir)
{
    wt_status st = wt_mkdir(out_dir);
    if (st != WT_OK)
        return st;
    const char *const *names = wt_weblink_names(db->settings.weblink_protect);
    char *up = wt_path_join(out_dir, names[0]);
    char *sn = wt_path_join(out_dir, names[1]);
    char *ws = wt_path_join(out_dir, names[2]);
    char *cu = wt_path_join(out_dir, names[3]);
    if (!up || !sn || !ws || !cu)
        st = WT_ERR_NOMEM;
    if (st == WT_OK)
        st = write_upload(db, up);
    if (st == WT_OK)
        st = write_text_file(db, sn, db->settings.serial_label, 20);
    if (st == WT_OK)
        st = write_webstock(db, ws);
    if (st == WT_OK)
        st = write_text_file(db, cu, db->settings.currency, 4);
    free(up);
    free(sn);
    free(ws);
    free(cu);
    /* the other kind, from before the setting was changed, would be out of date */
    const char *const *old = wt_weblink_names(!db->settings.weblink_protect);
    for (size_t i = 0; st == WT_OK && i < WT_WEBLINK_FILE_COUNT; i++) {
        char *p = wt_path_join(out_dir, old[i]);
        if (p)
            wt_remove(p);
        free(p);
    }
    return st;
}
