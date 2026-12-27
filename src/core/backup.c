/* Bookr - backup and restore of the data folder. */
#include "backup.h"

#include "db.h"
#include "fsutil.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define INFO_FILE "backup-info.txt"

static wt_status copy_file(const char *from, const char *to)
{
    FILE *in = wt_fopen(from, "rb");
    if (!in)
        return WT_ERR_IO;
    wt_atomic_file af;
    wt_status st = wt_atomic_open(&af, to);
    if (st != WT_OK) {
        fclose(in);
        return st;
    }
    char buf[16384];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0)
        if (fwrite(buf, 1, n, af.fp) != n) {
            st = WT_ERR_IO;
            break;
        }
    if (ferror(in))
        st = WT_ERR_IO;
    fclose(in);
    if (st == WT_OK)
        return wt_atomic_commit(&af);
    wt_atomic_abort(&af);
    return st;
}

/* Copy every *.tsv in from to the existing folder to; *copied counts them. */
static wt_status copy_set(const char *from, const char *to, size_t *copied)
{
    char **names;
    size_t n;
    wt_status st = wt_list_files(from, ".tsv", &names, &n);
    *copied = 0;
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        char *a = wt_path_join(from, names[i]), *b = wt_path_join(to, names[i]);
        st = a && b ? copy_file(a, b) : WT_ERR_NOMEM;
        free(a);
        free(b);
        if (st == WT_OK)
            (*copied)++;
    }
    wt_free_list(names, n);
    return st;
}

static void stamp(char *out, size_t size, bool for_name)
{
    time_t t = time(NULL);
    struct tm tmv;
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    strftime(out, size, for_name ? "%Y-%m-%d %H%M%S" : "%Y-%m-%d %H:%M", &tmv);
}

/* from: the data folder it is a copy of. Pruning goes by it, so two shops can
 * keep their backups in one folder. */
static wt_status write_info(const char *folder, const char *version, size_t files,
                            const char *from)
{
    char *p = wt_path_join(folder, INFO_FILE);
    if (!p)
        return WT_ERR_NOMEM;
    wt_atomic_file af;
    wt_status st = wt_atomic_open(&af, p);
    free(p);
    if (st != WT_OK)
        return st;
    char when[40];
    stamp(when, sizeof when, false);
    fprintf(af.fp,
            "Bookr backup\nmade\t%s\nversion\t%s\nfiles\t%zu\nfrom\t%s\n\n"
            "To restore it, choose File > Restore backup in Bookr and pick this folder.\n",
            when, version ? version : "", files, from);
    return wt_atomic_commit(&af);
}

/* Make a new uniquely named folder inside parent, named prefix + time. */
static wt_status new_folder(const char *parent, const char *prefix, char *out, size_t size)
{
    wt_status st = wt_mkdir(parent);
    if (st != WT_OK)
        return st;
    char name[80], when[40];
    stamp(when, sizeof when, true);
    for (int i = 1; i < 100; i++) {
        if (i == 1)
            snprintf(name, sizeof name, "%s %s", prefix, when);
        else
            snprintf(name, sizeof name, "%s %s (%d)", prefix, when, i);
        char *p = wt_path_join(parent, name);
        if (!p)
            return WT_ERR_NOMEM;
        bool taken = wt_file_exists(p);
        if (!taken && wt_mkdir(p) == WT_OK) {
            wt_strcpy(out, size, p);
            free(p);
            return strlen(out) + 1 < size ? WT_OK : WT_ERR_INVALID;
        }
        free(p);
    }
    return WT_ERR_IO;
}

/* The data folder's lock and the ticket-number counter's. */
typedef struct {
    wt_lock data, counter;
} locks;

static wt_status lock_all(locks *l, const char *dir)
{
    memset(l, 0, sizeof *l);
    char *a = wt_path_join(dir, "data"), *b = wt_path_join(dir, "counter.tsv");
    wt_status st = a && b ? wt_lock_acquire(&l->data, a, 5000) : WT_ERR_NOMEM;
    if (st == WT_OK) {
        st = wt_lock_acquire(&l->counter, b, 5000);
        if (st != WT_OK)
            wt_lock_release(&l->data);
    }
    free(a);
    free(b);
    return st;
}

static void unlock_all(locks *l)
{
    wt_lock_release(&l->counter);
    wt_lock_release(&l->data);
}

static bool same_folder(const char *a, const char *b)
{
    char x[1024], y[1024];
    wt_strcpy(x, sizeof x, a);
    wt_strcpy(y, sizeof y, b);
    for (char *p = x; *p; p++)
        if (*p == '\\')
            *p = '/';
    for (char *p = y; *p; p++)
        if (*p == '\\')
            *p = '/';
    size_t n = strlen(x), m = strlen(y);
    while (n > 1 && x[n - 1] == '/')
        x[--n] = '\0';
    while (m > 1 && y[m - 1] == '/')
        y[--m] = '\0';
    return wt_strcasecmp(x, y) == 0;
}

