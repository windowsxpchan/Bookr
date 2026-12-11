/* Bookr - import customers and tickets from the original program's
 * customers.dat and ticket.dat files.
 *
 * The layouts were worked out from sample files (the original program's
 * own format is not documented):
 *
 * customers.dat: fixed 328-byte records separated by CR LF.
 *   0-1 flag, 2-9 customer number, 16-45 name, 46-73 phone(s).
 *
 * ticket.dat: records separated by CR LF.
 *   4 closed flag ('1'), 6-13 ticket number, 14-21 customer number,
 *   28-57 customer name, 58-70 booked in "dd/mm/yyHH.MM",
 *   71-83 collect by, 84-96 closed, 97-136 fault, 137-171 make,
 *   172-206 model, 207-216 total, 217-226 deposit, 227- notes
 *   (line breaks stored as CR 0x02).
 *
 * Text is Windows-1252 and is converted to UTF-8. */
#ifndef WT_IMPORT_OLD_H
#define WT_IMPORT_OLD_H

#include "db.h"

typedef struct {
    size_t customers;         /* customers added */
    size_t tickets;           /* tickets added */
    size_t closed;            /* of those, closed */
    size_t skipped_customers; /* the same customer number again: the first is kept */
    size_t skipped_tickets;   /* the same ticket number again: the first is kept */
    size_t bad_records;       /* records that couldn't be read, left out */
    size_t removed_customers; /* customers and tickets there were before */
    size_t removed_tickets;
    /* The first record that couldn't be read (1-based), or why it failed. */
    const char *bad_file;
    size_t bad_record;
    char problem[160];
} wt_import_result;

/* Replace the customers and tickets in db with those in the old files.
 * Either path may be NULL. Both files are read first: if one can't be
 * opened, or has no usable records at all, nothing in db changes. Otherwise
 * db is cleared as by wt_db_reset(db, true, true) and the records are added.
 * Unreadable records and repeated numbers are left out and counted, and the
 * import carries on. A ticket whose customer isn't in the customers file
 * gets a customer made from the name on the ticket. The caller saves. */
wt_status wt_import_old(wt_db *db, const char *customers_path, const char *tickets_path,
                        wt_import_result *r);

/* Windows-1252 to UTF-8; out must hold 3 * len + 1 bytes. */
void wt_cp1252_to_utf8(const char *in, size_t len, char *out);

#endif
