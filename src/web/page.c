/* Bookr web - helpers for requests, pages and forms, the style sheet, and
 * the home and log-on pages. */
#include "publish.h"
#include "web.h"

#include "fsutil.h"
#include "money.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ requests */

const char *P(const web_req *r, const char *name)
{
    for (size_t i = r->nparams; i-- > 0;) /* the last one wins */
        if (strcmp(r->params[i].key, name) == 0)
            return r->params[i].val;
    return NULL;
}

const char *PV(const web_req *r, const char *name, const char *dflt)
{
    const char *v = P(r, name);
    return v ? v : dflt;
}

bool PB(const web_req *r, const char *name)
{
    const char *v = P(r, name);
    return v && *v && strcmp(v, "0") != 0;
}

size_t P_all(const web_req *r, const char *name, const char **list, size_t max)
{
    size_t n = 0;
    for (size_t i = 0; i < r->nparams && n < max; i++)
        if (strcmp(r->params[i].key, name) == 0)
            list[n++] = r->params[i].val;
    return n;
}

void P_set(web_req *r, const char *name, const char *val)
{
    for (size_t i = 0; i < r->nparams; i++)
        if (strcmp(r->params[i].key, name) == 0) {
            char *v = _strdup(val);
            if (v) {
                free(r->params[i].val);
                r->params[i].val = v;
            }
            return;
        }
    web_kv *n = realloc(r->params, (r->nparams + 1) * sizeof *n);
    if (!n)
        return;
    r->params = n;
    n[r->nparams].key = _strdup(name);
    n[r->nparams].val = _strdup(val);
    if (n[r->nparams].key && n[r->nparams].val)
        r->nparams++;
}

/* ------------------------------------------------------------- output */

