/* Bookr - the network ticket view's pages: the ticket list, one ticket (add
 * a note, change the status, mark work complete) and notifying the customer.
 * Plain HTML forms with a little JavaScript that reloads a page when the
 * data changes; works in Internet Explorer 8 and later. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "activity.h"
#include "booking.h"
#include "i18n.h"
#include "lan.h"

#include "money.h"
#include "notify.h"
#include "publish.h"
#include "smtp.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- style */

/* Bookr's own colours: the window's dark greys, and the home screen's
 * yellow, red and blue buttons. Pending and completed rows as in the ticket
 * list window. */
const char *const lan_css[] = {
    "*{box-sizing:border-box}"
    "html,body{margin:0;background:#202020}"
    "body{font:14px/1.45 'Segoe UI',Tahoma,Arial,sans-serif;color:#f0f0f0}"
    "a{color:#a8a8f0}a:hover{color:#c8c8ff}"
    /* the top bar, like Bookr's toolbar */
    ".top{background:#2b2b2b;border-bottom:1px solid #505050;height:52px}"
    ".top .in{max-width:1120px;margin:0 auto;padding:0 16px;height:52px}"
    ".brand{float:left;height:52px;line-height:52px;margin-right:22px;color:#f0f0f0;"
    "text-decoration:none;font-size:17px;font-weight:600;white-space:nowrap}"
    ".brand img{width:24px;height:24px;vertical-align:middle;margin:-3px 9px 0 0}"
    ".brand:hover{color:#fff}"
    ".tabs{float:left;height:52px}"
    ".tabs a{float:left;height:34px;line-height:34px;margin:9px 4px 0 0;padding:0 14px;"
    "border-radius:4px;color:#d8d8d8;text-decoration:none;background:#383838}"
    ".tabs a:hover{background:#464646;color:#fff}"
    ".tabs a.on{background:#e8e470;color:#141414;font-weight:600}"
    ".user{float:right;height:52px;line-height:52px;color:#969696;white-space:nowrap}"
    ".user form{display:inline;margin-left:10px}"
    /* the page */
    ".main{max-width:1120px;margin:0 auto;padding:18px 16px 40px;position:relative}"
    ".head{overflow:hidden;margin:0 0 14px}"
    ".head h1{float:left;margin:0;font-size:22px;font-weight:600;line-height:34px}"
    ".head .acts{float:right}"
    "h2{font-size:13px;font-weight:600;text-transform:uppercase;letter-spacing:.06em;"
    "color:#969696;margin:0 0 8px}"
    ".msg{padding:9px 14px;border-radius:4px;margin:0 0 14px;border:1px solid}"
    ".ok{background:#1e3a26;border-color:#2f7a42}.err{background:#4a2020;border-color:#a04848}"
    ".warn{background:#4a4420;border-color:#e8e470}"
    /* panels */
    ".card{background:#2b2b2b;border:1px solid #444;border-radius:6px;padding:14px 16px;"
    "margin:0 0 14px}"
    ".grid{overflow:hidden;margin:0 -7px}"
    ".grid .half{float:left;width:50%;padding:0 7px}"
    ".grid{display:flex}.grid .half{display:flex;flex-direction:column}.grid .card{flex:1}"
    "@media (max-width:820px){.grid{display:block}.grid .half{float:none;width:auto}"
    ".tabs a{padding:0 9px}.brand span{display:none}}"
    "table.info{border-collapse:collapse;width:100%}"
    "table.info th{width:130px;text-align:left;color:#969696;font-weight:normal;"
    "padding:4px 12px 4px 0;vertical-align:top;white-space:nowrap}"
    "table.info td{padding:4px 0;vertical-align:top;word-wrap:break-word}",
    /* the ticket list */
    ".tools{overflow:hidden;margin:0 0 12px}"
    ".tools form{float:left}"
    ".tools .keys{float:right;line-height:34px;color:#969696;font-size:13px}"
    ".key{display:inline-block;width:14px;height:14px;border:1px solid #6a6a6a;"
    "vertical-align:-2px;margin:0 5px 0 14px}"
    ".key.pending{background:#223860}.key.done{background:#1e502c}"
    ".key.closed{background:#2b2b2b}.key.stopped{background:#702024}"
    ".table{background:#2b2b2b;border:1px solid #444;border-radius:6px;overflow-x:auto;-webkit-overflow-scrolling:touch}"
    ".scroll{overflow-x:auto;-webkit-overflow-scrolling:touch}.scroll table.list{min-width:420px}"
    "table.list{border-collapse:collapse;width:100%}"
    "table.list th,table.list td{text-align:left;padding:8px 12px;vertical-align:top}"
    "table.list th{background:#333;color:#c8c8c8;font-weight:600;font-size:13px;"
    "border-bottom:1px solid #505050;white-space:nowrap}"
    "table.list td{border-top:1px solid #3a3a3a}"
    "table.list tr.row{cursor:pointer}"
    "tr.pending td{background:#223860}tr.done td{background:#1e502c}"
    "tr.stopped td{background:#702024}"
    "tr.closed td{color:#a0a0a0}"
    "table.list tr.row:hover td{background:#3a3a50}"
    "table.list td a{color:#f0f0f0;font-weight:600;text-decoration:none}"
    "table.list .n{text-align:right;white-space:nowrap}table.list .nw{white-space:nowrap}"
    /* the counters above the list: four in a row, two on phones */
    ".stats{overflow:hidden;margin:0 -6px 14px}.stats .s{float:left;width:25%;padding:0 6px}"
    ".stat{display:block;background:#2b2b2b;border:1px solid #444;border-left:4px solid #7878e4;"
    "border-radius:6px;padding:10px 14px;color:#f0f0f0;text-decoration:none;min-height:96px}"
    "a.stat:hover{background:#333}.stat.yellow{border-left-color:#e8e470}"
    ".stat.green{border-left-color:#70c880}.stat.red{border-left-color:#ec7474}"
    ".stat b{display:block;font-size:28px;line-height:1.25;font-weight:600}"
    ".stat span{display:block;color:#969696;font-size:13px}"
    ".stat i{display:block;font-style:normal;color:#969696;font-size:12px;margin-top:2px}"
    ".stat i em{font-style:normal}"
    ".empty{padding:28px;text-align:center;color:#969696}"
    ".badge{display:inline-block;padding:3px 11px;border-radius:12px;font-size:13px;"
    "font-weight:600;vertical-align:middle;margin-left:10px;background:#7878e4;color:#141414;"
    "line-height:18px}"
    ".badge.done{background:#5cb46e}.badge.closed{background:#5a5a5a;color:#eee}"
    ".badge.pri,.badge.stopped{background:#ec7474;color:#141414}"
    ".pri{color:#ec7474;font-weight:bold}"
    ".mark{position:fixed;right:40px;bottom:30px;font-size:64px;font-weight:bold;"
    "font-style:italic;color:#78848e;opacity:.18;transform:rotate(-12deg);"
    "-ms-transform:rotate(-12deg);pointer-events:none;white-space:nowrap;z-index:-1}",
    /* forms and buttons, all 34px tall so they line up */
    "input,select,textarea{font:inherit;color:#f0f0f0;background:#2d2d2d;"
    "border:1px solid #5a5a5a;border-radius:4px;padding:0 10px;height:34px;"
    "vertical-align:middle}"
    "select{padding:0 6px}"
    "textarea{width:100%;height:auto;min-height:84px;padding:8px 10px;display:block;"
    "resize:vertical}"
    "input:focus,select:focus,textarea:focus{border-color:#e8e470;outline:none}"
    "label{color:#969696;margin-right:6px;vertical-align:middle}"
    "button,.btn{font:inherit;display:inline-block;height:34px;line-height:32px;padding:0 16px;"
    "border-radius:4px;border:1px solid #c8c450;background:#e8e470;color:#141414;"
    "font-weight:600;cursor:pointer;text-decoration:none;vertical-align:middle;"
    "white-space:nowrap}"
    "button:hover,.btn:hover{background:#f2ee8a;color:#141414}"
    "button.blue,.btn.blue{background:#7878e4;border-color:#5c5cc0}"
    "button.blue:hover,.btn.blue:hover{background:#8c8cf0}"
    "button.plain,.btn.plain{background:#383838;border-color:#5a5a5a;color:#f0f0f0;"
    "font-weight:normal}"
    "button.plain:hover,.btn.plain:hover{background:#464646;color:#fff}"
    "form.inline{display:inline;margin:0}"
    ".row2{margin-top:10px;overflow:hidden}.row2 .r{float:right}"
    ".acts>*,.acts>form.inline{margin-left:6px}.line>*,.line>form.inline{margin:0 6px 8px 0}"
    "pre.notes{white-space:pre-wrap;word-wrap:break-word;font:inherit;margin:0 0 12px;"
    "background:#202020;border:1px solid #444;border-radius:4px;padding:10px 12px;"
    "min-height:44px;line-height:1.6}"
    ".muted{color:#969696}.small{font-size:13px}"
    "table.list tr.tot td{font-weight:bold;border-top:1px solid #6a6a6a}"
    ".narrow{max-width:400px;margin:40px auto 0}.narrow h1{font-size:22px;margin:0 0 6px}"
    ".logo{text-align:center;margin:4px 0 10px}.logo img{width:48px;height:48px}"
    ".field{margin:0 0 14px}.field label{display:block;margin:0 0 4px}"
    ".field input{width:100%}button.wide{width:100%}"
    "h2 a.edit{float:right;text-transform:none;letter-spacing:0;font-weight:400;font-size:13px;color:#e8e470}"
    "table.info.form td input[type=text]{width:100%;max-width:320px}table.info.form td input.short{width:120px}table.info.form th{padding-top:14px}"
    ".chk{display:inline-flex;align-items:center;gap:6px;height:34px}.chk input{height:auto;width:auto}"
    ".addline{display:flex;flex-wrap:wrap;gap:6px;margin-top:12px}.addline .grow{flex:1;min-width:160px}"
    "td.pl{white-space:pre-line}button.sm{height:26px;padding:0 9px;line-height:24px}",
    ".notelist{background:#202020;border:1px solid #444;border-radius:4px;margin:0 0 12px}"
    ".note{display:flex;gap:10px;align-items:flex-start;padding:8px 12px;border-top:1px solid #3a3a3a}"
    ".note:first-child{border-top:0}.nt{flex:1;white-space:pre-wrap;word-wrap:break-word;line-height:1.6;min-width:0}"
    ".na{white-space:nowrap}.na>*{margin-left:4px}.btn.sm,button.sm{height:26px;line-height:24px;padding:0 9px;font-size:13px}"
    "#changed{display:none}"
    /* folded parts: a form behind a button, the history behind its heading */
    "summary{cursor:pointer;list-style:none}summary::-webkit-details-marker{display:none}"
    "summary h2{display:inline;margin:0}"
    "summary.head2:before{content:'';display:inline-block;border:5px solid transparent;border-left-color:#969696;"
    "border-right-width:0;margin-right:8px}"
    "details[open]>summary.head2:before{transform:rotate(90deg)}"
    "details[open]>summary.head2{margin-bottom:10px}"
    "details.act{margin-top:10px}details.act[open]>summary{display:none}details.act .addline{margin-top:0}"
    ".set{display:flex;gap:6px;margin:0}.set select{flex:1;min-width:0;max-width:260px}"
    ".addnote{display:flex;flex-wrap:wrap;gap:8px}.addnote textarea{min-height:44px;height:44px}"
    ".addnote textarea:focus,.addnote textarea:valid{height:84px}"
    ".addnote input{flex:1;min-width:0;max-width:220px;margin-left:auto}"
    "button.x{background:none;border-color:transparent;color:#969696}"
    /* phones and narrow windows */
    "@media (max-width:820px){"
    ".top,.top .in{height:auto}.top .in{overflow:hidden;padding:0 10px;position:relative}.brand span{display:inline}"
    ".brand{margin-right:10px}.tabs{float:none;clear:both;height:auto;overflow-x:auto;white-space:nowrap;padding:0 0 8px}"
    ".tabs a{float:none;display:inline-block;margin:0 4px 0 0}"
    ".user{position:absolute;top:0;right:10px}.user:empty{display:none}.main{padding:12px 10px 30px}"
    ".head h1{float:none;line-height:1.3;margin:0 0 8px}.head .acts{float:none}.acts>*,.acts>form.inline{margin:0 6px 6px 0}"
    ".tools form{float:none;display:flex;gap:6px}.tools form input{flex:1;min-width:0}.tools .keys{float:none;display:block}.key{margin-left:0}.key~.key{margin-left:10px}"
    ".card{padding:12px}table.info th{width:auto;max-width:40%;white-space:normal}"
    ".stats .s{width:50%;margin-bottom:12px}.stats{margin-bottom:2px}.stat{min-height:0}"
    "table.info.form th,table.info.form td{display:block;width:auto;max-width:none;padding:2px 0}table.info.form th{padding-top:10px}"
    "table.info.form td input[type=text]{max-width:none}"
    "input,select,textarea{font-size:16px}"
    "table.stack,table.stack tbody,table.stack tr,table.stack td{display:block;width:auto}"
    "table.stack tr:first-child{display:none}"
    "table.stack tr.row{border-top:1px solid #444;padding:8px 12px}"
    "table.stack td,table.stack td.n{border:0;padding:1px 0;text-align:left;white-space:normal;background:none!important}"
    "table.stack td:before{content:attr(data-l);display:inline-block;width:92px;color:#969696}"
    "table.stack tr.pending{background:#223860}table.stack tr.done{background:#1e502c}"
    "table.stack tr.stopped{background:#702024}"
    ".scroll table.list{min-width:0}.scroll table.list th,.scroll table.list td{padding:6px 5px;font-size:13px}"
    ".addnote input{max-width:none;margin-left:0}"
    ".mark{display:none}}",
    NULL};

