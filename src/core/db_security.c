/* Bookr - passwords in the data folder: security.tsv (the setup
 * password's hash and the protected areas). */
#include "db_priv.h"

#include "strutil.h"
#include "tsv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* key, value */
wt_status wtp_security_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 2)
        return WT_ERR_PARSE;
    if (strcmp(f[0], "setup_password") == 0) {
        if (f[1][0] && !wt_hash_text_valid(f[1]))
            return WT_ERR_PARSE;
        if (!WT_SET(db->setup_hash, f[1]))
            return WT_ERR_PARSE;
    } else if (strcmp(f[0], "protect") == 0) {
        if (wt_areas_parse(f[1], &db->protect) != WT_OK)
            return WT_ERR_PARSE;
    } /* unknown keys from later versions are ignored */
    return WT_OK;
}

wt_status wtp_save_security(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-security", WT_FORMAT_VERSION);
    char prot[256];
    wt_areas_format(db->protect, prot, sizeof prot);
    const char *r1[] = {"setup_password", db->setup_hash};
    const char *r2[] = {"protect", prot};
    if (st == WT_OK)
        st = wt_tsv_write_row(fp, r1, 2);
    if (st == WT_OK)
        st = wt_tsv_write_row(fp, r2, 2);
    return st;
}

bool wt_db_has_setup_password(const wt_db *db)
{
    return db->setup_hash[0] != '\0';
}

bool wt_db_check_setup_password(const wt_db *db, const char *pw)
{
    return wt_db_has_setup_password(db) && wt_password_check(pw, db->setup_hash);
}

wt_status wt_db_set_setup_password(wt_db *db, const char *pw)
{
    if (!pw || !pw[0]) {
        db->setup_hash[0] = '\0';
        return WT_OK;
    }
    if (wt_password_validate(pw) != WT_OK)
        return WT_ERR_INVALID;
    return wt_password_hash(pw, db->setup_hash);
}

bool wt_db_needs_setup(const wt_db *db, wt_area area)
{
    return wt_db_has_setup_password(db) &&
           (area == WT_AREA_SETUP || (db->protect & (1u << area)));
}