void out(web_req *r, const char *fmt, ...)
{
    char small[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(small, sizeof small, fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    if ((size_t)n < sizeof small) {
        wt_buf_append(&r->body, small, (size_t)n);
        return;
    }
    char *big = malloc((size_t)n + 1);
    if (!big)
        return;
    va_start(ap, fmt);
    vsnprintf(big, (size_t)n + 1, fmt, ap);
    va_end(ap);
    wt_buf_append(&r->body, big, (size_t)n);
    free(big);
}

void outs(web_req *r, const char *s)
{
    wt_buf_puts(&r->body, s);
}

#define RING 96
#define RING_SIZE 8192
static char g_ring[RING][RING_SIZE];
static unsigned g_next;

static char *ring(void)
{
    return g_ring[g_next++ % RING];
}

const char *E(const char *s)
{
    char *o = ring();
    size_t w = 0;
    for (; s && *s && w + 8 < RING_SIZE; s++) {
        const char *rep = NULL;
        switch (*s) {
        case '&': rep = "&amp;"; break;
        case '<': rep = "&lt;"; break;
        case '>': rep = "&gt;"; break;
        case '"': rep = "&quot;"; break;
        case '\'': rep = "&#39;"; break;
        default: break;
        }
        if (rep) {
            size_t n = strlen(rep);
            memcpy(o + w, rep, n);
            w += n;
        } else {
            o[w++] = *s;
        }
    }
    o[w] = '\0';
    return o;
}

const char *U(const char *s)
{
    char *o = ring();
    size_t w = 0;
    for (; s && *s && w + 4 < RING_SIZE; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            o[w++] = (char)c;
        } else {
            snprintf(o + w, 4, "%%%02X", c);
            w += 3;
        }
    }
    o[w] = '\0';
    return o;
}

const char *M(wt_cents v)
{
    char *o = ring();
    char m[24];
    wt_format_fixed2(v, m);
    snprintf(o, RING_SIZE, "%s", m);
    return o;
}

const char *MC(const web_req *r, wt_cents v, const wt_db *db)
{
    (void)r;
    char *o = ring();
    char m[24];
    wt_format_fixed2(v < 0 ? -v : v, m);
    snprintf(o, RING_SIZE, "%s%s%s", v < 0 ? "-" : "", db ? db->settings.currency : "", m);
    return o;
}

const char *D(wt_date d)
{
    char *o = ring();
    if (!wt_date_is_set(d)) {
        o[0] = '\0';
        return o;
    }
    char s[11];
    wt_date_format(d, s);
    snprintf(o, RING_SIZE, "%s", s);
    return o;
}

const char *T(int minutes)
{
    char *o = ring();
    if (minutes < 0) {
        o[0] = '\0';
        return o;
    }
    char s[6];
    wt_time_format(minutes, s);
    snprintf(o, RING_SIZE, "%s", s);
    return o;
}

const char *F(const char *fmt, ...)
{
    char *o = ring();
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(o, RING_SIZE, fmt, ap);
    va_end(ap);
    return o;
}

void redirect(web_req *r, const char *fmt, ...)
{
    char loc[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(loc, sizeof loc, fmt, ap);
    va_end(ap);
    r->status = 303;
    r->body.len = 0;
    wt_buf_puts(&r->head, "Location: ");
    wt_buf_puts(&r->head, loc);
    wt_buf_puts(&r->head, "\r\n");
}

void web_error_page(web_req *r, int status, const char *fmt, ...)
{
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    r->status = status;
    r->body.len = 0;
    r->err = NULL;
    page_begin(r, NULL, "Problem");
    out(r, "<div class=\"msg err\">%s</div><p><a href=\"javascript:history.back()\">Go back</a>"
           " &middot; <a href=\"/\">Home</a></p>",
        E(msg));
    page_end(r);
}

void serve_file(web_req *r, const char *path, const char *ctype, const char *download_name)
{
    FILE *fp = wt_fopen(path, "rb");
    if (!fp) {
        web_error_page(r, 500, "Couldn't read %s.", path);
        return;
    }
    r->body.len = 0;
    char chunk[16384];
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, fp)) > 0)
        wt_buf_append(&r->body, chunk, n);
    fclose(fp);
    r->ctype = ctype;
    if (download_name) {
        wt_buf_puts(&r->head, "Content-Disposition: attachment; filename=\"");
        wt_buf_puts(&r->head, download_name);
        wt_buf_puts(&r->head, "\"\r\n");
    }
}

/* --------------------------------------------------------------- pages */