/* ----------------------------------------------------------------- notes */

/* The notes are one block of text, one note per line. A note added here that runs to
   several lines keeps its later lines indented by two spaces, so a line starting
   with a space belongs to the note above it. */
#define MAX_NOTES 200
/* Fills start[] and len[] (the separating line break not included); returns how many. */
static size_t note_split(const char *notes, size_t start[MAX_NOTES], size_t len[MAX_NOTES])
{
    size_t n = 0, cur = 0;
    if (!notes[0])
        return 0;
    for (size_t i = 0;; i++) {
        bool at_end = notes[i] == '\0';
        bool new_note = !at_end && i > 0 && notes[i - 1] == '\n' && notes[i] != ' ' &&
                        notes[i] != '\t' && notes[i] != '\r' && notes[i] != '\n';
        if (at_end || (new_note && n + 1 < MAX_NOTES)) {
            size_t e = i;
            if (!at_end) { /* drop the line break before the next note */
                e--;
                if (e > cur && notes[e - 1] == '\r')
                    e--;
            }
            start[n] = cur;
            len[n] = e - cur;
            n++;
            if (at_end)
                break;
            cur = i;
        }
    }
    return n;
}

/* Copies text, keeping line breaks as CR LF and turning other control characters to
   spaces, without blank lines or spaces at either end. */
static void note_clean(const char *in, char *dst, size_t size)
{
    char text[WT_LONG_TEXT * 2];
    size_t w = 0;
    for (const char *p = in; *p && w + 3 < sizeof text; p++) {
        unsigned char ch = (unsigned char)*p;
        if (ch == '\r')
            continue;
        if (ch == '\n') {
            text[w++] = '\r';
            text[w++] = '\n';
        } else {
            text[w++] = ch < ' ' ? ' ' : (char)ch;
        }
    }
    text[w] = '\0';
    while (w && (text[w - 1] == ' ' || text[w - 1] == '\n' || text[w - 1] == '\r'))
        text[--w] = '\0';
    const char *s = text;
    while (*s == ' ' || *s == '\r' || *s == '\n')
        s++;
    wt_strcpy(dst, size, s);
}

/* Indents every line after the first by two spaces (in place, within size). */
static void note_indent(char *text, size_t size)
{
    char tmp[WT_LONG_TEXT * 2];
    size_t w = 0;
    for (const char *p = text; *p && w + 3 < sizeof tmp; p++) {
        tmp[w++] = *p;
        if (*p == '\n') {
            while (p[1] == ' ')
                p++;
            tmp[w++] = ' ';
            tmp[w++] = ' ';
        }
    }
    tmp[w] = '\0';
    wt_strcpy(text, size, tmp);
}

/* The reverse: takes up to two spaces off the start of every line after the first. */
static const char *note_unindent(const char *text)
{
    static char tmp[WT_LONG_TEXT];
    size_t w = 0;
    for (const char *p = text; *p && w + 1 < sizeof tmp; p++) {
        tmp[w++] = *p;
        if (*p == '\n') {
            if (p[1] == ' ')
                p++;
            if (p[1] == ' ')
                p++;
        }
    }
    tmp[w] = '\0';
    return tmp;
}

/* ----------------------------------------------------------------- pages */

static void page_begin(lan_req *r, const wt_db *db, const char *title, const char *on)
{
    r->ctype = "text/html; charset=utf-8";
    const char *shop = db && db->settings.shop_name[0] ? db->settings.shop_name : "Bookr";
    out(r, "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
           "<meta http-equiv=\"X-UA-Compatible\" content=\"IE=edge\">"
           "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
           "<title>%s - %s</title><link rel=\"stylesheet\" href=\"/style.css\">"
           "<link rel=\"icon\" href=\"/favicon.ico\"></head><body>",
        E(title), E(shop));
    out(r, "<div class=\"top\"><div class=\"in\"><a class=\"brand\" href=\"/tickets\">"
           "<img src=\"/favicon.ico\" alt=\"\"><span>%s</span></a><div class=\"tabs\">",
        E(shop));
    static const char *const tabs[][3] = {{"open", "/tickets", "Open"},
                                          {"pending", "/tickets?show=pending", "Pending"},
                                          {"done", "/tickets?show=done", "Completed"},
                                          {"all", "/tickets?show=all", "All tickets"}};
    for (size_t i = 0; on && i < WT_ARRAY_LEN(tabs); i++)
        out(r, "<a href=\"%s\"%s>%s</a>", tabs[i][1],
            on && strcmp(on, tabs[i][0]) == 0 ? " class=\"on\"" : "", tabs[i][2]);
    out(r, "</div><div class=\"user\">");
    if (r->who[0])
        out(r, "%s", E(r->who));
    if (db && db->settings.lan_hash[0] && lan_logged_on(r))
        out(r, "<form method=\"post\" action=\"/logoff\">"
               "<button class=\"plain\" type=\"submit\">Log off</button></form>");
    out(r, "</div></div></div><div class=\"main\">");
    if (!r->ok && P(r, "msg") && !r->post)
        r->ok = P(r, "msg");
    if (!r->err && P(r, "err") && !r->post)
        r->err = P(r, "err");
    if (r->err)
        out(r, "<div class=\"msg err\">%s</div>", E(r->err));
    else if (r->ok && *r->ok)
        out(r, "<div class=\"msg ok\">%s</div>", E(r->ok));
}

/* Reloads the page when the data changes. With guard, a page someone is
 * typing on shows a notice instead. */
static void live_script(lan_req *r, bool guard)
{
    out(r, "<script>(function(){var stamp='%016llx',busy=false;"
           "function typing(){var a=document.activeElement,t=document.getElementsByTagName("
           "'textarea');for(var i=0;i<t.length;i++)if(t[i].value!='')return true;"
           "if(document.querySelector&&document.querySelector('details.act[open]'))return true;"
           "return a&&(a.tagName=='INPUT'||a.tagName=='TEXTAREA'||a.tagName=='SELECT');}"
           "function poll(){if(busy)return;busy=true;var x=window.XMLHttpRequest?"
           "new XMLHttpRequest():new ActiveXObject('Microsoft.XMLHTTP');"
           "x.open('GET','/stamp?'+(new Date()).getTime(),true);"
           "x.onreadystatechange=function(){if(x.readyState!=4)return;busy=false;"
           "if(x.status==200&&x.responseText&&x.responseText!=stamp){"
           "if(%s){var c=document.getElementById('changed');if(c)c.style.display='block';}"
           "else location.reload();}};x.send(null);}"
           "setInterval(poll,4000);})();</script>",
        (unsigned long long)lan_stamp(r->dir), guard ? "typing()" : "false");
}

/* The page in the program's language: each piece of text between tags, and
 * the placeholder, title and confirm('...') text in tags, is looked up whole.
 * Text with numbers or names in it stays as it is. Scripts and styles are
 * copied unchanged. */
static void put_translated(wt_buf *o, const char *s, size_t n, char quote)
{
    char key[512];
    if (n == 0 || n >= sizeof key) {
        wt_buf_append(o, s, n);
        return;
    }
    memcpy(key, s, n);
    key[n] = '\0';
    const char *t = wt_tr(key);
    if (t == key) {
        wt_buf_append(o, s, n);
        return;
    }
    for (; *t; t++) {
        if (quote == '"' && *t == '"')
            wt_buf_puts(o, "&quot;");
        else if (quote == '\'' && *t == '\'')
            wt_buf_puts(o, "\\'");
        else
            wt_buf_append(o, t, 1);
    }
}

/* copy s[0..n) translating the text but keeping the spaces around it */
static void put_text_node(wt_buf *o, const char *s, size_t n)
{
    size_t a = 0, b = n;
    while (a < b && isspace((unsigned char)s[a]))
        a++;
    while (b > a && isspace((unsigned char)s[b - 1]))
        b--;
    wt_buf_append(o, s, a);
    put_translated(o, s + a, b - a, 0);
    wt_buf_append(o, s + b, n - b);
}

static void put_tag(wt_buf *o, const char *s, size_t n)
{
    static const char *const attrs[] = {"placeholder=\"", "title=\"", "aria-label=\""};
    size_t i = 0;
    while (i < n) {
        bool done = false;
        for (size_t k = 0; k < WT_ARRAY_LEN(attrs) && !done; k++) {
            size_t al = strlen(attrs[k]);
            if (i + al <= n && memcmp(s + i, attrs[k], al) == 0 && (i == 0 || s[i - 1] == ' ')) {
                const char *v = s + i + al, *e = memchr(v, '"', n - (i + al));
                if (!e)
                    break;
                wt_buf_append(o, s + i, al);
                put_translated(o, v, (size_t)(e - v), '"');
                i = (size_t)(e - s);
                done = true;
            }
        }
        if (!done && i + 9 <= n && memcmp(s + i, "confirm('", 9) == 0) {
            const char *v = s + i + 9, *e = v;
            while (e < s + n && *e != '\'')
                e += (*e == '\\' && e + 1 < s + n) ? 2 : 1;
            wt_buf_append(o, s + i, 9);
            put_translated(o, v, (size_t)(e - v), '\'');
            i = (size_t)(e - s);
            done = true;
        }
        if (!done)
            wt_buf_append(o, s + i++, 1);
    }
}

static void translate_page(wt_buf *body)
{
    if (!wt_lang_code()[0] || !body->data)
        return;
    wt_buf o = {0};
    const char *s = body->data, *end = s + body->len;
    while (s < end) {
        if (*s == '<') {
            const char *e = memchr(s, '>', (size_t)(end - s));
            e = e ? e + 1 : end;
            put_tag(&o, s, (size_t)(e - s));
            bool script = (size_t)(e - s) >= 7 && _strnicmp(s, "<script", 7) == 0;
            bool style = (size_t)(e - s) >= 6 && _strnicmp(s, "<style", 6) == 0;
            s = e;
            if (script || style) { /* copied as it is, up to its end tag */
                const char *close = script ? "</script" : "</style";
                const char *x = s;
                while (x < end && _strnicmp(x, close, strlen(close)) != 0)
                    x++;
                wt_buf_append(&o, s, (size_t)(x - s));
                s = x;
            }
        } else {
            const char *e = memchr(s, '<', (size_t)(end - s));
            e = e ? e : end;
            put_text_node(&o, s, (size_t)(e - s));
            s = e;
        }
    }
    wt_buf_free(body);
    *body = o;
}

static void page_end(lan_req *r)
{
    out(r, "</div></body></html>");
    translate_page(&r->body);
}


void lan_error_page(lan_req *r, int status, const char *fmt, ...)
{
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    r->status = status;
    r->body.len = 0;
    r->err = NULL;
    r->ok = NULL;
    page_begin(r, NULL, "Problem", NULL);
    out(r, "<div class=\"msg err\">%s</div><p><a href=\"javascript:history.back()\">Go back</a>"
           " &middot; <a href=\"/tickets\">Tickets</a></p>",
        E(msg));
    page_end(r);
}

static const char *status_text(wt_status st)
{
    switch (st) {
    case WT_ERR_NOT_FOUND: return "it wasn't found";
    case WT_ERR_INVALID: return "a value isn't valid";
    case WT_ERR_BUSY: return "another computer is saving right now; try again in a moment";
    case WT_ERR_IO: return "a data file couldn't be read or written";
    case WT_ERR_PARSE: return "a data file is damaged";
    default: return wt_status_str(st);
    }
}

/* Who the activity log names for changes made from this browser. */
static void set_actor(const lan_req *r, wt_db *db)
{
    char who[WT_ACTIVITY_WHO];
    if (r->who[0])
        snprintf(who, sizeof who, "%s (network)", r->who);
    else
        WT_SET(who, "Network ticket view");
    wt_db_set_actor(db, who);
}

static bool open_db(lan_req *r, wt_db *db, bool write)
{
    wt_db_error e = {0};
    wt_status st = wt_db_open(db, r->dir, write, &e);
    if (st == WT_OK) {
        if (write) {
            set_actor(r, db);
        }
        return true;
    }
    if (e.file && e.line)
        lan_error_page(r, 503, "The tickets couldn't be opened: %s line %zu: %s.", e.file,
                       e.line, status_text(st));
    else
        lan_error_page(r, 503, "The tickets couldn't be opened: %s.", status_text(st));
    return false;
}

