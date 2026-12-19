/* Bookr - translations.
 *
 * Every piece of text the program shows is written in English in the code,
 * as TR("Save"). With a language loaded, TR() gives that text's translation,
 * or the English when the language has none, so a missing line never shows
 * a blank.
 *
 * A language file (lang/xx.tsv) is UTF-8 text with one string a line: the
 * English, a tab, the translation. \n, \t and \\ stand for a new line, a tab
 * and a backslash; lines starting with # are comments. The translation keeps
 * any %s or %d of the English, in the same order, and its & shortcut letter
 * if it has one. */
#ifndef WT_I18N_H
#define WT_I18N_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    const char *code; /* "es"; "" for English */
    const char *name; /* in its own language: "Español" */
} wt_language;

/* The languages Bookr comes with, English first. */
extern const wt_language wt_languages[];
extern const size_t wt_language_count;

/* Use the language in data (a language file's contents), in place of any
 * loaded before. False if it is not a language file; English is used then. */
bool wt_lang_load(const char *code, const char *data, size_t len);

/* Back to English. */
void wt_lang_unload(void);

/* The loaded language's code, "" for English. */
const char *wt_lang_code(void);

/* The translation of en, or en itself. The result lasts until the next
 * wt_lang_load or wt_lang_unload. */
const char *wt_tr(const char *en);
/* The English text whose translation is shown, or shown itself: turns a
 * fixed choice picked in the program back into the stored English. */
const char *wt_tr_back(const char *shown);

#define TR(s) wt_tr(s)

/* Marks text for translation where it can't be looked up yet, such as in a
 * table of labels: use TR() on it where it is shown. */
#define TR_NOOP(s) (s)
#define TRW_NOOP(s) (s) /* the same for wide text */

#endif
