/* Bookr - portable filesystem helpers. */
#ifndef WT_FSUTIL_H
#define WT_FSUTIL_H

#include "wt_common.h"

#include <stdio.h>

/* All paths are UTF-8. On Windows they are converted to UTF-16 so that
 * folder and file names outside the ANSI code page work. */
FILE *wt_fopen(const char *path, const char *mode);
int wt_remove(const char *path);

/* Join dir and name with the platform separator; caller frees. */
char *wt_path_join(const char *dir, const char *name);

wt_status wt_mkdir(const char *path); /* OK if it already exists */

/* Windows: copy this user's settings from the WorkTracer registry key to
 * Bookr's, once (when Bookr has none yet). Elsewhere it does nothing. */
void wt_registry_migrate(void);
bool wt_file_exists(const char *path);

/* Atomic replace: write to "<path>.tmp", then call wt_atomic_commit to flush
 * and rename it over path. A crash mid-save leaves the old file intact. */
typedef struct {
    FILE *fp;
    char *path;
    char *tmp_path;
} wt_atomic_file;

wt_status wt_atomic_open(wt_atomic_file *af, const char *path);
wt_status wt_atomic_commit(wt_atomic_file *af);
void wt_atomic_abort(wt_atomic_file *af);

/* Lock on a "<path>.lock" file, so several workstations sharing the data
 * folder do not save over each other. Retries for about timeout_ms before
 * returning WT_ERR_BUSY.
 * On Windows the file is held open with no sharing and delete-on-close, so a
 * crash or power cut never leaves the folder locked: the OS (or the file
 * server) drops the handle and a lock file nobody holds open is reused.
 * Elsewhere it is an exclusively created file, removed on release. */
typedef struct {
    char *lock_path; /* non-NULL while held */
    void *handle;    /* Windows file handle */
} wt_lock;

/* Files directly in dir whose names end in suffix (case ignored), as a
 * list the caller frees with wt_free_list. */
wt_status wt_list_files(const char *dir, const char *suffix, char ***names, size_t *count);
void wt_free_list(char **names, size_t count);

/* The folders directly in dir whose names start with prefix; links to
 * folders elsewhere are left out. Freed the same way. */
wt_status wt_list_folders(const char *dir, const char *prefix, char ***names, size_t *count);
int wt_rmdir(const char *path); /* an empty folder only; 0 = removed */

wt_status wt_lock_acquire(wt_lock *lk, const char *path, int timeout_ms);
void wt_lock_release(wt_lock *lk);

#endif