/* Save, upload the WebLink files when automatic upload is on, and close. */
static bool commit(lan_req *r, wt_db *db)
{
    wt_status st = wt_db_save(db);
    if (st == WT_OK)
        wt_weblink_publish_async(db);
    wt_db_close(db);
    if (st != WT_OK) {
        lan_error_page(r, 500, "The change couldn't be saved: %s.", status_text(st));
        return false;
    }
    return true;
}

static const char *money(const wt_db *db, wt_cents v)
{
    char m[24];
    wt_format_fixed2(v < 0 ? -v : v, m);
    return F("%s%s%s", v < 0 ? "-" : "", db->settings.currency, m);
}

static const char *date_time(wt_date d, int minutes)
{
    if (!wt_date_is_set(d))
        return "";
    char ds[11], ts[6] = "";
    wt_date_format(d, ds);
    if (minutes >= 0)
        wt_time_format(minutes, ts);
    return F("%s%s%s", ds, ts[0] ? " " : "", ts);
}

static const char *device_of(const wt_ticket *t)
{
    return F("%s%s%s", t->manufacturer, t->manufacturer[0] && t->model[0] ? " " : "",
             t->model);
}

/* The ticket number from ?no=, normalised; false with an error page. */
static bool ticket_no(lan_req *r, char no[WT_TICKET_NO_LEN + 1])
{
    if (wt_ticket_normalize_no(PV(r, "no", ""), no) != WT_OK) {
        lan_error_page(r, 400, "That isn't a ticket number.");
        return false;
    }
    return true;
}

/* ----------------------------------------------------------- the list */

static bool digits_match(const char *phone, const char *q)
{
    char d[32];
    size_t n = 0;
    for (const char *p = phone; *p && n + 1 < sizeof d; p++)
        if (*p >= '0' && *p <= '9')
            d[n++] = *p;
    d[n] = '\0';
    return n && strstr(d, q) != NULL;
}

static bool contains(const char *hay, const char *q)
{
    size_t n = strlen(q);
    for (; *hay; hay++)
        if (_strnicmp(hay, q, n) == 0)
            return true;
    return false;
}

/* The home screen's four counters, above the ticket list. Each opens what it
 * counts: the tickets in progress, today's (in the list, newest first), the completed
 * ones, or the ticket booked in last. */
static void counters(lan_req *r, const wt_db *db)
{
    wt_date today = wt_date_today();
    wt_ticket_counts tc;
    wt_ticket_counts_get(db, db->dir, today, &tc);
    out(r, "<div class=\"stats\">"
           "<div class=\"s\"><a class=\"stat blue\" href=\"/tickets?show=progress\"><b>%d</b><span>In progress tickets</span></a></div>"
           "<div class=\"s\"><a class=\"stat yellow\" href=\"/tickets\"><b>%d</b><span>Booked in today</span></a></div>"
           "<div class=\"s\"><a class=\"stat green\" href=\"/tickets?show=done\"><b>%d</b><span>Completed today</span></a></div>",
        tc.in_progress, tc.booked_today, tc.completed_today);
    const wt_ticket *t = tc.last;
    if (!t) {
        out(r, "<div class=\"s\"><div class=\"stat red\"><b>&mdash;</b><span>Last ticket booked at</span></div></div></div>");
        return;
    }
    char day[24], tm[6] = "";
    if (wt_date_compare(t->received, today) == 0)
        WT_SET(day, "Today");
    else if (wt_date_compare(t->received, wt_date_add_days(today, -1)) == 0)
        WT_SET(day, "Yesterday");
    else
        wt_date_format_short(t->received, db->settings.date_order, day);
    if (t->received_time >= 0)
        wt_time_format(t->received_time, tm);
    out(r, "<div class=\"s\"><a class=\"stat red\" href=\"/ticket?no=%s\"><b>%s</b><span>Last ticket booked at</span>"
           "<i>%s#%s</i></a></div></div>",
        t->number, tm[0] ? tm : day, tm[0] ? F("<em>%s</em> &middot; ", day) : "", t->number);
}

static void route_tickets(lan_req *r)
{
    wt_db db;
    if (!open_db(r, &db, false))
        return;
    const char *show = PV(r, "show", "open");
    if (strcmp(show, "progress") && strcmp(show, "pending") && strcmp(show, "done") && strcmp(show, "all"))
        show = "open";
    const char *find = PV(r, "find", "");
    bool all_digits = find[0] != '\0';
    for (const char *p = find; *p; p++)
        all_digits = all_digits && *p >= '0' && *p <= '9';

    page_begin(r, &db, "Tickets", show);
    counters(r, &db);
    static const char *const titles[][2] = {{"open", "Open tickets"},
                                            {"progress", "In progress tickets"},
                                            {"pending", "Pending tickets (work not complete)"},
                                            {"done", "Completed, waiting for collection"},
                                            {"all", "All tickets"}};
    const char *title = "Open tickets";
    for (size_t i = 0; i < WT_ARRAY_LEN(titles); i++)
        if (strcmp(show, titles[i][0]) == 0)
            title = titles[i][1];
    out(r, "<div class=\"head\"><h1>%s</h1></div>", title);
    out(r, "<div class=\"tools\"><form method=\"get\" action=\"/tickets\">"
           "<input type=\"hidden\" name=\"show\" value=\"%s\">"
           "<input type=\"text\" name=\"find\" value=\"%s\" size=\"34\" "
           "placeholder=\"Ticket, customer, phone or device\"> "
           "<button type=\"submit\">Find</button>%s</form>"
           "<div class=\"keys\"><span class=\"key pending\"></span>Pending"
           "<span class=\"key done\"></span>Completed"
           "<span class=\"key stopped\"></span>Not going ahead"
           "<span class=\"key closed\"></span>Closed</div></div>",
        show, E(find),
        find[0] ? F(" <a class=\"btn plain\" href=\"/tickets?show=%s\">Clear</a>", show) : "");

    out(r, "<div class=\"table\"><table class=\"list stack\"><tr><th>Ticket</th><th>Booked in</th>"
           "<th>Customer</th><th>Device</th><th>Fault</th><th>Status</th>"
           "<th class=\"n\">Estimate</th></tr>");
    size_t shown = 0, limit = strcmp(show, "all") == 0 && !find[0] ? 300 : 2000;
    for (size_t k = db.ntickets; k-- > 0 && shown < limit;) { /* newest first */
        const wt_ticket *t = &db.tickets[k];
        if (t->sale)
            continue;
        if (strcmp(show, "all") != 0 && t->closed)
            continue;
        if (strcmp(show, "progress") == 0 && !wt_ticket_in_progress(t))
            continue;
        if (strcmp(show, "pending") == 0 && t->completed)
            continue;
        if (strcmp(show, "done") == 0 && !t->completed)
            continue;
        const wt_customer *c = wt_db_customer(&db, t->customer_no);
        if (find[0]) {
            bool hit = wt_ticket_matches(t, find) || contains(t->model, find) ||
                       contains(t->description, find) || contains(t->serial, find) ||
                       (c && contains(c->name, find)) ||
                       (c && all_digits && strlen(find) >= 4 &&
                        (digits_match(c->phone, find) || digits_match(c->mobile, find)));
            if (!hit)
                continue;
        }
        const char *cls = t->closed                ? "closed"
                          : wt_ticket_stopped(t) ? "stopped"
                          : t->completed         ? "done"
                                                 : "pending";
        out(r, "<tr class=\"row %s\" onclick=\"location.href='/ticket?no=%s'\">"
               "<td class=\"nw\" data-l=\"Ticket\"><a href=\"/ticket?no=%s\">%s</a>%s</td>"
               "<td class=\"nw\" data-l=\"Booked in\">%s</td><td data-l=\"Customer\">%s</td>"
               "<td data-l=\"Device\">%s</td><td data-l=\"Fault\">%s</td><td data-l=\"Status\">%s</td>"
               "<td class=\"n\" data-l=\"Estimate\">%s</td></tr>",
            cls, t->number, t->number, t->number,
            t->priority ? " <span class=\"pri\" title=\"Priority\">!</span>" : "",
            E(date_time(t->received, -1)), E(c ? c->name : ""), E(device_of(t)),
            E(t->description), E(t->closed ? "Closed" : t->status),
            t->estimate > 0 ? money(&db, t->estimate) : "");
        shown++;
    }
    out(r, "</table>");
    if (!shown)
        out(r, "<div class=\"empty\">No tickets%s.</div>", find[0] ? " match that" : " here");
    out(r, "</div>");
    if (shown >= limit)
        out(r, "<p class=\"muted small\">Showing the newest %zu. Use Find for older ones.</p>",
            shown);
    out(r, "<p class=\"muted small\">%zu ticket%s &middot; this page updates by itself when "
           "tickets change.</p>",
        shown, shown == 1 ? "" : "s");
    out(r, "<div class=\"mark\">%s</div>", E(db.settings.shop_name));
    live_script(r, true);
    page_end(r);
    wt_db_close(&db);
}

/* --------------------------------------------------------- one ticket */

static const char *const k_statuses[] = {"In progress", "Waiting for parts",
                                         "Waiting for approval", "Estimate declined",
                                         "Beyond Economical Repair", "Work complete",
                                         "Ready for collection"};

/* The ticket's history card: the last few changes, or all with ?history=all. */
static void history_card(lan_req *r, const wt_db *db, const char *no)
{
    wt_activity *list;
    size_t n;
    if (wt_activity_load(db->dir, no, &list, &n) != WT_OK)
        return;
    bool all = strcmp(PV(r, "history", ""), "all") == 0;
    size_t shown = all || n <= 10 ? n : 10;
    if (!n)
        return;
    out(r, "<details class=\"card\" id=\"history\"%s><summary class=\"head2\"><h2>History</h2> "
           "<span class=\"muted small\">(%zu)</span></summary>", all ? " open" : "", n);
    out(r, "<div class=\"scroll\"><table class=\"list hist\"><tr><th>When</th><th>Who</th>"
           "<th>Change</th></tr>");
    for (size_t k = 0; k < shown; k++) {
        const wt_activity *a = &list[n - 1 - k]; /* newest first */
        char d[9], t[6], text[1200];
        wt_date_format_short(a->date, db->settings.date_order, d);
        wt_time_format(a->time, t);
        wt_activity_text(a, &db->settings, text, sizeof text);
        out(r, "<tr><td class=\"nw\">%s %s</td>", d, t);
        out(r, "<td>%s</td>", E(a->who));
        out(r, "<td>%s</td></tr>", E(text));
    }
    out(r, "</table></div>");
    if (shown < n)
        out(r, "<p class=\"small\" style=\"margin:8px 0 0\"><a href=\"/ticket?no=%s&amp;history=all"
               "#history\">Show all %zu changes</a></p>", no, n);
    out(r, "</details>");
    wt_activity_free(list, n);
}

/* The estimate approval card, and the booking-in checklist when it is used. */
static void booking_cards(lan_req *r, const wt_db *db, const wt_ticket *t, const wt_customer *c)
{
    char text[400];
    bool approval = !t->closed || t->approval != WT_APPROVAL_NONE;
    bool checks = db->settings.checklist || wt_check_any(t);
    bool pair = approval && checks; /* side by side */
    if (pair)
        out(r, "<div class=\"grid\"><div class=\"half\">");
    if (approval) {
        out(r, "<div class=\"card\"><h2>Estimate approval</h2>");
        wt_approval_text(t, &db->settings, text, sizeof text);
        out(r, "<p style=\"margin:0\"%s>%s</p>", text[0] ? "" : " class=\"muted\"",
            text[0] ? E(text) : "Nothing recorded yet.");
        if (wt_approval_outdated(t))
            out(r, "<div class=\"msg warn\" style=\"margin:10px 0 0\">The estimate has changed since the customer approved "
                   "it.</div>");
        if (!t->closed) {
            char price[24] = "";
            wt_cents v = t->estimate ? t->estimate : t->approval_amount;
            if (v > 0)
                wt_format_fixed2(v, price);
            out(r, "<details class=\"act\"><summary class=\"btn plain\">Record answer</summary>"
                   "<form method=\"post\" action=\"/ticket/approval\" class=\"addline\">"
                   "<input type=\"hidden\" name=\"no\" value=\"%s\"><select name=\"answer\">"
                   "<option value=\"approved\">Approved</option>"
                   "<option value=\"declined\"%s>Declined</option>"
                   "<option value=\"waiting\">Asked, waiting for an answer</option>"
                   "<option value=\"none\">Nothing recorded</option></select>",
                t->number, t->approval == WT_APPROVAL_DECLINED ? " selected" : "");
            out(r, "<input type=\"text\" name=\"price\" size=\"8\" value=\"%s\" "
                   "placeholder=\"Price given\" title=\"Price given\">"
                   "<input type=\"text\" name=\"by\" maxlength=\"60\" value=\"%s\" "
                   "placeholder=\"Who answered\" title=\"Who answered\" class=\"grow\">"
                   "<select name=\"method\" title=\"How\">",
                price, E(t->approval_by[0] ? t->approval_by : c ? c->name : ""));
            for (size_t i = 0; i < WT_APPROVAL_METHODS; i++)
                out(r, "<option value=\"%s\"%s>%s</option>", wt_approval_methods[i],
                    strcmp(t->approval_method, wt_approval_methods[i]) == 0 ? " selected" : "",
                    wt_approval_methods[i]);
            out(r, "</select><button type=\"submit\">Record answer</button></form></details>");
        }
        out(r, "</div>");
    }
    if (!checks)
        return;
    const char *end = pair ? "</div></div></div>" : "</div>";
    if (pair)
        out(r, "</div><div class=\"half\">");
    out(r, "<div class=\"card\"><h2>Booking-in checklist%s</h2>",
        t->closed ? "" : F(" <a class=\"edit\" href=\"/ticket/checklist?no=%s\">Edit checklist</a>",
                           t->number));
    if (!wt_check_any(t)) {
        out(r, "<p class=\"muted\" style=\"margin:0\">Nothing recorded yet.</p>%s", end);
        return;
    }
    out(r, "<table class=\"info\">");
    /* what needs attention first; what works is last */
    static const wt_check_answer order[] = {WT_CHECK_FAULT, WT_CHECK_UNTESTED, WT_CHECK_WORKS};
    if (t->condition[0])
        out(r, "<tr><th>Existing damage</th><td>%s</td></tr>", E(t->condition));
    for (size_t k = 0; k < WT_ARRAY_LEN(order); k++) {
        wt_check_answer a = order[k];
        char items[500];
        wt_check_list(t->checklist, a, items, sizeof items);
        if (items[0])
            out(r, "<tr><th>%s</th><td>%s</td></tr>", wt_check_answer_label(a),
                E(items));
    }
    out(r, "</table>%s", end);
}

