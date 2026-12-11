/* Bookr - passwords, as in the original:
 *
 * - The setup password is the administrator's. Until one is set nothing is
 *   protected. Once set, the Setup menu needs it, and so does every area
 *   ticked for protection (reports, accounts...).
 * - The program asks for it when it starts: Continue without it gives the
 *   everyday work (tickets, customers, sales); the toolbar's Log on button
 *   asks again later.
 *
 * Passwords are never stored: only a salted PBKDF2-HMAC-SHA-256 hash, as
 * "pbkdf2-sha256$ITERATIONS$SALT$HASH" (hex). This keeps people out of parts
 * of the program; it does not protect the data files themselves, which
 * anyone who can open the data folder can read. */
#ifndef WT_SECURITY_H
#define WT_SECURITY_H

#include "wt_common.h"

#include <stdbool.h>
#include <stdint.h>

#define WT_PASSWORD_MIN 4
#define WT_PASSWORD_MAX 64
#define WT_HASH_TEXT_MAX 128
#define WT_PBKDF2_ITERATIONS 100000u

/* Areas that can be protected by the setup password. */
typedef enum {
    WT_AREA_SETUP = 0,  /* always protected once there is a setup password */
    WT_AREA_REPORTS,
    WT_AREA_ACCOUNTS,   /* payments, invoices, statements, account holders */
    WT_AREA_STOCK,      /* adding, changing and receiving stock */
    WT_AREA_ORDERS,     /* stock orders and suppliers */
    WT_AREA_CONTRACTS,
    WT_AREA_STAFF,      /* employees, holidays and breaks */
    WT_AREA_TIMECLOCK,  /* changing or removing time clock entries */
    WT_AREA_REMOVE,     /* removing customers, deleting tickets */
    WT_AREA_COUNT
} wt_area;

/* "reports" ... for settings and the command line; label for screens. */
const char *wt_area_key(wt_area a);
const char *wt_area_label(wt_area a);
/* "reports,stock" <-> bits (1u << area). Unknown names: WT_ERR_INVALID. */
wt_status wt_areas_parse(const char *s, unsigned *out);
void wt_areas_format(unsigned bits, char *out, size_t size);

/* 4 to 64 bytes, no control characters. */
wt_status wt_password_validate(const char *pw);

/* A new salted hash of pw into out. */
wt_status wt_password_hash(const char *pw, char out[WT_HASH_TEXT_MAX]);
wt_status wt_password_hash_with(const char *pw, const uint8_t *salt, size_t saltlen,
                                uint32_t iterations, char out[WT_HASH_TEXT_MAX]);
/* Does pw match the stored hash? False for a malformed hash. */
bool wt_password_check(const char *pw, const char *stored);
bool wt_hash_text_valid(const char *stored);

#endif