const char *const web_css[] = {
    "*{box-sizing:border-box}"
    "body{margin:0;font:14px/1.45 'Segoe UI',Arial,sans-serif;background:#1f1f22;color:#e8e8e8}"
    "a{color:#8ab8f0}"
    ".top{background:#2a2a2e;border-bottom:1px solid #3a3a40;padding:6px 12px}"
    ".brand{font-weight:bold;font-size:16px;color:#fff;text-decoration:none;margin-right:14px}"
    ".brand img{width:20px;height:20px;vertical-align:-4px;margin-right:6px}"
    ".nav{display:inline}"
    ".nav a{display:inline-block;padding:5px 9px;margin:2px 1px;border-radius:4px;color:#ddd;"
    "text-decoration:none;background:#34343a}"
    ".nav a:hover,.nav a.on{background:#3f5f8f;color:#fff}"
    ".nav a.y{background:#5a5020;color:#ffe98a}.nav a.r{background:#5a2a28;color:#ffb3ad}"
    ".nav .right{float:right}"
    ".main{padding:14px 18px;max-width:1300px}"
    "h1{font-size:22px;margin:4px 0 12px}h2{font-size:17px;margin:22px 0 8px;"
    "border-bottom:1px solid #3a3a40;padding-bottom:4px}"
    ".msg{padding:8px 12px;border-radius:4px;margin:0 0 12px}"
    ".ok{background:#1f4a2a;border:1px solid #2f7a42}.err{background:#5a2424;border:1px solid #a04040}"
    "table.list{border-collapse:collapse;width:100%;margin:6px 0 12px}"
    "table.list th,table.list td{text-align:left;padding:5px 8px;border-bottom:1px solid #38383e;"
    "vertical-align:top}"
    "table.list th{background:#2c2c31;font-weight:600}"
    "table.list tr:hover td{background:#2c3340}"
    "td.n,th.n{text-align:right}"
    "tr.pending td{background:#1d2f4c}tr.done td{background:#1d3d25}tr.grey td{color:#999}"
    ".key{display:inline-block;padding:2px 10px;border:1px solid #555;margin-left:6px}"
    ".key.pending{background:#1d2f4c}.key.done{background:#1d3d25}"
    "form.f{background:#26262b;border:1px solid #38383e;border-radius:6px;padding:10px 12px;"
    "margin:0 0 14px}"
    ".fld{display:inline-block;vertical-align:top;margin:0 14px 8px 0}"
    ".fld label{display:block;font-size:12px;color:#aaa;margin-bottom:2px}"
    ".fld.wide{display:block}"
    "input,select,textarea{font:inherit;color:#eee;background:#18181b;border:1px solid #4a4a52;"
    "border-radius:3px;padding:4px 6px}"
    "textarea{width:100%;min-height:70px}"
    ".chk{display:inline-block;margin:0 14px 8px 0}.chk input{vertical-align:-2px}"
    "button,.btn{font:inherit;display:inline-block;padding:5px 14px;border-radius:4px;"
    "border:1px solid #4d6f9f;background:#36577f;color:#fff;cursor:pointer;text-decoration:none}"
    "button:hover,.btn:hover{background:#43699a}"
    "button.danger{background:#6a2a2a;border-color:#9a4040}"
    "button.plain,.btn.plain{background:#38383e;border-color:#55555c}"
    "form.inline{display:inline;margin:0}"
    ".bar{margin:0 0 12px}.bar>*{margin-right:6px}",
    ".home{position:relative;min-height:440px}"
    ".tiles{display:grid;grid-template-columns:repeat(3,minmax(150px,210px));gap:14px;"
    "position:relative;z-index:1}"
    ".tile{display:block;height:84px;border-radius:6px;text-align:center;font-weight:bold;"
    "padding-top:30px;text-decoration:none;font-size:15px;color:#222;border:1px solid #0003}"
    ".tile.y{background:#f3e27a}.tile.r{background:#f2938b}.tile.b{background:#9aa8f0}"
    ".tile:hover{filter:brightness(1.08)}"
    ".shop{position:absolute;right:10px;bottom:20px;font-size:46px;font-weight:bold;"
    "font-style:italic;color:#ffffff22;transform:rotate(-8deg)}"
    ".stats{margin:18px 0 0;color:#bbb}.stats b{color:#fff}"
    ".grid{border-collapse:collapse;font-size:12px}"
    ".grid td,.grid th{border:1px solid #3a3a40;padding:0;height:30px;min-width:46px}"
    ".grid th{background:#2c2c31;padding:2px 4px;font-weight:600}"
    ".grid td a{display:block;height:100%;padding:3px 4px;color:#fff;text-decoration:none;"
    "overflow:hidden}"
    ".s-free a{background:#22345a}.s-free a:hover{background:#2f4a80}"
    ".s-work a{background:#7a2b2b}.s-done a{background:#2b6a3a}.s-closed a{background:#555}"
    ".s-other a{background:#8a7a2a}.s-off{background:#3a3a3a;color:#aaa;padding:3px 4px}"
    "pre.slip{background:#fff;color:#000;padding:10px;display:inline-block;font:13px Consolas,"
    "monospace}"
    ".muted{color:#999}.small{font-size:12px}"
    ".tot td{font-weight:bold}"
    "@media print{.top,.bar,form.f,form.inline{display:none}body{background:#fff;color:#000}}"
    /* light */
    "body.light{background:#f4f4f6;color:#1a1a1a}body.light a{color:#1f5fa8}"
    "body.light .top{background:#e4e4ea;border-color:#ccc}body.light .brand{color:#111}"
    "body.light .nav a{background:#d6d6de;color:#222}"
    "body.light .nav a:hover,body.light .nav a.on{background:#3b78c4;color:#fff}"
    "body.light .nav a.y{background:#f3e27a;color:#333}"
    "body.light .nav a.r{background:#f2938b;color:#333}"
    "body.light table.list th,body.light .grid th{background:#e2e2e8}"
    "body.light table.list td,body.light table.list th{border-color:#d8d8de}"
    "body.light table.list tr:hover td{background:#e8eef8}"
    "body.light tr.pending td,body.light .key.pending{background:#dde8fb}"
    "body.light tr.done td,body.light .key.done{background:#dcf2e0}"
    "body.light form.f{background:#fff;border-color:#d4d4da}"
    "body.light input,body.light select,body.light textarea{background:#fff;color:#111;"
    "border-color:#b8b8c0}"
    "body.light .fld label{color:#555}body.light .shop{color:#00000018}"
    "body.light .ok{background:#dcf2e0;border-color:#8bc49a}"
    "body.light .err{background:#fbe0e0;border-color:#e09a9a}"
    "body.light .stats{color:#444}body.light .stats b{color:#000}"
    "body.light h2{border-color:#d4d4da}"
    "body.light button.plain,body.light .btn.plain{background:#e4e4ea;color:#222;"
    "border-color:#bbb}", NULL};