/* Remove a backup: its data files and backup-info.txt, then the folder if
 * nothing else is in it. */
static void remove_backup(const char *folder)
{
    char **names;
    size_t n;
    if (wt_list_files(folder, ".tsv", &names, &n) != WT_OK)
        return;
    for (size_t i = 0; i <= n; i++) {
        char *p = wt_path_join(folder, i < n ? names[i] : INFO_FILE);
        if (p)
            wt_remove(p);
        free(p);
    }
    wt_free_list(names, n);
    wt_rmdir(folder);
}

static wt_status make_locked(const char *data_dir, const char *dest_parent, const char *prefix,
                             const char *version, char *out, size_t size)
{
    char folder[1024];
    wt_status st = new_folder(dest_parent, prefix, folder, sizeof folder);
    size_t copied = 0;
    if (st != WT_OK)
        return st;
    st = copy_set(data_dir, folder, &copied);
    if (st == WT_OK)
        st = write_info(folder, version, copied, data_dir);
    if (st != WT_OK)
        remove_backup(folder); /* half a backup is worse than none */
    if (st == WT_OK && out)
        wt_strcpy(out, size, folder);
    return st;
}

wt_status wt_backup_make(const char *data_dir, const char *dest_parent, const char *version,
                         char *folder_out, size_t size)
{
    if (same_folder(data_dir, dest_parent))
        return WT_ERR_INVALID;
    locks l;
    wt_status st = lock_all(&l, data_dir);
    if (st != WT_OK)
        return st;
    st = make_locked(data_dir, dest_parent, "Bookr backup", version, folder_out, size);
    unlock_all(&l);
    return st;
}

static void read_info(const char *folder, wt_backup_info *info)
{
    char *p = wt_path_join(folder, INFO_FILE);
    FILE *fp = p ? wt_fopen(p, "rb") : NULL;
    free(p);
    if (!fp)
        return;
    char line[200];
    while (fgets(line, sizeof line, fp)) {
        line[strcspn(line, "\r\n")] = '\0';
        char *tab = strchr(line, '\t');
        if (!tab)
            continue;
        *tab = '\0';
        if (strcmp(line, "made") == 0)
            wt_strcpy(info->made, sizeof info->made, tab + 1);
        else if (strcmp(line, "version") == 0)
            wt_strcpy(info->version, sizeof info->version, tab + 1);
    }
    fclose(fp);
}

wt_status wt_backup_check(const char *folder, wt_backup_info *info)
{
    memset(info, 0, sizeof *info);
    char **names;
    size_t n;
    wt_status st = wt_list_files(folder, ".tsv", &names, &n);
    if (st != WT_OK)
        return st == WT_ERR_IO ? WT_ERR_NOT_FOUND : st;
    bool has_core = false;
    for (size_t i = 0; i < n; i++)
        if (wt_strcasecmp(names[i], "settings.tsv") == 0 ||
            wt_strcasecmp(names[i], "tickets.tsv") == 0)
            has_core = true;
    wt_free_list(names, n);
    if (!has_core)
        return WT_ERR_NOT_FOUND;
    info->files = n;
    read_info(folder, info);
    wt_db db;
    st = wt_db_open(&db, folder, false, NULL);
    if (st != WT_OK)
        return st;
    info->tickets = db.ntickets;
    info->customers = db.ncustomers;
    info->stock = db.nstock;
    wt_db_close(&db);
    return WT_OK;
}

wt_status wt_backup_restore(const char *data_dir, const char *folder, const char *version,
                            char *undo_out, size_t size)
{
    if (same_folder(data_dir, folder))
        return WT_ERR_INVALID;
    wt_backup_info info;
    wt_status st = wt_backup_check(folder, &info);
    if (st != WT_OK)
        return st;
    locks l;
    if ((st = lock_all(&l, data_dir)) != WT_OK)
        return st;

    /* keep what is there now */
    char *keep = wt_path_join(data_dir, "backups");
    st = keep ? make_locked(data_dir, keep, "Before restore", version, undo_out, size)
              : WT_ERR_NOMEM;
    free(keep);

    /* data files the backup doesn't have (newer features) would not match
     * the restored ones: remove them */
    char **cur = NULL, **bak = NULL;
    size_t ncur = 0, nbak = 0;
    if (st == WT_OK)
        st = wt_list_files(data_dir, ".tsv", &cur, &ncur);
    if (st == WT_OK)
        st = wt_list_files(folder, ".tsv", &bak, &nbak);
    size_t copied = 0;
    if (st == WT_OK)
        st = copy_set(folder, data_dir, &copied);
    for (size_t i = 0; st == WT_OK && i < ncur; i++) {
        bool in_backup = false;
        for (size_t j = 0; j < nbak && !in_backup; j++)
            in_backup = wt_strcasecmp(cur[i], bak[j]) == 0;
        if (!in_backup) {
            char *p = wt_path_join(data_dir, cur[i]);
            if (p)
                wt_remove(p);
            free(p);
        }
    }
    wt_free_list(cur, ncur);
    wt_free_list(bak, nbak);
    unlock_all(&l);
    return st;
}

