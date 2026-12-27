/* Bookr - backing up and restoring the data folder, as in the
 * original's File > Data backup and its Restore program.
 *
 * A backup is a new folder, "Bookr backup YYYY-MM-DD HHMMSS", made
 * inside the folder you choose (a flash drive, say). It holds a copy of every
 * data file (*.tsv) plus backup-info.txt. Printed pages (invoices, reports)
 * are not data and are not copied.
 *
 * Restoring checks that the backup reads cleanly first, keeps a copy of the
 * current data in the data folder's "backups" folder (so a restore can be
 * undone by restoring that), then replaces the data files with the backup's.
 * Both hold the data folder's lock, so other computers wait. */
#ifndef WT_BACKUP_H
#define WT_BACKUP_H

#include "wt_common.h"

#include <stddef.h>

typedef struct {
    char made[40];      /* "2026-12-11 09:30" from backup-info.txt, or "" */
    char version[16];   /* program version that made it, or "" */
    size_t files;       /* data files in it */
    size_t tickets, customers, stock;
} wt_backup_info;

/* Copy the data in data_dir into a new backup folder inside dest_parent.
 * folder_out (may be NULL) gets the new folder's full path. version is
 * written to backup-info.txt. WT_ERR_INVALID if dest_parent is the data
 * folder itself. */
wt_status wt_backup_make(const char *data_dir, const char *dest_parent, const char *version,
                         char *folder_out, size_t size);

/* Is folder a backup (or any Bookr data folder) that reads cleanly?
 * WT_ERR_NOT_FOUND: no data files in it; parse errors come back as they are. */
wt_status wt_backup_check(const char *folder, wt_backup_info *info);

/* Replace the data in data_dir with the backup in folder. undo_out (may be
 * NULL) gets the folder holding the data as it was just before. */
wt_status wt_backup_restore(const char *data_dir, const char *folder, const char *version,
                            char *undo_out, size_t size);

/* The daily automatic backup: "Automatic backup YYYY-MM-DD HHMMSS" inside
 * dest or, with dest "", in data_dir's own "backups" folder. Does nothing if
 * today's is already made, on this PC or another that shares the data. The
 * copy is checked, and then all but the newest WT_BACKUP_KEEP automatic
 * backups of this data are removed; others are never touched.
 *
 * WT_OK: made, or nothing to do (*made says which). If dest can't be used (a
 * flash drive that isn't in, say), today's goes in the "backups" folder
 * instead and *instead is set. WT_ERR_BUSY: another PC is saving; try again. */
#define WT_BACKUP_KEEP 14
wt_status wt_backup_auto(const char *data_dir, const char *dest, const char *version, bool *made,
                         bool *instead);

/* Copy the data into data_dir's "backups" folder, in a new folder named
 * prefix plus the date and time, e.g. before the data is reset. The caller
 * holds the data lock (the database is open for writing). */
wt_status wt_backup_keep(const char *data_dir, const char *prefix, const char *version,
                         char *out, size_t size);

#endif
