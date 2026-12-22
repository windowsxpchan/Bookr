/* Bookr - notification templates, phone numbers and URLs. */
#include "notify.h"

#include "i18n.h"

#include "strutil.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static const char *const k_kind_keys[] = {"ready", "update"};
static const char *const k_kind_labels[] = {TR_NOOP("Ready to collect"), TR_NOOP("Repair update")};
static const char *const k_method_keys[] = {"email", "whatsapp", "text", "phoned"};
static const char *const k_method_labels[] = {TR_NOOP("Email"), TR_NOOP("WhatsApp"),
                                              TR_NOOP("Text message"), TR_NOOP("Phoned")};

const char *wt_note_kind_key(wt_note_kind k)
{
    return k < WT_NOTE_KIND_COUNT ? k_kind_keys[k] : "";
}
const char *wt_note_kind_label(wt_note_kind k)
{
    return k < WT_NOTE_KIND_COUNT ? k_kind_labels[k] : "";
}
const char *wt_note_method_key(wt_note_method m)
{
    return m < WT_NOTE_METHOD_COUNT ? k_method_keys[m] : "";
}
const char *wt_note_method_label(wt_note_method m)
{
    return m < WT_NOTE_METHOD_COUNT ? k_method_labels[m] : "";
}

bool wt_note_kind_parse(const char *s, wt_note_kind *out)
{
    for (int i = 0; i < WT_NOTE_KIND_COUNT; i++)
        if (wt_strcasecmp(s, k_kind_keys[i]) == 0) {
            *out = (wt_note_kind)i;
            return true;
        }
    return false;
}

bool wt_note_method_parse(const char *s, wt_note_method *out)
{
    for (int i = 0; i < WT_NOTE_METHOD_COUNT; i++)
        if (wt_strcasecmp(s, k_method_keys[i]) == 0) {
            *out = (wt_note_method)i;
            return true;
        }
    return false;
}

bool wt_note_fill(const char *tmpl, const wt_note_fields *f, char *out, size_t size)
{
    const struct {
        const char *key, *value;
    } map[] = {{"{name}", f->name},       {"{ticket}", f->ticket},
               {"{item}", f->item},       {"{status}", f->status},
               {"{balance}", f->balance}, {"{shop}", f->shop},
               {"{shop_phone}", f->shop_phone}};
    size_t len = 0;
    bool fits = true;
    out[0] = '\0';
    for (const char *p = tmpl; *p;) {
        const char *put = NULL;
        size_t skip = 1;
        if (*p == '{')
            for (size_t i = 0; i < WT_ARRAY_LEN(map); i++) {
                size_t k = strlen(map[i].key);
                if (strncmp(p, map[i].key, k) == 0) {
                    put = map[i].value ? map[i].value : "";
                    skip = k;
                    break;
                }
            }
        size_t n = put ? strlen(put) : 1;
        if (len + n + 1 > size) {
            fits = false;
            break;
        }
        memcpy(out + len, put ? put : p, n);
        len += n;
        out[len] = '\0';
        p += skip;
    }
    return fits;
}

bool wt_phone_international(const char *phone, const char *country, char *out, size_t size)
{
    char digits[40];
    size_t n = 0;
    const char *p = phone;
    while (*p == ' ')
        p++;
    bool intl = *p == '+';
    for (; *p && n < sizeof digits - 1; p++)
        if (isdigit((unsigned char)*p))
            digits[n++] = *p;
    digits[n] = '\0';
    const char *d = digits;
    char cc[8] = "";
    if (!intl && strncmp(d, "00", 2) == 0) {
        d += 2; /* 0044... */
    } else if (!intl && d[0] == '0') {
        size_t c = 0;
        for (const char *q = country; *q && c < sizeof cc - 1; q++)
            if (isdigit((unsigned char)*q))
                cc[c++] = *q;
        cc[c] = '\0';
        if (cc[0])
            d++; /* drop the trunk 0 */
    }
    if (strlen(cc) + strlen(d) < 7 || strlen(cc) + strlen(d) + 1 > size)
        return false;
    snprintf(out, size, "%s%s", cc, d);
    return true;
}

bool wt_url_encode(const char *s, char *out, size_t size)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t len = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        char buf[7];
        size_t n;
        if (*p == '\n') {
            memcpy(buf, "%0D%0A", 6);
            n = 6;
        } else if (*p == '\r') {
            continue;
        } else if (isalnum(*p) || *p == '-' || *p == '_' || *p == '.' || *p == '~') {
            buf[0] = (char)*p;
            n = 1;
        } else {
            buf[0] = '%';
            buf[1] = hex[*p >> 4];
            buf[2] = hex[*p & 15];
            n = 3;
        }
        if (len + n + 1 > size)
            return false;
        memcpy(out + len, buf, n);
        len += n;
    }
    out[len] = '\0';
    return true;
}
