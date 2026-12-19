#include "i18n.h"

#include <stdlib.h>
#include <string.h>

const wt_language wt_languages[] = {
    {"", "English"},
    {"es", "Espa\xC3\xB1ol"},
    {"fr", "Fran\xC3\xA7" "ais"},
    {"de", "Deutsch"},
    {"it", "Italiano"},
    {"pt", "Portugu\xC3\xAAs"},
    {"pl", "Polski"},
    {"nl", "Nederlands"},
    {"tr", "T\xC3\xBCrk\xC3\xA7" "e"},
};
const size_t wt_language_count = sizeof wt_languages / sizeof wt_languages[0];

typedef struct {
    const char *en, *tr;
} entry;

static struct {
    char *text;  /* the file, unescaped in place */
    entry *e;    /* sorted by en */
    size_t n;
    char code[8];
} L;

void wt_lang_unload(void)
{
    free(L.text);
    free(L.e);
    memset(&L, 0, sizeof L);
}

const char *wt_lang_code(void)
{
    return L.code;
}

static int by_en(const void *a, const void *b)
{
    return strcmp(((const entry *)a)->en, ((const entry *)b)->en);
}

/* Undo \n \t \\ in place; returns the end. */
static char *unescape(char *s)
{
    char *o = s;
    for (; *s; s++) {
        if (*s == '\\' && (s[1] == 'n' || s[1] == 't' || s[1] == '\\')) {
            s++;
            *o++ = *s == 'n' ? '\n' : *s == 't' ? '\t' : '\\';
        } else {
            *o++ = *s;
        }
    }
    *o = 0;
    return o;
}

bool wt_lang_load(const char *code, const char *data, size_t len)
{
    wt_lang_unload();
    if (!code || !data || strlen(code) >= sizeof L.code)
        return false;
    char *t = malloc(len + 1);
    if (!t)
        return false;
    memcpy(t, data, len);
    t[len] = 0;
    if (len >= 3 && memcmp(t, "\xEF\xBB\xBF", 3) == 0)
        memset(t, '\n', 3); /* a byte order mark: skip it */
    size_t lines = 1;
    for (size_t i = 0; i < len; i++)
        lines += t[i] == '\n';
    entry *e = malloc(lines * sizeof *e);
    if (!e) {
        free(t);
        return false;
    }
    size_t n = 0;
    for (char *p = t; p && *p;) {
        char *nl = strchr(p, '\n');
        if (nl)
            *nl = 0;
        size_t ll = strlen(p);
        if (ll && p[ll - 1] == '\r')
            p[ll - 1] = 0;
        char *tab = strchr(p, '\t');
        if (*p != '#' && tab && tab != p && tab[1]) {
            *tab = 0;
            unescape(p);
            unescape(tab + 1);
            e[n].en = p;
            e[n].tr = tab + 1;
            n++;
        }
        p = nl ? nl + 1 : NULL;
    }
    if (n == 0) {
        free(e);
        free(t);
        return false;
    }
    qsort(e, n, sizeof *e, by_en);
    L.text = t;
    L.e = e;
    L.n = n;
    strcpy(L.code, code);
    return true;
}

const char *wt_tr(const char *en)
{
    if (!en || L.n == 0 || !*en)
        return en;
    entry key = {en, NULL};
    const entry *hit = bsearch(&key, L.e, L.n, sizeof *L.e, by_en);
    return hit ? hit->tr : en;
}

const char *wt_tr_back(const char *shown)
{
    if (!shown || L.n == 0 || !*shown)
        return shown;
    for (size_t i = 0; i < L.n; i++)
        if (strcmp(L.e[i].tr, shown) == 0)
            return L.e[i].en;
    return shown;
}