wt_status wt_backup_keep(const char *data_dir, const char *prefix, const char *version,
                         char *out, size_t size)
{
    char *keep = wt_path_join(data_dir, "backups");
    if (!keep)
        return WT_ERR_NOMEM;
    wt_status st = make_locked(data_dir, keep, prefix, version, out, size);
    free(keep);
    return st;
}

/* ---- the daily automatic backup ---- */

#define AUTO "Automatic backup "
#define DONE_FILE "automatic-backup.txt" /* the day dest last got one, for the other PCs */

/* Does the folder's backup-info.txt say it is a copy of data_dir? */
static bool is_copy_of(const char *folder, const char *data_dir)
{
    char *p = wt_path_join(folder, INFO_FILE);
    FILE *fp = p ? wt_fopen(p, "rb") : NULL;
    free(p);
    if (!fp)
        return false;
    char line[1100];
    bool yes = false;
    while (!yes && fgets(line, sizeof line, fp)) {
        line[strcspn(line, "\r\n")] = '\0';
        yes = strncmp(line, "from\t", 5) == 0 && same_folder(line + 5, data_dir);
    }
    fclose(fp);
    return yes;
}

static int newest_first(const void *a, const void *b)
{
    return strcmp(*(char *const *)b, *(char *const *)a); /* the names hold the date */
}

/* This data's automatic backups in parent: is there one from day? With
 * keep > 0, the older ones past that many are removed. */
static bool look_over(const char *parent, const char *data_dir, const char *day, size_t keep)
{
    char **names;
    size_t n, mine = 0;
    bool found = false;
    if (wt_list_folders(parent, AUTO, &names, &n) != WT_OK)
        return false;
    if (n > 1)
        qsort(names, n, sizeof *names, newest_first);
    for (size_t i = 0; i < n; i++) {
        char *p = wt_path_join(parent, names[i]);
        if (p && is_copy_of(p, data_dir)) {
            mine++;
            if (strncmp(names[i] + strlen(AUTO), day, 10) == 0)
                found = true;
            if (keep && mine > keep)
                remove_backup(p);
        }
        free(p);
    }
    wt_free_list(names, n);
    return found;
}

static wt_status make_checked(const char *data_dir, const char *parent, const char *version)
{
    char folder[1024];
    wt_backup_info info;
    /* AUTO without its last space, which the date brings */
    wt_status st = make_locked(data_dir, parent, "Automatic backup", version, folder, sizeof folder);
    if (st != WT_OK)
        return st;
    if ((st = wt_backup_check(folder, &info)) != WT_OK)
        remove_backup(folder);
    return st;
}

wt_status wt_backup_auto(const char *data_dir, const char *dest, const char *version, bool *made,
                         bool *instead)
{
    *made = *instead = false;
    char day[40];
    stamp(day, sizeof day, false);
    day[10] = '\0';
    char *own = wt_path_join(data_dir, "backups");
    char *mark = own ? wt_path_join(own, DONE_FILE) : NULL;
    bool elsewhere = dest && dest[0] && !same_folder(dest, data_dir);
    locks l;
    wt_status st = mark ? lock_all(&l, data_dir) : WT_ERR_NOMEM;
    if (st != WT_OK)
        goto done;
    if (elsewhere) {
        char seen[16] = "";
        FILE *fp = wt_fopen(mark, "rb");
        if (fp) {
            if (!fgets(seen, sizeof seen, fp))
                seen[0] = '\0';
            fclose(fp);
        }
        if (strncmp(seen, day, 10) != 0 && !look_over(dest, data_dir, day, 0)) {
            st = make_checked(data_dir, dest, version);
            if (st == WT_OK) {
                *made = true;
                look_over(dest, data_dir, day, WT_BACKUP_KEEP);
                wt_mkdir(own);
                if ((fp = wt_fopen(mark, "wb")) != NULL) {
                    fprintf(fp, "%s\n", day);
                    fclose(fp);
                }
            }
        }
    }
    if ((!elsewhere || st != WT_OK) && !look_over(own, data_dir, day, 0)) {
        *instead = elsewhere;
        st = make_checked(data_dir, own, version);
        if (st == WT_OK) {
            *made = true;
            look_over(own, data_dir, day, WT_BACKUP_KEEP);
        }
    } else if (elsewhere) {
        st = WT_OK; /* dest has one, or this was tried and told already today */
    }
    unlock_all(&l);
done:
    free(mark);
    free(own);
    return st;
}
