/* Bookr - tab-separated record files.
 *
 * One record per line, fields separated by TAB. Inside a field, backslash,
 * tab, CR and LF are escaped as \\ \t \r \n so free text (notes, addresses)
 * round-trips. Lines starting with '#' are comments/headers. Files are
 * UTF-8 and stay readable in any text editor or spreadsheet. */
#ifndef WT_TSV_H
#define WT_TSV_H

#include "fsutil.h"

#define WT_TSV_MAX_FIELDS 64

/* Called once per record. fields[i] are unescaped and NUL-terminated; they
 * are only valid during the call. Returning non-OK stops the read. */
typedef wt_status (*wt_tsv_row_fn)(const char *const *fields, size_t nfields,
                                   size_t line_no, void *ctx);

/* A missing file is treated as empty (returns OK with no rows). */
wt_status wt_tsv_read(const char *path, wt_tsv_row_fn fn, void *ctx);

/* Writing goes through an atomic file. */
wt_status wt_tsv_write_header(FILE *fp, const char *name, int version);
wt_status wt_tsv_write_row(FILE *fp, const char *const *fields, size_t nfields);

#endif