static void route_ticket(lan_req *r)
{
    char no[WT_TICKET_NO_LEN + 1];
    if (!ticket_no(r, no))
        return;
    wt_db db;
    if (!open_db(r, &db, false))
        return;
    wt_ticket *t = wt_db_ticket(&db, no);
    if (!t || t->sale) {
        wt_db_close(&db);
        lan_error_page(r, 404, "There is no ticket %s.", no);
        return;
    }
    const wt_customer *c = wt_db_customer(&db, t->customer_no);
    page_begin(r, &db, F("Ticket %s", t->number), "");
    out(r, "<div id=\"changed\" class=\"msg warn\">This ticket has been changed on another "
           "computer. <a href=\"/ticket?no=%s\">Reload it</a> to see the changes.</div>",
        t->number);
    const char *badge =
        t->closed      ? "<span class=\"badge closed\">Closed</span>"
        : wt_ticket_stopped(t) ? F("<span class=\"badge stopped\">%s</span>", E(t->status))
        : t->completed ? F("<span class=\"badge done\">%s</span>", E(t->status[0] ? t->status
                                                                                 : "Complete"))
                       : F("<span class=\"badge\">%s</span>", E(t->status[0] ? t->status : "Open"));
    out(r, "<div class=\"head\"><h1>Ticket %s%s%s</h1>", t->number, badge,
        t->priority ? "<span class=\"badge pri\">Priority</span>" : "");
    if (!t->closed) {
        out(r, "<div class=\"acts\"><a class=\"btn blue\" href=\"/notify?no=%s\">Notify customer"
               "</a>",
            t->number);
        out(r, "<form class=\"inline\" method=\"post\" action=\"/ticket/complete\">"
               "<input type=\"hidden\" name=\"no\" value=\"%s\"><input type=\"hidden\" "
               "name=\"on\" value=\"%d\"><button%s type=\"submit\">%s</button></form></div>",
            t->number, t->completed ? 0 : 1, t->completed ? " class=\"plain\"" : "",
            t->completed ? "Mark not complete" : "Mark work complete");
    }
    out(r, "</div>");

    out(r, "<div class=\"grid\"><div class=\"half\"><div class=\"card\"><h2>Customer%s</h2>"
           "<table class=\"info\">",
        t->closed ? "" : F(" <a class=\"edit\" href=\"/customer/edit?no=%s\">Edit customer</a>", t->number));
    out(r, "<tr><th>Name</th><td>%s</td></tr>", E(c ? c->name : ""));
    if (c && (c->phone[0] || c->mobile[0]))
        out(r, "<tr><th>Contact number</th><td>%s</td></tr>",
            E(c->phone[0] ? c->phone : c->mobile));
    if (c && c->email[0])
        out(r, "<tr><th>Email</th><td>%s</td></tr>", E(c->email));
    out(r, "<tr><th>Booked in</th><td>%s</td></tr>", E(date_time(t->received, t->received_time)));
    if (wt_date_is_set(t->collect_date))
        out(r, "<tr><th>%s</th><td>%s</td></tr>", E(db.settings.collect_label),
            E(date_time(t->collect_date, t->collect_time)));
    if (t->estimate > 0)
        out(r, "<tr><th>Estimated cost</th><td>%s</td></tr>", money(&db, t->estimate));
    const wt_notification *n = wt_db_last_notification(&db, t->number);
    if (n)
        out(r, "<tr><th>Last notified</th><td>%s<br><span class=\"muted\">%s (%s)</span></td>"
               "</tr>",
            E(date_time(n->date, n->time)), wt_note_kind_label(n->kind),
            wt_note_method_label(n->method));
    out(r, "</table></div></div><div class=\"half\"><div class=\"card\"><h2>Device%s</h2>"
           "<table class=\"info\">",
        t->closed ? "" : F(" <a class=\"edit\" href=\"/ticket/edit?no=%s\">Edit details</a>", t->number));
    out(r, "<tr><th>Device</th><td>%s</td></tr>", E(device_of(t)));
    if (t->serial[0])
        out(r, "<tr><th>%s</th><td>%s</td></tr>", E(db.settings.serial_label), E(t->serial));
    if (t->device_password[0])
        out(r, "<tr><th>Password / PIN</th><td>%s</td></tr>", E(t->device_password));
    out(r, "<tr><th>Fault</th><td>%s</td></tr>", E(t->description));
    if (t->work_required[0])
        out(r, "<tr><th>Work required</th><td class=\"pl\">%s</td></tr>", E(t->work_required));
    if (!t->closed) {
        out(r, "<tr><th>Status</th><td><form method=\"post\" action=\"/ticket/status\" class=\"set\" "
               "autocomplete=\"off\"><input type=\"hidden\" name=\"no\" value=\"%s\"><select name=\"status\" "
               "onchange=\"document.getElementById('set').style.display=''\">",
            t->number);
        bool listed = false;
        for (size_t i = 0; i < WT_ARRAY_LEN(k_statuses); i++) {
            bool sel = _stricmp(t->status, k_statuses[i]) == 0;
            listed = listed || sel;
            out(r, "<option value=\"%s\"%s>%s</option>", k_statuses[i], sel ? " selected" : "",
                k_statuses[i]);
        }
        if (!listed && t->status[0])
            out(r, "<option selected>%s</option>", E(t->status));
        out(r, "</select><button id=\"set\" type=\"submit\">Set</button></form>"
               /* only wanted once another status is chosen */
               "<script>document.getElementById('set').style.display='none';</script></td></tr>");
    }
    out(r, "</table></div></div></div>");

    booking_cards(r, &db, t, c);

    /* notes */
    out(r, "<div class=\"card\"><h2>Notes</h2>");
    {
        size_t ns[MAX_NOTES], nl[MAX_NOTES];
        size_t nn = note_split(t->notes, ns, nl);
        if (!nn && t->closed)
            out(r, "<p class=\"muted\" style=\"margin:0\">No notes yet.</p>");
        if (nn)
            out(r, "<div class=\"notelist\">");
        for (size_t i = 0; i < nn; i++) {
            char one[WT_LONG_TEXT];
            snprintf(one, sizeof one, "%.*s", (int)nl[i], t->notes + ns[i]);
            out(r, "<div class=\"note\"><div class=\"nt\">%s</div>", E(note_unindent(one)));
            if (!t->closed)
                out(r, "<div class=\"na\"><a class=\"btn plain sm\" "
                       "href=\"/ticket/note/edit?no=%s&amp;i=%zu\">Edit</a>"
                       "<form class=\"inline\" method=\"post\" action=\"/ticket/note/delete\" "
                       "onsubmit=\"return confirm('Delete this note?')\">"
                       "<input type=\"hidden\" name=\"no\" value=\"%s\">"
                       "<input type=\"hidden\" name=\"i\" value=\"%zu\">"
                       "<input type=\"hidden\" name=\"d\" value=\"%s\">"
                       "<button class=\"plain sm\" type=\"submit\">Delete</button></form></div>",
                    t->number, i, t->number, i, E(one));
            out(r, "</div>");
        }
        if (nn)
            out(r, "</div>");
    }
    if (!t->closed)
        out(r, "<form method=\"post\" action=\"/ticket/note\" class=\"addnote\">"
               "<input type=\"hidden\" name=\"no\" value=\"%s\">"
               "<textarea name=\"note\" maxlength=\"900\" required placeholder=\"Add a note\"></textarea>"
               "<input type=\"text\" name=\"who\" value=\"%s\" maxlength=\"30\" size=\"16\" "
               "placeholder=\"Your name\" title=\"Your name\">"
               "<button class=\"plain\" type=\"submit\">Add note</button></form>",
            t->number, E(r->who));
    else
        out(r, "<p class=\"muted small\">This ticket is closed, so it can't be changed here."
               "</p>");
    out(r, "</div>");

    /* charges */
    out(r, "<div class=\"card\"><h2>Charges</h2>");
    if (!t->ncharges) {
        out(r, "<p class=\"muted\" style=\"margin:0\">None yet.</p>");
    } else {
        out(r, "<div class=\"scroll\"><table class=\"list\"><tr><th>Description</th><th class=\"n\">Qty</th>"
               "<th class=\"n\">Each</th><th class=\"n\">Amount</th>%s</tr>",
            t->closed ? "" : "<th></th>");
        for (size_t i = 0; i < t->ncharges; i++) {
            const wt_charge *ch = &t->charges[i];
            const char *qty = "", *each = "";
            if (ch->kind == WT_CHARGE_LABOUR_HOURLY) {
                qty = F("%lld:%02lld h", (long long)(ch->quantity / 60),
                        (long long)(ch->quantity % 60));
                each = F("%s/h", money(&db, ch->unit));
            } else if (ch->kind == WT_CHARGE_STOCK) {
                qty = F("%lld", (long long)ch->quantity);
                each = money(&db, ch->unit);
            } else if (ch->kind == WT_CHARGE_PERCENT) {
                char p[24];
                wt_format_fixed2(ch->quantity, p);
                qty = F("%s%%", p);
            }
            out(r, "<tr><td>%s</td><td class=\"n\">%s</td><td class=\"n\">%s</td>"
                   "<td class=\"n\">%s</td>",
                E(ch->description), qty, each, money(&db, wt_ticket_line_amount(t, i)));
            if (!t->closed)
                out(r, "<td class=\"n\"><form class=\"inline\" method=\"post\" "
                       "action=\"/ticket/charge\" onsubmit=\"return confirm('Remove this "
                       "charge?')\"><input type=\"hidden\" name=\"no\" value=\"%s\">"
                       "<input type=\"hidden\" name=\"remove\" value=\"%zu\"><input "
                       "type=\"hidden\" name=\"d\" value=\"%s\"><button class=\"x sm\" "
                       "type=\"submit\" title=\"Remove\">&times;</button></form></td>",
                    t->number, i, E(ch->description));
            out(r, "</tr>");
        }
        const char *pad = t->closed ? "<td></td><td></td>" : "<td></td><td></td>";
        const char *tail = t->closed ? "" : "<td></td>";
        wt_totals tt = wt_ticket_totals(t, db.settings.tax_rate_bp);
        if (tt.tax)
            out(r, "<tr><td>Tax</td>%s<td class=\"n\">%s</td>%s</tr>", pad, money(&db, tt.tax),
                tail);
        if (tt.discount)
            out(r, "<tr><td>Discount</td>%s<td class=\"n\">-%s</td>%s</tr>", pad,
                money(&db, tt.discount), tail);
        out(r, "<tr class=\"tot\"><td>Total</td>%s<td class=\"n\">%s</td>%s</tr>", pad,
            money(&db, tt.total), tail);
        if (tt.deposit)
            out(r, "<tr><td>Deposit paid</td>%s<td class=\"n\">%s</td>%s</tr>"
                   "<tr class=\"tot\"><td>Balance</td>%s<td class=\"n\">%s</td>%s</tr>",
                pad, money(&db, tt.deposit), tail, pad, money(&db, tt.balance), tail);
        out(r, "</table></div>");
    }
    if (!t->closed) {
        char rate[24];
        wt_format_fixed2(db.settings.labour_rate, rate);
        /* open again after adding one: there are often several */
        out(r, "<details class=\"act\"%s><summary class=\"btn plain\">Add charge</summary>",
            PV(r, "add", "")[0] ? " open" : "");
        out(r, "<form method=\"post\" action=\"/ticket/charge\" class=\"addline\">"
               "<input type=\"hidden\" name=\"no\" value=\"%s\">"
               "<select name=\"type\" id=\"ctype\" onchange=\"chType()\">"
               "<option value=\"part\">Part</option>"
               "<option value=\"stock\">Stock item</option>"
               "<option value=\"flat\">Labour (fixed)</option>"
               "<option value=\"labour\">Labour (hourly)</option></select>"
               "<input type=\"text\" name=\"desc\" id=\"cdesc\" maxlength=\"60\" "
               "placeholder=\"Description\" class=\"grow\">"
               "<input type=\"text\" name=\"item\" id=\"citem\" maxlength=\"40\" "
               "placeholder=\"Stock number or name\" class=\"grow\" style=\"display:none\">"
               "<input type=\"text\" name=\"qty\" id=\"cqty\" value=\"1\" size=\"4\" "
               "title=\"Quantity\">"
               "<input type=\"text\" name=\"hours\" id=\"chours\" size=\"5\" "
               "placeholder=\"1:30\" title=\"Time, hours:minutes\" style=\"display:none\">"
               "<input type=\"text\" name=\"price\" id=\"cprice\" size=\"8\" "
               "placeholder=\"Price\" data-rate=\"%s\">"
               "<button type=\"submit\">Add charge</button></form></details>"
               "<script>function chType(){var t=document.getElementById('ctype').value,"
               "g=function(i){return document.getElementById(i)},s=function(i,v){"
               "g(i).style.display=v?'':'none'};s('cdesc',t!='stock');s('citem',t=='stock');"
               "s('cqty',t=='part'||t=='stock');s('chours',t=='labour');"
               "var p=g('cprice');p.placeholder=t=='labour'?'Rate/h':t=='stock'?"
               "'Price (blank = stock price)':'Price';if(t=='labour'&&!p.value)"
               "p.value=p.getAttribute('data-rate');}</script>",
            t->number, rate);
    }
    out(r, "</div>");
    history_card(r, &db, t->number);
    out(r, "<p><a href=\"/tickets\">&larr; Back to the tickets</a></p>");
    live_script(r, true);
    page_end(r);
    wt_db_close(&db);
}