typedef struct {
    const char *path, *label, *cls;
} nav_item;

static const nav_item k_nav[] = {
    {"/ticket/new", "New ticket", "y"}, {"/tickets", "Tickets", ""},
    {"/sell", "Sell", "r"},             {"/customers", "Customers", ""},
    {"/stock", "Stock", ""},            {"/laybys", "Lay-bys", ""},
    {"/quotes", "Quotations", ""},      {"/orders", "Orders", ""},
    {"/accounts", "Accounts", ""},      {"/contracts", "Contracts", ""},
    {"/reports", "Reports", ""},        {"/schedule", "Scheduler", ""},
    {"/clock", "Time clock", ""},       {"/setup", "Setup", ""},
};

void page_begin(web_req *r, const wt_db *db, const char *title)
{
    r->ctype = "text/html; charset=utf-8";
    const char *shop = db && db->settings.shop_name[0] ? db->settings.shop_name : "Bookr";
    out(r, "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
           "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
           "<title>%s - %s</title><link rel=\"stylesheet\" href=\"/style.css\">"
           "<link rel=\"icon\" href=\"/favicon.ico\"></head><body%s>",
        E(title), E(shop), r->light ? " class=\"light\"" : "");
    out(r, "<div class=\"top\"><a class=\"brand\" href=\"/\"><img src=\"/favicon.ico\" "
           "alt=\"\">%s</a><div class=\"nav\">",
        E(shop));
    for (size_t i = 0; i < WT_ARRAY_LEN(k_nav); i++) {
        bool on = strncmp(r->path, k_nav[i].path, strlen(k_nav[i].path)) == 0 &&
                  strcmp(k_nav[i].path, "/") != 0;
        out(r, "<a href=\"%s\" class=\"%s%s\">%s</a>", k_nav[i].path, k_nav[i].cls,
            on ? " on" : "", k_nav[i].label);
    }
    bool has_pw = db && wt_db_has_setup_password(db);
    if (has_pw && web_logged_on(r))
        out(r, "<form class=\"inline right\" method=\"post\" action=\"/logoff\">"
               "<button class=\"plain\" type=\"submit\">Log off</button></form>");
    else if (has_pw)
        out(r, "<a class=\"right\" href=\"/logon?back=%s\">Log on</a>", U(r->path));
    out(r, "</div></div><div class=\"main\">");
    if (!r->ok && P(r, "msg") && !r->post)
        r->ok = P(r, "msg");
    if (r->err)
        out(r, "<div class=\"msg err\">%s</div>", E(r->err));
    else if (r->ok && *r->ok)
        out(r, "<div class=\"msg ok\">%s</div>", E(r->ok));
}