/* Opens the ticket from ?no= for writing; false (with an error page) when it
 * can't be changed. */
static wt_ticket *ticket_for_change(lan_req *r, wt_db *db, char no[WT_TICKET_NO_LEN + 1])
{
    if (!r->post) {
        redirect(r, "/tickets");
        return NULL;
    }
    if (!ticket_no(r, no) || !open_db(r, db, true))
        return NULL;
    wt_ticket *t = wt_db_ticket(db, no);
    if (!t || t->sale) {
        wt_db_close(db);
        lan_error_page(r, 404, "There is no ticket %s.", no);
        return NULL;
    }
    if (t->closed) {
        wt_db_close(db);
        lan_error_page(r, 400, "Ticket %s is closed, so it can't be changed.", no);
        return NULL;
    }
    return t;
}

/* Remember the technician's name in this browser for a year. */
static void remember_who(lan_req *r, const char *who)
{
    char clean[31];
    size_t w = 0;
    for (const char *p = who; *p && w + 1 < sizeof clean; p++)
        if ((unsigned char)*p >= ' ')
            clean[w++] = *p;
    clean[w] = '\0';
    while (w && clean[w - 1] == ' ')
        clean[--w] = '\0';
    WT_SET(r->who, clean);
    wt_buf_puts(&r->head, "Set-Cookie: who=");
    wt_buf_puts(&r->head, U(clean));
    wt_buf_puts(&r->head, "; Path=/; Max-Age=31536000; SameSite=Strict\r\n");
}

static void route_note(lan_req *r)
{
    char no[WT_TICKET_NO_LEN + 1];
    wt_db db;
    wt_ticket *t = ticket_for_change(r, &db, no);
    if (!t)
        return;
    if (P(r, "who")) {
        remember_who(r, P(r, "who"));
        set_actor(r, &db);
    }

    /* the note, without tabs or other control characters, line breaks kept */
    const char *in = PV(r, "note", "");
    char text[WT_LONG_TEXT];
    size_t w = 0;
    for (const char *p = in; *p && w + 2 < sizeof text; p++) {
        unsigned char ch = (unsigned char)*p;
        if (ch == '\r')
            continue;
        if (ch == '\n') {
            text[w++] = '\r';
            text[w++] = '\n';
        } else {
            text[w++] = ch < ' ' ? ' ' : (char)ch;
        }
    }
    text[w] = '\0';
    while (w && (text[w - 1] == ' ' || text[w - 1] == '\n' || text[w - 1] == '\r'))
        text[--w] = '\0';
    const char *start = text;
    while (*start == ' ' || *start == '\r' || *start == '\n')
        start++;
    if (!*start) {
        wt_db_close(&db);
        redirect(r, "/ticket?no=%s&msg=%s", no, U("The note was empty, so nothing was added."));
        return;
    }
    char body[WT_LONG_TEXT];
    wt_strcpy(body, sizeof body, start);
    note_indent(body, sizeof body);
    char ds[11], ts[6];
    wt_date_format(wt_date_today(), ds);
    wt_time_format(wt_time_now(), ts);
    char line[WT_LONG_TEXT + 80];
    snprintf(line, sizeof line, "%s%s %s%s%s: %s", t->notes[0] ? "\r\n" : "", ds, ts,
             r->who[0] ? " " : "", r->who, body);
    if (strlen(t->notes) + strlen(line) >= sizeof t->notes) {
        wt_db_close(&db);
        lan_error_page(r, 400, "The notes on ticket %s are full (%d characters). Tidy them up in "
                               "Bookr on the main PC, then add this note again.",
                       no, WT_LONG_TEXT - 1);
        return;
    }
    strcat(t->notes, line);
    if (commit(r, &db))
        redirect(r, "/ticket?no=%s&msg=%s", no, U("Note added."));
}

/* Finds note i and checks it still reads as the page showed it; on a mismatch the
   browser goes back to the ticket with a message and false is returned. */
static bool note_find(lan_req *r, wt_db *db, wt_ticket *t, size_t *at, size_t *len)
{
    size_t start[MAX_NOTES], nlen[MAX_NOTES];
    size_t n = note_split(t->notes, start, nlen);
    char *end;
    unsigned long i = strtoul(PV(r, "i", "x"), &end, 10);
    char was[WT_LONG_TEXT * 2];
    note_clean(PV(r, "d", ""), was, sizeof was);
    if (*end || i >= n || strlen(was) != nlen[i] ||
        memcmp(t->notes + start[i], was, nlen[i]) != 0) {
        wt_db_close(db);
        redirect(r, "/ticket?no=%s&err=%s", t->number,
                 U("That note has changed on another computer. Check the notes and try "
                   "again."));
        return false;
    }
    *at = start[i];
    *len = nlen[i];
    return true;
}

/* Replaces the note at [at, at+len) with text ("" removes it with its line break). */
static bool note_replace(wt_ticket *t, size_t at, size_t len, const char *text)
{
    char out_[WT_LONG_TEXT * 2];
    size_t cut_from = at, cut_to = at + len;
    if (!text[0]) { /* take a line break with it */
        const char *p = t->notes + cut_to;
        if (p[0] == '\r' && p[1] == '\n')
            cut_to += 2;
        else if (p[0] == '\n')
            cut_to += 1;
        else if (cut_from >= 2 && t->notes[cut_from - 2] == '\r' && t->notes[cut_from - 1] == '\n')
            cut_from -= 2;
        else if (cut_from >= 1 && t->notes[cut_from - 1] == '\n')
            cut_from -= 1;
    }
    int n = snprintf(out_, sizeof out_, "%.*s%s%s", (int)cut_from, t->notes, text,
                     t->notes + cut_to);
    if (n < 0 || (size_t)n >= sizeof t->notes)
        return false;
    memcpy(t->notes, out_, (size_t)n + 1);
    return true;
}

static void route_note_edit(lan_req *r)
{
    char no[WT_TICKET_NO_LEN + 1];
    wt_db db;
    wt_ticket *t;
    if (!r->post) {
        if (!ticket_no(r, no) || !open_db(r, &db, false))
            return;
        t = wt_db_ticket(&db, no);
        if (!t || t->sale || t->closed) {
            wt_db_close(&db);
            lan_error_page(r, t ? 400 : 404, t ? "Ticket %s is closed, so it can't be changed."
                                               : "There is no ticket %s.",
                           no);
            return;
        }
        size_t start[MAX_NOTES], len[MAX_NOTES];
        size_t n = note_split(t->notes, start, len);
        char *end;
        unsigned long i = strtoul(PV(r, "i", "x"), &end, 10);
        if (*end || i >= n) {
            wt_db_close(&db);
            redirect(r, "/ticket?no=%s&err=%s", no,
                     U("That note has changed on another computer. Check the notes and try "
                       "again."));
            return;
        }
        char text[WT_LONG_TEXT];
        snprintf(text, sizeof text, "%.*s", (int)len[i], t->notes + start[i]);
        page_begin(r, &db, F("Edit note - ticket %s", no), "");
        out(r, "<div class=\"head\"><h1>Edit note <span class=\"muted\">&middot; "
               "<a href=\"/ticket?no=%s\">back to ticket %s</a></span></h1></div>",
            no, no);
        out(r, "<form method=\"post\" action=\"/ticket/note/edit\"><input type=\"hidden\" "
               "name=\"no\" value=\"%s\"><input type=\"hidden\" name=\"i\" value=\"%lu\">"
               "<input type=\"hidden\" name=\"d\" value=\"%s\"><div class=\"card\"><h2>Note</h2>"
               "<textarea name=\"text\" rows=\"6\" maxlength=\"999\">%s</textarea></div>"
               "<div class=\"line\"><button type=\"submit\">Save note</button>"
               "<a class=\"btn plain\" href=\"/ticket?no=%s\">Cancel</a></div></form>",
            no, i, E(text), E(note_unindent(text)), no);
        page_end(r);
        wt_db_close(&db);
        return;
    }
    if (!(t = ticket_for_change(r, &db, no)))
        return;
    size_t at, len;
    if (!note_find(r, &db, t, &at, &len))
        return;
    char text[WT_LONG_TEXT];
    note_clean(PV(r, "text", ""), text, sizeof text);
    note_indent(text, sizeof text);
    if (!note_replace(t, at, len, text)) {
        wt_db_close(&db);
        redirect(r, "/ticket?no=%s&err=%s", no,
                 U(F("That would make the notes longer than %d characters.", WT_LONG_TEXT - 1)));
        return;
    }
    if (commit(r, &db))
        redirect(r, "/ticket?no=%s&msg=%s", no, U(text[0] ? "Note saved." : "Note deleted."));
}

static void route_note_delete(lan_req *r)
{
    char no[WT_TICKET_NO_LEN + 1];
    wt_db db;
    wt_ticket *t = ticket_for_change(r, &db, no);
    if (!t)
        return;
    size_t at, len;
    if (!note_find(r, &db, t, &at, &len))
        return;
    note_replace(t, at, len, "");
    if (commit(r, &db))
        redirect(r, "/ticket?no=%s&msg=%s", no, U("Note deleted."));
}

static void route_status(lan_req *r)
{
    char no[WT_TICKET_NO_LEN + 1];
    wt_db db;
    wt_ticket *t = ticket_for_change(r, &db, no);
    if (!t)
        return;
    const char *st = PV(r, "status", "");
    if (!st[0] || strlen(st) >= sizeof t->status) {
        wt_db_close(&db);
        lan_error_page(r, 400, "Choose a status.");
        return;
    }
    WT_SET(t->status, st);
    /* the tick follows the status both ways, as in the ticket window */
    t->completed = _stricmp(st, "Work complete") == 0 ||
                   _stricmp(st, "Ready for collection") == 0 || wt_status_stopped(st);
    if (commit(r, &db))
        redirect(r, "/ticket?no=%s&msg=%s", no, U(F("Status set to %s.", st)));
}

/* ------------------------------------------------- edit a ticket's details */

/* A one-line text field: control characters dropped, spaces trimmed.
 * Returns false (and shows an error) when it is too long. */
static bool take_line(lan_req *r, const char *name, const char *label, char *dst, size_t size)
{
    const char *in = PV(r, name, "");
    char buf[WT_LONG_TEXT];
    size_t w = 0;
    for (const char *p = in; *p && w + 1 < sizeof buf; p++)
        buf[w++] = (unsigned char)*p < ' ' ? ' ' : *p;
    buf[w] = '\0';
    while (w && buf[w - 1] == ' ')
        buf[--w] = '\0';
    const char *s = buf;
    while (*s == ' ')
        s++;
    if (strlen(s) >= size) {
        r->err = F("%s is too long (at most %zu characters).", label, size - 1);
        return false;
    }
    wt_strcpy(dst, size, s);
    return true;
}

/* Several lines (work required): line breaks kept as CR LF. */
static bool take_text(lan_req *r, const char *name, const char *label, char *dst, size_t size)
{
    const char *in = PV(r, name, "");
    size_t w = 0;
    for (const char *p = in; *p; p++) {
        unsigned char ch = (unsigned char)*p;
        if (ch == '\r')
            continue;
        if (w + 3 >= size) {
            r->err = F("%s is too long (at most %zu characters).", label, size - 1);
            return false;
        }
        if (ch == '\n') {
            dst[w++] = '\r';
            dst[w++] = '\n';
        } else {
            dst[w++] = ch < ' ' ? ' ' : (char)ch;
        }
    }
    dst[w] = '\0';
    while (w && (dst[w - 1] == ' ' || dst[w - 1] == '\n' || dst[w - 1] == '\r'))
        dst[--w] = '\0';
    return true;
}

/* A money amount: blank = 0 when blank_ok. Accepts a leading currency sign. */
static bool take_money(lan_req *r, const char *v, const char *label, bool blank_ok,
                       wt_cents *out_v)
{
    while (*v == ' ')
        v++;
    if (!*v) {
        if (blank_ok) {
            *out_v = 0;
            return true;
        }
        r->err = F("Give the %s.", label);
        return false;
    }
    /* skip a currency symbol such as $ or the UTF-8 pound sign */
    while (*v && !(*v >= '0' && *v <= '9') && *v != '.' && *v != '-')
        v++;
    int64_t x;
    if (wt_parse_fixed2(v, &x) != WT_OK || x < 0) {
        r->err = F("The %s isn't a valid amount.", label);
        return false;
    }
    *out_v = x;
    return true;
}

static void edit_form(lan_req *r, const wt_db *db, const wt_ticket *t, const wt_ticket *shown)
{
    char est[24] = "", cd[11] = "", ct[6] = "";
    if (shown->estimate > 0)
        wt_format_fixed2(shown->estimate, est);
    if (wt_date_is_set(shown->collect_date))
        wt_date_format(shown->collect_date, cd);
    if (shown->collect_time >= 0)
        wt_time_format(shown->collect_time, ct);
    page_begin(r, db, F("Edit ticket %s", t->number), "");
    out(r, "<div class=\"head\"><h1>Edit ticket %s <span class=\"muted\">&middot; "
           "<a href=\"/ticket?no=%s\">back to the ticket</a></span></h1></div>",
        t->number, t->number);
    out(r, "<form method=\"post\" action=\"/ticket/edit\"><input type=\"hidden\" name=\"no\" "
           "value=\"%s\"><div class=\"grid\"><div class=\"half\"><div class=\"card\">"
           "<h2>Device</h2><table class=\"info form\">",
        t->number);
    out(r, "<tr><th>Manufacturer</th><td><input type=\"text\" name=\"manufacturer\" "
           "maxlength=\"30\" value=\"%s\"></td></tr>",
        E(shown->manufacturer));
    out(r, "<tr><th>Model</th><td><input type=\"text\" name=\"model\" maxlength=\"30\" "
           "value=\"%s\"></td></tr>",
        E(shown->model));
    out(r, "<tr><th>%s</th><td><input type=\"text\" name=\"serial\" maxlength=\"20\" "
           "value=\"%s\"></td></tr>",
        E(db->settings.serial_label), E(shown->serial));
    out(r, "<tr><th>Password / PIN</th><td><input type=\"text\" name=\"device_password\" "
           "maxlength=\"40\" value=\"%s\"></td></tr>",
        E(shown->device_password));
    out(r, "<tr><th>Fault</th><td><input type=\"text\" name=\"description\" maxlength=\"40\" "
           "value=\"%s\"></td></tr>",
        E(shown->description));
    out(r, "</table></div></div><div class=\"half\"><div class=\"card\"><h2>Booking</h2>"
           "<table class=\"info form\">");
    out(r, "<tr><th>Estimated cost</th><td><input type=\"text\" name=\"estimate\" "
           "class=\"short\" size=\"10\" value=\"%s\" placeholder=\"0.00\"></td></tr>",
        est);
    out(r, "<tr><th>%s</th><td><input type=\"text\" name=\"collect_date\" class=\"short\" size=\"10\" "
           "value=\"%s\" placeholder=\"YYYY-MM-DD\"> <input type=\"text\" "
           "name=\"collect_time\" class=\"short\" size=\"5\" value=\"%s\" placeholder=\"HH:MM\"></td></tr>",
        E(db->settings.collect_label), cd, ct);
    out(r, "<tr><th>Priority</th><td><label class=\"chk\"><input type=\"checkbox\" "
           "name=\"priority\" value=\"1\"%s> Priority job</label></td></tr>",
        shown->priority ? " checked" : "");
    out(r, "</table></div></div></div>");
    out(r, "<div class=\"card\"><h2>Work required</h2><textarea name=\"work_required\" "
           "rows=\"4\" maxlength=\"999\">%s</textarea></div>",
        E(shown->work_required));
    out(r, "<div class=\"line\"><button type=\"submit\">Save changes</button>"
           "<a class=\"btn plain\" href=\"/ticket?no=%s\">Cancel</a></div></form>",
        t->number);
    page_end(r);
}

static void route_edit(lan_req *r)
{
    char no[WT_TICKET_NO_LEN + 1];
    wt_db db;
    if (!r->post) {
        if (!ticket_no(r, no) || !open_db(r, &db, false))
            return;
        wt_ticket *t = wt_db_ticket(&db, no);
        if (!t || t->sale || t->closed) {
            wt_db_close(&db);
            lan_error_page(r, t ? 400 : 404, t ? "Ticket %s is closed, so it can't be changed."
                                               : "There is no ticket %s.",
                           no);
            return;
        }
        edit_form(r, &db, t, t);
        wt_db_close(&db);
        return;
    }
    wt_ticket *t = ticket_for_change(r, &db, no);
    if (!t)
        return;

    /* read everything into a copy first, so a mistake changes nothing */
    wt_ticket f = *t;
    f.charges = NULL;
    const char *cd = PV(r, "collect_date", ""), *ctm = PV(r, "collect_time", "");
    bool ok = take_line(r, "manufacturer", "The manufacturer", f.manufacturer,
                        sizeof f.manufacturer) &&
              take_line(r, "model", "The model", f.model, sizeof f.model) &&
              take_line(r, "serial", "The serial number", f.serial, sizeof f.serial) &&
              take_line(r, "device_password", "The password", f.device_password,
                        sizeof f.device_password) &&
              take_line(r, "description", "The fault", f.description, sizeof f.description) &&
              take_text(r, "work_required", "Work required", f.work_required,
                        sizeof f.work_required) &&
              take_money(r, PV(r, "estimate", ""), "estimated cost", true, &f.estimate);
    if (ok && wt_is_blank(f.description)) {
        r->err = "The fault can't be empty.";
        ok = false;
    }
    while (*cd == ' ')
        cd++;
    while (*ctm == ' ')
        ctm++;
    if (ok) {
        if (!*cd) {
            memset(&f.collect_date, 0, sizeof f.collect_date);
            f.collect_time = -1;
        } else if (wt_date_parse(cd, &f.collect_date) != WT_OK) {
            r->err = "The collection date should look like 2026-12-24.";
            ok = false;
        } else if (!*ctm) {
            f.collect_time = -1;
        } else if (wt_time_parse(ctm, &f.collect_time) != WT_OK) {
            r->err = "The collection time should look like 14:30.";
            ok = false;
        }
    }
    f.priority = P(r, "priority") != NULL;
    if (!ok) {
        edit_form(r, &db, t, &f);
        wt_db_close(&db);
        return;
    }
    f.charges = t->charges;
    *t = f;
    if (commit(r, &db))
        redirect(r, "/ticket?no=%s&msg=%s", no, U("Ticket details saved."));
}

/* ------------------------------------------ approval and the checklist */

static void route_approval(lan_req *r)
{
    char no[WT_TICKET_NO_LEN + 1];
    wt_db db;
    wt_ticket *t = ticket_for_change(r, &db, no);
    if (!t)
        return;
    const char *a = PV(r, "answer", "");
    wt_approval state = WT_APPROVAL_NONE;
    const char *done = "Approval cleared.", *err = NULL;
    if (strcmp(a, "approved") == 0) {
        state = WT_APPROVAL_APPROVED;
        done = "Recorded: the customer approved the estimate.";
    } else if (strcmp(a, "declined") == 0) {
        state = WT_APPROVAL_DECLINED;
        done = "Recorded: the customer declined the estimate.";
    } else if (strcmp(a, "waiting") == 0) {
        state = WT_APPROVAL_WAITING;
        done = "Recorded: waiting for the customer to answer.";
    } else if (strcmp(a, "none") != 0) {
        err = "Choose the customer's answer.";
    }
    bool answer = state == WT_APPROVAL_APPROVED || state == WT_APPROVAL_DECLINED;
    wt_cents price = 0;
    char by[sizeof t->approval_by] = "", method[sizeof t->approval_method] = "";
    if (!err && state != WT_APPROVAL_NONE) {
        if (!take_money(r, PV(r, "price", ""), "price", false, &price))
            err = r->err;
        else if (price <= 0)
            err = "Enter the price the customer was given.";
    }
    if (!err && answer) {
        if (!take_line(r, "by", "The name", by, sizeof by))
            err = r->err;
        else if (!by[0])
            err = "Enter the name of the person who answered.";
        for (size_t i = 0; i < WT_APPROVAL_METHODS; i++)
            if (strcmp(PV(r, "method", ""), wt_approval_methods[i]) == 0)
                WT_SET(method, wt_approval_methods[i]);
    }
    if (!err && wt_ticket_set_approval(t, state, price, by, method, wt_date_today(),
                                       wt_time_now()) != WT_OK)
        err = "The approval couldn't be recorded.";
    if (err) {
        wt_db_close(&db);
        redirect(r, "/ticket?no=%s&err=%s", no, U(err));
        return;
    }
    if (commit(r, &db))
        redirect(r, "/ticket?no=%s&msg=%s", no, U(done));
}

static void route_checklist(lan_req *r)
{
    char no[WT_TICKET_NO_LEN + 1];
    wt_db db;
    wt_ticket *t;
    if (!r->post) {
        if (!ticket_no(r, no) || !open_db(r, &db, false))
            return;
        t = wt_db_ticket(&db, no);
        if (!t || t->sale || t->closed) {
            wt_db_close(&db);
            lan_error_page(r, t ? 400 : 404, t ? "Ticket %s is closed, so it can't be changed."
                                               : "There is no ticket %s.",
                           no);
            return;
        }
        page_begin(r, &db, F("Checklist - ticket %s", no), "");
        out(r, "<div class=\"head\"><h1>Booking-in checklist <span class=\"muted\">&middot; "
               "<a href=\"/ticket?no=%s\">back to ticket %s</a></span></h1></div>",
            no, no);
        out(r, "<form method=\"post\" action=\"/ticket/checklist\"><input type=\"hidden\" "
               "name=\"no\" value=\"%s\"><div class=\"grid\">",
            no);
        for (size_t i = 0; i < WT_CHECK_COUNT; i++) {
            if (i == 0 || i == WT_CHECK_COUNT / 2)
                out(r, "%s<div class=\"half\"><div class=\"card\"><table class=\"info form\">",
                    i ? "</table></div></div>" : "");
            out(r, "<tr><th>%s</th><td><select name=\"c%zu\">", wt_check_items[i], i);
            for (int a = 0; a < WT_CHECK_ANSWERS; a++)
                out(r, "<option value=\"%d\"%s>%s</option>", a,
                    wt_check_get(t->checklist, i) == (wt_check_answer)a ? " selected" : "",
                    wt_check_answer_label((wt_check_answer)a));
            out(r, "</select></td></tr>");
        }
        out(r, "</table></div></div></div><div class=\"card\"><h2>Existing damage</h2>"
               "<input type=\"text\" name=\"condition\" maxlength=\"120\" style=\"width:100%%\" "
               "value=\"%s\"></div><div class=\"line\"><button type=\"submit\">Save checklist"
               "</button><a class=\"btn plain\" href=\"/ticket?no=%s\">Cancel</a></div></form>",
            E(t->condition), no);
        page_end(r);
        wt_db_close(&db);
        return;
    }
    if (!(t = ticket_for_change(r, &db, no)))
        return;
    char condition[sizeof t->condition];
    if (!take_line(r, "condition", "Existing damage", condition, sizeof condition)) {
        wt_db_close(&db);
        redirect(r, "/ticket?no=%s&err=%s", no, U(r->err));
        return;
    }
    for (size_t i = 0; i < WT_CHECK_COUNT; i++) {
        const char *v = P(r, F("c%zu", i));
        if (v && v[0] >= '0' && v[0] < '0' + WT_CHECK_ANSWERS && !v[1])
            wt_check_set(t->checklist, i, (wt_check_answer)(v[0] - '0'));
    }
    WT_SET(t->condition, condition);
    if (commit(r, &db))
        redirect(r, "/ticket?no=%s&msg=%s", no, U("Checklist saved."));
}

/* ------------------------------------------------------- the customer */