void page_end(web_req *r)
{
    out(r, "</div></body></html>");
}

/* --------------------------------------------------------------- forms */

const char *FV(const web_req *r, const char *name, const char *dflt)
{
    if (r->post || r->err) {
        const char *v = P(r, name);
        if (v)
            return v;
    }
    return dflt ? dflt : "";
}

void f_text(web_req *r, const char *label, const char *name, const char *val, size_t max,
            const char *extra)
{
    size_t size = max > 40 ? 40 : (max < 6 ? 6 : max);
    out(r, "<div class=\"fld\"><label for=\"%s\">%s</label><input id=\"%s\" name=\"%s\" "
           "value=\"%s\" maxlength=\"%zu\" size=\"%zu\" %s></div>",
        name, label, name, name, E(FV(r, name, val)), max, size, extra ? extra : "");
}

void f_area(web_req *r, const char *label, const char *name, const char *val, size_t max)
{
    out(r, "<div class=\"fld wide\"><label for=\"%s\">%s</label><textarea id=\"%s\" name=\"%s\" "
           "maxlength=\"%zu\">%s</textarea></div>",
        name, label, name, name, max, E(FV(r, name, val)));
}

void f_check(web_req *r, const char *label, const char *name, bool on)
{
    if (r->post || r->err)
        on = PB(r, name);
    out(r, "<label class=\"chk\"><input type=\"checkbox\" name=\"%s\" value=\"1\"%s> %s</label>",
        name, on ? " checked" : "", label);
}

static const char *g_select_name;
static const char *g_select_posted;

void f_select_begin(web_req *r, const char *label, const char *name)
{
    g_select_name = name;
    g_select_posted = (r->post || r->err) ? P(r, name) : NULL;
    out(r, "<div class=\"fld\"><label for=\"%s\">%s</label><select id=\"%s\" name=\"%s\">", name,
        label, name, name);
}

void f_option(web_req *r, const char *value, const char *label, bool selected)
{
    if (g_select_posted)
        selected = strcmp(g_select_posted, value) == 0;
    out(r, "<option value=\"%s\"%s>%s</option>", E(value), selected ? " selected" : "",
        E(label));
}

void f_select_end(web_req *r)
{
    out(r, "</select></div>");
    g_select_name = g_select_posted = NULL;
}

void f_hidden(web_req *r, const char *name, const char *val)
{
    out(r, "<input type=\"hidden\" name=\"%s\" value=\"%s\">", name, E(val));
}

void form_begin(web_req *r, const char *action)
{
    out(r, "<form class=\"f\" method=\"post\" action=\"%s\" accept-charset=\"utf-8\">",
        action);
}

void form_end(web_req *r, const char *button)
{
    if (button)
        out(r, "<div><button type=\"submit\">%s</button></div>", button);
    out(r, "</form>");
}

void button_form(web_req *r, const char *action, const char *label, const char *confirm,
                 const char *cls)
{
    out(r, "<form class=\"inline\" method=\"post\" action=\"%s\"", action);
    if (confirm)
        out(r, " onsubmit=\"return confirm('%s')\"", E(confirm));
    out(r, "><button type=\"submit\" class=\"%s\">%s</button></form> ", cls ? cls : "", label);
}

static int cmp_customer(const void *a, const void *b)
{
    const wt_customer *x = *(const wt_customer *const *)a, *y = *(const wt_customer *const *)b;
    int c = wt_strcasecmp(x->name, y->name);
    return c ? c : (x->number > y->number) - (x->number < y->number);
}