static void customer_form(lan_req *r, const wt_db *db, const wt_ticket *t, const wt_customer *c,
                          int others)
{
    page_begin(r, db, F("Edit customer - ticket %s", t->number), "");
    out(r, "<div class=\"head\"><h1>Edit customer <span class=\"muted\">&middot; "
           "<a href=\"/ticket?no=%s\">back to ticket %s</a></span></h1></div>",
        t->number, t->number);
    if (others > 0)
        out(r, "<div class=\"msg warn\">This customer has %d other ticket%s. The changes "
               "apply to those too.</div>",
            others, others == 1 ? "" : "s");
    out(r, "<form method=\"post\" action=\"/customer/edit\"><input type=\"hidden\" name=\"no\" "
           "value=\"%s\"><div class=\"card\"><h2>Customer</h2><table class=\"info form\">",
        t->number);
    out(r, "<tr><th>Name</th><td><input type=\"text\" name=\"name\" maxlength=\"60\" "
           "value=\"%s\"></td></tr>",
        E(c->name));
    out(r, "<tr><th>Contact number</th><td><input type=\"text\" name=\"phone\" maxlength=\"24\" "
           "inputmode=\"tel\" value=\"%s\"></td></tr>",
        E(c->phone[0] ? c->phone : c->mobile));
    out(r, "<tr><th>Email</th><td><input type=\"text\" name=\"email\" maxlength=\"80\" "
           "inputmode=\"email\" value=\"%s\"></td></tr>",
        E(c->email));
    out(r, "</table></div><div class=\"line\"><button type=\"submit\">Save customer</button>"
           "<a class=\"btn plain\" href=\"/ticket?no=%s\">Cancel</a></div></form>",
        t->number);
    page_end(r);
}

static int other_tickets(const wt_db *db, const wt_ticket *t)
{
    int n = 0;
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *o = &db->tickets[i];
        if (o != t && !o->sale && o->customer_no == t->customer_no)
            n++;
    }
    return n;
}

static void route_customer(lan_req *r)
{
    char no[WT_TICKET_NO_LEN + 1];
    wt_db db;
    wt_ticket *t;
    if (!r->post) {
        if (!ticket_no(r, no) || !open_db(r, &db, false))
            return;
        t = wt_db_ticket(&db, no);
        if (!t || t->sale || t->closed) {
            wt_db_close(&db);
            lan_error_page(r, t ? 400 : 404, t ? "Ticket %s is closed, so it can't be changed."
                                               : "There is no ticket %s.",
                           no);
            return;
        }
    } else if (!(t = ticket_for_change(r, &db, no))) {
        return;
    }
    wt_customer *c = wt_db_customer(&db, t->customer_no);
    if (!c) {
        wt_db_close(&db);
        lan_error_page(r, 404, "Ticket %s has no customer record.", no);
        return;
    }
    if (!r->post) {
        customer_form(r, &db, t, c, other_tickets(&db, t));
        wt_db_close(&db);
        return;
    }

    wt_customer f = *c;
    char phone[sizeof f.phone];
    bool ok = take_line(r, "name", "The name", f.name, sizeof f.name) &&
              take_line(r, "phone", "The contact number", phone, sizeof phone) &&
              take_line(r, "email", "The email address", f.email, sizeof f.email);
    if (ok && wt_is_blank(f.name)) {
        r->err = "The name is required.";
        ok = false;
    }
    if (ok && f.email[0] && !strchr(f.email, '@')) {
        r->err = "That email address does not look right.";
        ok = false;
    }
    if (ok) {
        /* the number was shown from the mobile field on older records: it moves */
        if (!c->phone[0] && strcmp(phone, c->mobile) == 0)
            f.mobile[0] = 0;
        WT_SET(f.phone, phone);
    } else {
        WT_SET(f.phone, phone);
        f.mobile[0] = 0;
        customer_form(r, &db, t, &f, other_tickets(&db, t));
        wt_db_close(&db);
        return;
    }
    wt_status st = wt_db_update_customer(&db, &f);
    if (st != WT_OK) {
        wt_db_close(&db);
        redirect(r, "/ticket?no=%s&err=%s", no, U(wt_status_str(st)));
        return;
    }
    if (commit(r, &db))
        redirect(r, "/ticket?no=%s&msg=%s", no, U("Customer details saved."));
}

/* ------------------------------------------------------------ charges */

static void route_charge(lan_req *r)
{
    char no[WT_TICKET_NO_LEN + 1];
    wt_db db;
    wt_ticket *t = ticket_for_change(r, &db, no);
    if (!t)
        return;
    const char *back = F("/ticket?no=%s", no);

    if (P(r, "remove")) { /* the line's position and description must still match */
        char *end;
        unsigned long i = strtoul(P(r, "remove"), &end, 10);
        if (*end || i >= t->ncharges || strcmp(t->charges[i].description, PV(r, "d", "")) != 0) {
            wt_db_close(&db);
            redirect(r, "%s&err=%s", back,
                     U("That charge has changed on another computer. Check the list and try "
                       "again."));
            return;
        }
        char desc[61];
        WT_SET(desc, t->charges[i].description);
        wt_status st = wt_db_remove_charge(&db, t, i);
        if (st != WT_OK) {
            wt_db_close(&db);
            lan_error_page(r, 500, "The charge couldn't be removed: %s.", status_text(st));
            return;
        }
        if (commit(r, &db))
            redirect(r, "%s&msg=%s", back, U(F("Removed %s.", desc)));
        return;
    }

    const char *type = PV(r, "type", "");
    wt_charge c = {0};
    c.taxable = true;
    const char *err = NULL;
    if (strcmp(type, "stock") == 0) {
        wt_stock_item *item = NULL;
        int64_t qty;
        wt_cents price = -1;
        const char *pv = PV(r, "price", "");
        while (*pv == ' ')
            pv++;
        wt_status st = wt_db_resolve_stock(&db, PV(r, "item", ""), &item);
        if (st == WT_ERR_NOT_FOUND)
            err = "No stock item matches that.";
        else if (st == WT_ERR_DUPLICATE)
            err = "More than one stock item matches that: type more of its name or its "
                  "stock number.";
        else if (st != WT_OK)
            err = "Give a stock number or name.";
        else if (wt_parse_fixed2(PV(r, "qty", "1"), &qty) != WT_OK || qty <= 0 || qty % 100)
            err = "The quantity should be a whole number.";
        else if (*pv && !take_money(r, pv, "price", false, &price))
            err = r->err;
        if (!err) {
            st = wt_db_charge_stock(&db, t, item->number, qty / 100, price, 0);
            if (st == WT_ERR_INVALID && price < 0)
                err = "That item has no set price: give one.";
            else if (st != WT_OK)
                err = F("The item couldn't be added: %s.", status_text(st));
        }
        if (err) {
            wt_db_close(&db);
            redirect(r, "%s&add=1&err=%s", back, U(err));
            return;
        }
        if (commit(r, &db))
            redirect(r, "%s&add=1&msg=%s", back, U(F("Added %s.", item->description)));
        return;
    }

    if (!take_line(r, "desc", "The description", c.description, sizeof c.description))
        err = r->err;
    else if (wt_is_blank(c.description))
        WT_SET(c.description, strcmp(type, "labour") == 0 ? "Labour" : "");
    if (!err && wt_is_blank(c.description))
        err = "Give a description.";
    if (!err && strcmp(type, "part") == 0) {
        int64_t qty;
        c.kind = WT_CHARGE_STOCK;
        if (wt_parse_fixed2(PV(r, "qty", "1"), &qty) != WT_OK || qty <= 0 || qty % 100)
            err = "The quantity should be a whole number.";
        else if (!take_money(r, PV(r, "price", ""), "price", false, &c.unit))
            err = r->err;
        c.quantity = qty / 100;
    } else if (!err && strcmp(type, "flat") == 0) {
        c.kind = WT_CHARGE_LABOUR_FLAT;
        c.quantity = 1;
        if (!take_money(r, PV(r, "price", ""), "price", false, &c.unit))
            err = r->err;
    } else if (!err && strcmp(type, "labour") == 0) {
        c.kind = WT_CHARGE_LABOUR_HOURLY;
        const char *h = PV(r, "hours", "");
        int mins = -1;
        int64_t x;
        if (strchr(h, ':')) {
            if (wt_time_parse(h, &mins) != WT_OK)
                mins = -1;
        } else if (wt_parse_fixed2(h, &x) == WT_OK && x > 0) {
            mins = (int)wt_mul_div_round(x, 60, 100); /* decimal hours */
        }
        if (mins <= 0)
            err = "Give the time, such as 1:30 or 1.5 hours.";
        else if (!take_money(r, PV(r, "price", ""), "rate", true, &c.unit))
            err = r->err;
        c.quantity = mins;
        if (!err && c.unit == 0)
            c.unit = db.settings.labour_rate;
        if (!err && r->who[0])
            WT_SET(c.employee, r->who);
    } else if (!err) {
        err = "Choose the kind of charge.";
    }
    if (err) {
        wt_db_close(&db);
        redirect(r, "%s&add=1&err=%s", back, U(err));
        return;
    }
    if (strcmp(type, "flat") == 0 && wt_is_blank(t->description))
        WT_SET(t->description, c.description);
    wt_db_apply_contract(&db, t, &c); /* a service contract's discount */
    wt_status st = wt_ticket_add_charge(t, &c);
    if (st != WT_OK) {
        wt_db_close(&db);
        lan_error_page(r, 500, "The charge couldn't be added: %s.", status_text(st));
        return;
    }
    if (commit(r, &db))
        redirect(r, "%s&add=1&msg=%s", back, U(F("Added %s.", c.description)));
}

static void route_complete(lan_req *r)
{
    char no[WT_TICKET_NO_LEN + 1];
    wt_db db;
    wt_ticket *t = ticket_for_change(r, &db, no);
    if (!t)
        return;
    bool on = strcmp(PV(r, "on", "1"), "0") != 0;
    t->completed = on;
    if (on)
        WT_SET(t->status, "Work complete");
    else if (_stricmp(t->status, "Work complete") == 0 ||
             _stricmp(t->status, "Ready for collection") == 0 || wt_status_stopped(t->status))
        WT_SET(t->status, "In progress");
    if (commit(r, &db))
        redirect(r, "/ticket?no=%s&msg=%s", no,
                 U(on ? "Marked as work complete." : "Marked as not complete."));
}

/* ------------------------------------------------------ notifications */