void customer_select(web_req *r, const wt_db *db, const char *name, uint32_t selected,
                     bool allow_walk_in, bool allow_new)
{
    const wt_customer **list = malloc((db->ncustomers + 1) * sizeof *list);
    for (size_t i = 0; list && i < db->ncustomers; i++)
        list[i] = &db->customers[i];
    if (list)
        qsort(list, db->ncustomers, sizeof *list, cmp_customer);
    f_select_begin(r, "Customer", name);
    if (allow_new)
        f_option(r, "new", "(a new customer: fill in below)", selected == 0 && !allow_walk_in);
    if (allow_walk_in)
        f_option(r, "0", "Walk-in customer", selected == 0);
    for (size_t i = 0; list && i < db->ncustomers; i++) {
        const wt_customer *c = list[i];
        char num[16];
        snprintf(num, sizeof num, "%u", (unsigned)c->number);
        f_option(r, num, F("%s (%u)%s%s", c->name, (unsigned)c->number,
                           c->phone[0] || c->mobile[0] ? ", " : "",
                           c->phone[0] ? c->phone : c->mobile),
                 c->number == selected);
    }
    f_select_end(r);
    free(list);
}

void employee_select(web_req *r, const wt_db *db, const char *name, uint32_t selected,
                     const char *none_label)
{
    f_select_begin(r, "Employee", name);
    if (none_label)
        f_option(r, "0", none_label, selected == 0);
    for (size_t i = 0; i < db->nemployees; i++) {
        char num[16];
        snprintf(num, sizeof num, "%u", (unsigned)db->employees[i].number);
        f_option(r, num, db->employees[i].name, db->employees[i].number == selected);
    }
    f_select_end(r);
}

void method_select(web_req *r, const char *name, const char *selected, bool with_account)
{
    static const char *const methods[] = {"Cash", "Card", "Cheque", "Bank transfer", "Other"};
    f_select_begin(r, "Paid by", name);
    for (size_t i = 0; i < WT_ARRAY_LEN(methods); i++)
        f_option(r, methods[i], methods[i], strcmp(methods[i], selected) == 0);
    if (with_account)
        f_option(r, WT_POST_TO_ACCOUNT, WT_POST_TO_ACCOUNT,
                 strcmp(selected, WT_POST_TO_ACCOUNT) == 0);
    f_select_end(r);
}

/* ---------------------------------------------------------------- data */

const char *status_text(wt_status st)
{
    switch (st) {
    case WT_ERR_NOT_FOUND: return "it wasn't found";
    case WT_ERR_DUPLICATE: return "that number is already used";
    case WT_ERR_INVALID: return "a value isn't valid";
    case WT_ERR_CONFLICT: return "that can't be done in its current state";
    case WT_ERR_BUSY: return "another computer is saving right now; try again in a moment";
    case WT_ERR_IO: return "a data file couldn't be read or written";
    case WT_ERR_NOMEM: return "out of memory";
    case WT_ERR_PARSE: return "a data file is damaged";
    default: return wt_status_str(st);
    }
}

static bool open_db(web_req *r, wt_db *db, bool write)
{
    wt_db_error e = {0};
    wt_status st = wt_db_open(db, r->dir, write, &e);
    if (st == WT_OK)
        return true;
    if (e.file && e.line)
        web_error_page(r, 503, "The data couldn't be opened: %s line %zu: %s.", e.file, e.line,
                       status_text(st));
    else
        web_error_page(r, 503, "The data couldn't be opened: %s.", status_text(st));
    return false;
}

bool db_read(web_req *r, wt_db *db)
{
    return open_db(r, db, false);
}

bool db_write(web_req *r, wt_db *db)
{
    return open_db(r, db, true);
}

bool db_commit(web_req *r, wt_db *db)
{
    wt_status st = wt_db_save(db);
    if (st == WT_OK)
        wt_weblink_publish_async(db);
    wt_db_close(db);
    if (st != WT_OK) {
        web_error_page(r, 500, "The change couldn't be saved: %s.", status_text(st));
        return false;
    }
    return true;
}

bool need_setup(web_req *r, wt_db *db, wt_area area)
{
    if (!wt_db_needs_setup(db, area) || web_logged_on(r))
        return true;
    r->body.len = 0;
    page_begin(r, db, "Setup password");
    wt_db_close(db);
    out(r, "<h1>Setup password needed</h1><p>%s is protected by the setup password.</p>",
        E(wt_area_label(area)));
    form_begin(r, "/logon");
    f_hidden(r, "back", r->post ? "/" : r->path);
    out(r, "<div class=\"fld\"><label for=\"pw\">Password</label><input type=\"password\" "
           "id=\"pw\" name=\"pw\" autofocus></div>");
    form_end(r, "Log on");
    page_end(r);
    return false;
}

char *data_file(const wt_db *db, const char *sub, const char *name)
{
    char *folder = wt_path_join(db->dir, sub);
    if (!folder)
        return NULL;
    wt_mkdir(folder);
    char *path = wt_path_join(folder, name);
    free(folder);
    return path;
}

/* ------------------------------------------------------------- parsing */

static char g_err[600];

static void set_err(web_req *r, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_err, sizeof g_err, fmt, ap);
    va_end(ap);
    r->err = g_err;
}

bool parse_money(web_req *r, const char *what, const char *s, wt_cents *outv, bool required)
{
    char buf[40];
    WT_SET(buf, s ? s : "");
    char *t = wt_trim(buf);
    /* allow a currency sign in front */
    while (*t && !(*t >= '0' && *t <= '9') && *t != '-' && *t != '.')
        t++;
    if (!*t) {
        if (!required) {
            *outv = 0;
            return true;
        }
        set_err(r, "%s is needed.", what);
        return false;
    }
    if (wt_parse_fixed2(t, outv) != WT_OK) {
        set_err(r, "%s must be an amount like 12.50.", what);
        return false;
    }
    return true;
}

bool parse_int(web_req *r, const char *what, const char *s, int64_t *outv, int64_t min,
               int64_t max)
{
    char *end = NULL;
    long long v = s ? strtoll(s, &end, 10) : 0;
    if (!s || !*s || (end && *wt_trim(end)) || v < min || v > max) {
        set_err(r, "%s must be a whole number from %lld to %lld.", what, (long long)min,
                (long long)max);
        return false;
    }
    *outv = v;
    return true;
}

bool parse_date(web_req *r, const char *what, const char *s, wt_date *outv, bool required)
{
    if (!s || !*s) {
        if (required) {
            set_err(r, "%s is needed.", what);
            return false;
        }
        *outv = (wt_date){0, 0, 0};
        return true;
    }
    if (wt_date_parse(s, outv) != WT_OK || !wt_date_valid(*outv)) {
        set_err(r, "%s must be a date like 2026-12-24.", what);
        return false;
    }
    return true;
}

bool parse_time(web_req *r, const char *what, const char *s, int *outv, bool required)
{
    if (!s || !*s) {
        if (required) {
            set_err(r, "%s is needed.", what);
            return false;
        }
        *outv = -1;
        return true;
    }
    if (wt_time_parse(s, outv) != WT_OK) {
        set_err(r, "%s must be a time like 14:30.", what);
        return false;
    }
    return true;
}

bool parse_uint(const char *s, uint32_t *outv)
{
    char *end = NULL;
    unsigned long v = s && *s ? strtoul(s, &end, 10) : 0;
    if (!s || !*s || (end && *end) || v > 0xFFFFFFFFul)
        return false;
    *outv = (uint32_t)v;
    return true;
}