static void route_notify(lan_req *r)
{
    char no[WT_TICKET_NO_LEN + 1];
    if (!ticket_no(r, no))
        return;
    wt_db db;
    if (!open_db(r, &db, false))
        return;
    wt_ticket *t = wt_db_ticket(&db, no);
    if (!t || t->sale) {
        wt_db_close(&db);
        lan_error_page(r, 404, "There is no ticket %s.", no);
        return;
    }
    const wt_customer *c = wt_db_customer(&db, t->customer_no);
    const wt_settings *s = &db.settings;
    wt_note_kind kind = t->completed && !wt_ticket_stopped(t) ? WT_NOTE_READY : WT_NOTE_UPDATE;
    if (P(r, "kind"))
        wt_note_kind_parse(P(r, "kind"), &kind);

    if (r->post) {
        const char *action = PV(r, "action", "");
        const char *msg = PV(r, "msg_text", "");
        wt_note_method method;
        bool email = strcmp(action, "email") == 0;
        if (email) {
            method = WT_NOTE_EMAIL;
        } else if (!wt_note_method_parse(PV(r, "method", ""), &method) ||
                   method == WT_NOTE_EMAIL) {
            wt_db_close(&db);
            lan_error_page(r, 400, "That isn't a way of notifying the customer.");
            return;
        }
        if (email) {
            if (!c || !wt_email_valid(c->email)) {
                r->err = "The customer has no email address. Use WhatsApp, a text or a call.";
            } else if (!s->smtp_host[0] || !wt_email_valid(s->smtp_from)) {
                r->err = "The shop's email account isn't set up: in Bookr on the main PC, use "
                         "Setup > Email and notifications.";
            } else {
                wt_note_fields f = {c->name, t->number, t->description, t->status, "",
                                    s->shop_name, s->shop_phone};
                char subject[400], pw[256], err[600];
                wt_note_fill(s->notify_subject, &f, subject, sizeof subject);
                wt_smtp_password_load(pw, sizeof pw);
                wt_smtp_account a = {s->smtp_host, s->smtp_port,
                                     (wt_smtp_security)s->smtp_security, s->smtp_user, pw,
                                     s->smtp_from, s->shop_name};
                wt_status st = wt_smtp_send(&a, c->email, subject, msg, err, sizeof err);
                SecureZeroMemory(pw, sizeof pw);
                if (st != WT_OK)
                    r->err = F("The email wasn't sent: %s", err[0] ? err : wt_status_str(st));
            }
        }
        if (!r->err) {
            wt_db_close(&db);
            wt_db wdb;
            if (!open_db(r, &wdb, true))
                return;
            wt_status st = wt_db_log_notification(&wdb, no, kind, method);
            if (st != WT_OK) {
                wt_db_close(&wdb);
                lan_error_page(r, 500, "The notification couldn't be recorded: %s.",
                               status_text(st));
                return;
            }
            if (commit(r, &wdb))
                redirect(r, "/ticket?no=%s&msg=%s", no,
                         U(email ? F("Emailed %s.", c->email)
                                 : F("Recorded: %s by %s.", wt_note_kind_label(kind),
                                     wt_note_method_label(method))));
            return;
        }
    }

    char msg[1200];
    if (r->post && P(r, "msg_text"))
        WT_SET(msg, P(r, "msg_text"));
    else
        wt_db_note_message(&db, no, kind, msg, sizeof msg);
    page_begin(r, &db, F("Notify - ticket %s", no), "");
    out(r, "<div class=\"head\"><h1>Notify the customer <span class=\"muted\">&middot; ticket "
           "<a href=\"/ticket?no=%s\">%s</a></span></h1></div>",
        no, no);
    out(r, "<div class=\"grid\"><div class=\"half\"><div class=\"card\"><h2>Customer</h2>"
           "<table class=\"info\"><tr><th>Name</th><td>%s</td></tr>",
        E(c ? c->name : ""));
    const char *phone = c ? (c->phone[0] ? c->phone : c->mobile) : "";
    if (phone[0])
        out(r, "<tr><th>Contact number</th><td>%s</td></tr>", E(phone));
    if (c && c->email[0])
        out(r, "<tr><th>Email</th><td>%s</td></tr>", E(c->email));
    const wt_notification *n = wt_db_last_notification(&db, no);
    out(r, "<tr><th>Last notified</th><td>%s</td></tr>",
        n ? F("%s<br><span class=\"muted\">%s (%s)</span>", E(date_time(n->date, n->time)),
              wt_note_kind_label(n->kind), wt_note_method_label(n->method))
          : "<span class=\"muted\">Not yet</span>");
    out(r, "</table></div></div><div class=\"half\"><div class=\"card\"><h2>Ticket</h2>"
           "<table class=\"info\"><tr><th>Device</th><td>%s</td></tr>"
           "<tr><th>Fault</th><td>%s</td></tr><tr><th>Status</th><td>%s</td></tr>"
           "</table></div></div></div>",
        E(device_of(t)), E(t->description), E(t->status));

    out(r, "<div class=\"card\"><h2>Message</h2>"
           "<form method=\"get\" action=\"/notify\" class=\"line\"><input type=\"hidden\" "
           "name=\"no\" value=\"%s\"><select name=\"kind\" onchange=\"this.form.submit()\">",
        no);
    for (int k = 0; k < WT_NOTE_KIND_COUNT; k++)
        out(r, "<option value=\"%s\"%s>%s</option>", wt_note_kind_key((wt_note_kind)k),
            k == (int)kind ? " selected" : "", wt_note_kind_label((wt_note_kind)k));
    out(r, "</select><noscript> <button class=\"plain\" type=\"submit\">Change</button>"
           "</noscript></form>");

    out(r, "<form method=\"post\" action=\"/notify\"><input type=\"hidden\" name=\"no\" "
           "value=\"%s\"><input type=\"hidden\" name=\"kind\" value=\"%s\">"
           "<textarea id=\"msg\" name=\"msg_text\" rows=\"5\">%s</textarea>"
           "<div class=\"row2 line\">",
        no, wt_note_kind_key(kind), E(msg));
    if (c && wt_email_valid(c->email))
        out(r, "<button type=\"submit\" name=\"action\" value=\"email\">Send email</button>");
    char num[24];
    if (wt_phone_international(phone, s->notify_country, num, sizeof num))
        out(r, "<a class=\"btn blue\" target=\"_blank\" rel=\"noopener\" href=\"#\" "
               "onclick=\"this.href='https://wa.me/%s?text='+encodeURIComponent("
               "document.getElementById('msg').value);\">Open in WhatsApp</a>",
            num);
    out(r, "</div><p class=\"small muted\" style=\"margin:6px 0 8px\">Sent it by WhatsApp, "
           "a text from the shop phone, or rang them? Record it:</p><div class=\"line\">"
           "<button class=\"plain\" type=\"submit\" name=\"method\" value=\"%s\">"
           "Sent by WhatsApp</button>"
           "<button class=\"plain\" type=\"submit\" name=\"method\" value=\"%s\">"
           "Sent a text</button>"
           "<button class=\"plain\" type=\"submit\" name=\"method\" value=\"%s\">"
           "Phoned them</button></div></form></div>",
        wt_note_method_key(WT_NOTE_WHATSAPP), wt_note_method_key(WT_NOTE_TEXT),
        wt_note_method_key(WT_NOTE_PHONED));
    out(r, "<p><a href=\"/ticket?no=%s\">&larr; Back to the ticket</a></p>", no);
    page_end(r);
    wt_db_close(&db);
}

/* --------------------------------------------------------------- log on */

static void route_logon(lan_req *r, const wt_db *db)
{
    const char *back = PV(r, "back", strcmp(r->path, "/logon") != 0 ? r->path : "/tickets");
    if (back[0] != '/' || back[1] == '/' || back[1] == '\\')
        back = "/tickets";
    if (r->post) {
        bool locked = lan_locked(r);
        if (!locked && wt_password_check(PV(r, "pw", ""), db->settings.lan_hash)) {
            lan_log_on(r);
            if (P(r, "who") && P(r, "who")[0])
                remember_who(r, P(r, "who"));
            redirect(r, "%s", back);
            return;
        }
        if (!locked)
            lan_wrong_password(r, PV(r, "pw", ""));
        r->err = lan_locked(r) ? "Too many wrong passwords. Wait 5 minutes, then try again."
                               : "That isn't the password.";
    }
    page_begin(r, db, "Log on", NULL);
    out(r, "<div class=\"narrow\"><div class=\"card\"><div class=\"logo\"><img "
           "src=\"/favicon.ico\" alt=\"\"></div><h1>Log on</h1><p class=\"muted\">Enter the "
           "network password set in Bookr on the main PC (Setup &gt; Network ticket view).</p>");
    out(r, "<form method=\"post\" action=\"/logon\"><input type=\"hidden\" name=\"back\" "
           "value=\"%s\"><div class=\"field\"><label for=\"who\">Your name (for notes)</label>"
           "<input type=\"text\" id=\"who\" name=\"who\" value=\"%s\" maxlength=\"30\"></div>"
           "<div class=\"field\"><label for=\"pw\">Password</label><input type=\"password\" "
           "id=\"pw\" name=\"pw\" autofocus></div><button type=\"submit\" class=\"wide\">"
           "Log on</button></form></div></div>",
        E(back), E(r->who));
    page_end(r);
}

/* ---------------------------------------------------------------- routes */

static void route_style(lan_req *r)
{
    r->ctype = "text/css; charset=utf-8";
    for (size_t i = 0; lan_css[i]; i++)
        outs(r, lan_css[i]);
}

static void route_icon(lan_req *r)
{
    HRSRC res = FindResourceW(NULL, MAKEINTRESOURCEW(2), MAKEINTRESOURCEW(10)); /* RCDATA */
    HGLOBAL g = res ? LoadResource(NULL, res) : NULL;
    const void *data = g ? LockResource(g) : NULL;
    if (!data) {
        r->status = 404;
        return;
    }
    r->ctype = "image/x-icon";
    wt_buf_append(&r->body, data, SizeofResource(NULL, res));
    wt_buf_puts(&r->head, "Cache-Control: max-age=86400\r\n");
}

/* ------------------------------------------------------------- the app */

/* Writes s as a JSON string, quotes included. */
static void out_json(lan_req *r, const char *s)
{
    char buf[8];
    outs(r, "\"");
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p == '"' || *p == '\\') {
            buf[0] = '\\';
            buf[1] = (char)*p;
            buf[2] = '\0';
            outs(r, buf);
        } else if (*p < 0x20) {
            snprintf(buf, sizeof buf, "\\u%04x", *p);
            outs(r, buf);
        } else {
            buf[0] = (char)*p;
            buf[1] = '\0';
            outs(r, buf);
        }
    }
    outs(r, "\"");
}

/* GET /api/tickets: every ticket not yet closed, for the Android app's background
   check. {"shop":..., "stamp":..., "now":"YYYY-MM-DD HH:MM", "tickets":[{...}]} */
static void route_api_tickets(lan_req *r)
{
    wt_db db;
    if (!open_db(r, &db, false))
        return;
    r->ctype = "application/json; charset=utf-8";
    wt_buf_puts(&r->head, "Cache-Control: no-store\r\n");
    char ds[11], ts[6];
    wt_date_format(wt_date_today(), ds);
    wt_time_format(wt_time_now(), ts);
    outs(r, "{\"shop\":");
    out_json(r, db.settings.shop_name);
    out(r, ",\"stamp\":\"%016llx\",\"now\":\"%s %s\",\"tickets\":[",
        (unsigned long long)lan_stamp(r->dir), ds, ts);
    bool first = true;
    for (size_t i = 0; i < db.ntickets; i++) {
        const wt_ticket *t = &db.tickets[i];
        if (t->sale || t->closed)
            continue;
        const wt_customer *c = wt_db_customer(&db, t->customer_no);
        char bd[11] = "", bt[6] = "";
        if (wt_date_is_set(t->received))
            wt_date_format(t->received, bd);
        if (t->received_time >= 0)
            wt_time_format(t->received_time, bt);
        out(r, "%s{\"no\":\"%s\",\"booked\":\"%s\",\"booked_time\":\"%s\",\"customer\":",
            first ? "" : ",", t->number, bd, bt);
        out_json(r, c ? c->name : "");
        outs(r, ",\"device\":");
        out_json(r, device_of(t));
        outs(r, ",\"fault\":");
        out_json(r, t->description);
        outs(r, ",\"status\":");
        out_json(r, t->status[0] ? t->status : "Open");
        out(r, ",\"completed\":%s,\"priority\":%s}", t->completed ? "true" : "false",
            t->priority ? "true" : "false");
        first = false;
    }
    outs(r, "]}");
    wt_db_close(&db);
}

static void route_stamp(lan_req *r)
{
    r->ctype = "text/plain; charset=utf-8";
    out(r, "%016llx", (unsigned long long)lan_stamp(r->dir));
}

void lan_dispatch(lan_req *r)
{
    if (strcmp(r->path, "/style.css") == 0) {
        route_style(r);
        return;
    }
    if (strcmp(r->path, "/favicon.ico") == 0) {
        route_icon(r);
        return;
    }
    if (strcmp(r->path, "/stamp") == 0) {
        route_stamp(r);
        return;
    }

    /* the network password, when one is set */
    wt_db db;
    if (!open_db(r, &db, false))
        return;
    bool need = db.settings.lan_hash[0] != '\0';
    if (strcmp(r->path, "/logon") == 0) {
        if (need)
            route_logon(r, &db);
        else
            redirect(r, "/tickets");
        wt_db_close(&db);
        return;
    }
    if (strcmp(r->path, "/logoff") == 0) {
        wt_db_close(&db);
        if (r->post)
            lan_log_off(r);
        redirect(r, need ? "/logon" : "/tickets");
        return;
    }
    if (need && !lan_logged_on(r) && strncmp(r->path, "/api/", 5) == 0) {
        wt_db_close(&db);
        r->status = 401;
        r->ctype = "application/json; charset=utf-8";
        outs(r, "{\"error\":\"logon\"}");
        return;
    }
    if (need && !lan_logged_on(r)) {
        r->post = false; /* a form sent after the log-on ran out isn't saved */
        route_logon(r, &db);
        wt_db_close(&db);
        return;
    }
    wt_db_close(&db);

    if (strcmp(r->path, "/") == 0)
        redirect(r, "/tickets");
    else if (strcmp(r->path, "/tickets") == 0)
        route_tickets(r);
    else if (strcmp(r->path, "/ticket") == 0)
        route_ticket(r);
    else if (strcmp(r->path, "/ticket/note") == 0)
        route_note(r);
    else if (strcmp(r->path, "/ticket/note/edit") == 0)
        route_note_edit(r);
    else if (strcmp(r->path, "/ticket/note/delete") == 0)
        route_note_delete(r);
    else if (strcmp(r->path, "/ticket/status") == 0)
        route_status(r);
    else if (strcmp(r->path, "/ticket/complete") == 0)
        route_complete(r);
    else if (strcmp(r->path, "/ticket/approval") == 0)
        route_approval(r);
    else if (strcmp(r->path, "/ticket/checklist") == 0)
        route_checklist(r);
    else if (strcmp(r->path, "/ticket/edit") == 0)
        route_edit(r);
    else if (strcmp(r->path, "/customer/edit") == 0)
        route_customer(r);
    else if (strcmp(r->path, "/ticket/charge") == 0)
        route_charge(r);
    else if (strcmp(r->path, "/notify") == 0)
        route_notify(r);
    else if (strcmp(r->path, "/api/tickets") == 0)
        route_api_tickets(r);
    else
        lan_error_page(r, 404, "There is no page %s.", r->path);
}