bool set_field(web_req *r, const char *what, char *dst, size_t size, const char *val)
{
    char tmp[WT_LONG_TEXT + 8];
    WT_SET(tmp, val ? val : "");
    /* textareas send CRLF: keep LF */
    char *w = tmp;
    for (const char *p = tmp; *p; p++)
        if (*p != '\r')
            *w++ = *p;
    *w = '\0';
    const char *t = strchr(tmp, '\n') ? tmp : wt_trim(tmp);
    if (!wt_strcpy(dst, size, t)) {
        set_err(r, "%s is too long (at most %zu characters).", what, size - 1);
        return false;
    }
    return true;
}

/* ----------------------------------------------------------------- home */

void route_home(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    page_begin(r, &db, "Home");
    out(r, "<div class=\"home\"><div class=\"tiles\">"
           "<a class=\"tile y\" href=\"/ticket/new\">NEW TICKET</a>"
           "<a class=\"tile y\" href=\"/tickets?find=1\">EDIT TICKET</a>"
           "<a class=\"tile r\" href=\"/sell\">SELL STOCK</a>"
           "<a class=\"tile b\" href=\"/customer?new=1\">NEW CUSTOMER</a>"
           "<a class=\"tile b\" href=\"/stock/item?new=1\">NEW STOCK ITEM</a>"
           "<a class=\"tile b\" href=\"/tickets\">OPEN TICKETS</a>"
           "<a class=\"tile b\" href=\"/customers\">CUSTOMERS</a>"
           "<a class=\"tile b\" href=\"/stock\">STOCK</a>"
           "<a class=\"tile b\" href=\"/quotes\">QUOTATIONS</a></div>");
    size_t open = 0, done = 0, low = 0, on = 0;
    for (size_t i = 0; i < db.ntickets; i++)
        if (!db.tickets[i].closed && !db.tickets[i].sale) {
            open++;
            if (db.tickets[i].completed)
                done++;
        }
    for (size_t i = 0; i < db.nstock; i++)
        if (db.stock[i].quantity <= db.stock[i].reorder_level)
            low++;
    for (size_t i = 0; i < db.nclocks; i++)
        if (wt_clock_is_on(&db.clocks[i]))
            on++;
    out(r, "<p class=\"stats\"><b>%zu</b> open tickets (<b>%zu</b> ready to collect) &middot; "
           "<a href=\"/stock?low=1\"><b>%zu</b> stock items low</a> &middot; "
           "<a href=\"/clock\"><b>%zu</b> clocked on</a></p>",
        open, done, low, on);
    out(r, "<div class=\"shop\">%s</div></div>", E(db.settings.shop_name));
    page_end(r);
    wt_db_close(&db);
}

void route_logon(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    const char *back = PV(r, "back", "/");
    if (back[0] != '/' || back[1] == '/' || back[1] == '\\')
        back = "/";
    if (r->post) {
        const char *pw = PV(r, "pw", "");
        if (!wt_db_has_setup_password(&db) || wt_db_check_setup_password(&db, pw)) {
            wt_db_close(&db);
            web_log_on(r);
            redirect(r, "%s", back);
            return;
        }
        r->err = "That isn't the setup password.";
    }
    page_begin(r, &db, "Log on");
    out(r, "<h1>Log on</h1><p>The setup password opens the protected parts of Bookr in this "
           "browser until you log off.</p>");
    form_begin(r, "/logon");
    f_hidden(r, "back", back);
    out(r, "<div class=\"fld\"><label for=\"pw\">Setup password</label><input type=\"password\""
           " id=\"pw\" name=\"pw\" autofocus></div>");
    form_end(r, "Log on");
    page_end(r);
    wt_db_close(&db);
}

void route_theme(web_req *r)
{
    bool light = strcmp(PV(r, "to", ""), "light") == 0;
    wt_buf_puts(&r->head, light ? "Set-Cookie: theme=light; Path=/; Max-Age=31536000\r\n"
                                : "Set-Cookie: theme=dark; Path=/; Max-Age=31536000\r\n");
    redirect(r, "/setup");
}
