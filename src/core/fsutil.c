#include "fsutil.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#  include <direct.h>
#  include <io.h>
#  include <wchar.h>
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#  define WT_SEP '\\'
#else
#  include <time.h>
#  include <unistd.h>
#  include <dirent.h>
#  define WT_SEP '/'
#endif

#ifdef _WIN32
/* UTF-8 -> UTF-16 for the wide Windows file APIs; caller frees. Sets errno
 * so callers that report errno-based failures still behave. */
static wchar_t *widen(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (n <= 0) {
        errno = EINVAL;
        return NULL;
    }
    wchar_t *w = malloc((size_t)n * sizeof *w);
    if (!w) {
        errno = ENOMEM;
        return NULL;
    }
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n);
    return w;
}
#endif

FILE *wt_fopen(const char *path, const char *mode)
{
#ifdef _WIN32
    wchar_t *wp = widen(path), *wm = widen(mode);
    FILE *fp = NULL;
    if (wp && wm && mode[0] == 'r' && !strchr(mode, '+')) {
        /* Read with every kind of sharing, delete included, so a save that
         * replaces the file at the same moment isn't refused. */
        HANDLE h = CreateFileW(wp, GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            DWORD e = GetLastError();
            errno = (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? ENOENT : EACCES;
        } else {
            int fd = _open_osfhandle((intptr_t)h, _O_RDONLY | (strchr(mode, 'b') ? _O_BINARY : _O_TEXT));
            if (fd < 0)
                CloseHandle(h);
            else if (!(fp = _wfdopen(fd, wm)))
                _close(fd);
        }
    } else if (wp && wm) {
        fp = _wfopen(wp, wm);
    }
    free(wp);
    free(wm);
    return fp;
#else
    return fopen(path, mode);
#endif
}

int wt_remove(const char *path)
{
#ifdef _WIN32
    wchar_t *wp = widen(path);
    int rc = wp ? _wremove(wp) : -1;
    free(wp);
    return rc;
#else
    return remove(path);
#endif
}

char *wt_path_join(const char *dir, const char *name)
{
    size_t dl = strlen(dir), nl = strlen(name);
    bool need_sep = dl > 0 && dir[dl - 1] != '/' && dir[dl - 1] != '\\';
    char *p = malloc(dl + need_sep + nl + 1);
    if (!p)
        return NULL;
    memcpy(p, dir, dl);
    if (need_sep)
        p[dl++] = WT_SEP;
    memcpy(p + dl, name, nl + 1);
    return p;
}

static char *with_suffix(const char *path, const char *suffix)
{
    size_t pl = strlen(path), sl = strlen(suffix);
    char *p = malloc(pl + sl + 1);
    if (p) {
        memcpy(p, path, pl);
        memcpy(p + pl, suffix, sl + 1);
    }
    return p;
}

wt_status wt_mkdir(const char *path)
{
#ifdef _WIN32
    wchar_t *wp = widen(path);
    int rc = wp ? _wmkdir(wp) : -1;
    free(wp);
#else
    int rc = mkdir(path, 0777);
#endif
    return (rc == 0 || errno == EEXIST) ? WT_OK : WT_ERR_IO;
}

bool wt_file_exists(const char *path)
{
#ifdef _WIN32
    wchar_t *wp = widen(path);
    bool ok = wp && GetFileAttributesW(wp) != INVALID_FILE_ATTRIBUTES;
    free(wp);
    return ok;
#else
    struct stat st;
    return stat(path, &st) == 0;
#endif
}

wt_status wt_atomic_open(wt_atomic_file *af, const char *path)
{
    af->fp = NULL;
    af->path = with_suffix(path, "");
    af->tmp_path = with_suffix(path, ".tmp");
    if (!af->path || !af->tmp_path) {
        wt_atomic_abort(af);
        return WT_ERR_NOMEM;
    }
    af->fp = wt_fopen(af->tmp_path, "wb");
    if (!af->fp) {
        wt_atomic_abort(af);
        return WT_ERR_IO;
    }
    return WT_OK;
}

static void atomic_free(wt_atomic_file *af)
{
    free(af->path);
    free(af->tmp_path);
    af->path = af->tmp_path = NULL;
    af->fp = NULL;
}

wt_status wt_atomic_commit(wt_atomic_file *af)
{
    bool ok = fflush(af->fp) == 0 && !ferror(af->fp);
#ifdef _WIN32
    ok = ok && _commit(_fileno(af->fp)) == 0;
#else
    ok = ok && fsync(fileno(af->fp)) == 0;
#endif
    ok = (fclose(af->fp) == 0) && ok;
    af->fp = NULL;
    if (ok) {
#ifdef _WIN32
        wchar_t *wfrom = widen(af->tmp_path), *wto = widen(af->path);
        /* Another program (a virus checker, the search indexer, a backup tool)
         * may have the file open for a moment: try again for up to 2 seconds. */
        ok = false;
        for (int tries = 0; wfrom && wto && !ok && tries < 40; tries++) {
            ok = MoveFileExW(wfrom, wto, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
            if (!ok) {
                DWORD e = GetLastError();
                if (e != ERROR_ACCESS_DENIED && e != ERROR_SHARING_VIOLATION &&
                    e != ERROR_LOCK_VIOLATION)
                    break;
                Sleep(50);
            }
        }
        free(wfrom);
        free(wto);
#else
        ok = rename(af->tmp_path, af->path) == 0;
#endif
    }
    if (!ok)
        wt_remove(af->tmp_path);
    atomic_free(af);
    return ok ? WT_OK : WT_ERR_IO;
}

void wt_atomic_abort(wt_atomic_file *af)
{
    if (af->fp) {
        fclose(af->fp);
        wt_remove(af->tmp_path);
    }
    atomic_free(af);
}

static void sleep_ms(int ms)
{
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&ts, NULL);
#endif
}

#ifdef _WIN32
/* Open (or create) the lock file with no sharing and delete-on-close.
 * Returns 0, EEXIST while someone else holds it, or another errno value. */
static int lock_open(const char *path, void **handle)
{
    wchar_t *wp = widen(path);
    if (!wp)
        return errno;
    HANDLE h = CreateFileW(wp, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    DWORD e = GetLastError();
    free(wp);
    if (h == INVALID_HANDLE_VALUE)
        /* held by someone, or being deleted by its last holder right now */
        return e == ERROR_SHARING_VIOLATION || e == ERROR_ACCESS_DENIED || e == ERROR_LOCK_VIOLATION
                   ? EEXIST
                   : EIO;
    *handle = h;
    return 0;
}
#else
/* Exclusively create the lock file. Returns 0, or an errno value. */
static int lock_open(const char *path, void **handle)
{
    *handle = NULL;
    int fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0666);
    if (fd < 0)
        return errno;
    close(fd);
    return 0;
}
#endif

wt_status wt_lock_acquire(wt_lock *lk, const char *path, int timeout_ms)
{
    lk->handle = NULL;
    lk->lock_path = with_suffix(path, ".lock");
    if (!lk->lock_path)
        return WT_ERR_NOMEM;
    int err;
    for (int waited = 0;; waited += 50) {
        if ((err = lock_open(lk->lock_path, &lk->handle)) == 0)
            return WT_OK;
        if (err != EEXIST || waited >= timeout_ms)
            break;
        sleep_ms(50);
    }
    free(lk->lock_path);
    lk->lock_path = NULL;
    return err == EEXIST ? WT_ERR_BUSY : WT_ERR_IO;
}

void wt_lock_release(wt_lock *lk)
{
    if (lk->lock_path) {
#ifdef _WIN32
        CloseHandle(lk->handle); /* delete-on-close removes the file */
#else
        wt_remove(lk->lock_path);
#endif
        free(lk->lock_path);
        lk->lock_path = NULL;
        lk->handle = NULL;
    }
}

static int ci_cmp(const char *a, const char *b)
{
    for (;; a++, b++) {
        int x = (*a >= 'A' && *a <= 'Z') ? *a + 32 : *a;
        int y = (*b >= 'A' && *b <= 'Z') ? *b + 32 : *b;
        if (x != y || !x)
            return x - y;
    }
}

static bool ends_with(const char *s, const char *suffix)
{
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && ci_cmp(s + a - b, suffix) == 0;
}

#ifndef _WIN32
static bool is_folder(const char *dir, const char *name)
{
    char *p = wt_path_join(dir, name);
    struct stat sb;
    bool yes = p && lstat(p, &sb) == 0 && S_ISDIR(sb.st_mode);
    free(p);
    return yes;
}
#endif

int wt_rmdir(const char *path)
{
#ifdef _WIN32
    wchar_t *wp = widen(path);
    int rc = wp && RemoveDirectoryW(wp) ? 0 : -1;
    free(wp);
    return rc;
#else
    return rmdir(path);
#endif
}

/* Files ending in suffix, or folders starting with prefix. */
static wt_status list_dir(const char *dir, const char *suffix, const char *prefix, char ***names,
                          size_t *count)
{
    *names = NULL;
    *count = 0;
    size_t cap = 0;
    wt_status st = WT_OK;
#ifdef _WIN32
    char *pat = wt_path_join(dir, "*");
    wchar_t *wp = pat ? widen(pat) : NULL;
    free(pat);
    if (!wp)
        return WT_ERR_NOMEM;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wp, &fd);
    free(wp);
    if (h == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND ? WT_OK : WT_ERR_IO;
    do {
        bool folder = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (folder != (prefix != NULL) ||
            (folder && (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)))
            continue;
        char name[MAX_PATH * 3];
        if (!WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, sizeof name, NULL, NULL))
            continue;
#else
    DIR *d = opendir(dir);
    if (!d)
        return WT_ERR_IO;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        const char *name = e->d_name;
        if (name[0] == '.' || (prefix && !is_folder(dir, name)))
            continue;
#endif
        if (prefix ? strncmp(name, prefix, strlen(prefix)) != 0 : !ends_with(name, suffix))
            continue;
        if (*count == cap) {
            cap = cap ? cap * 2 : 32;
            char **grown = realloc(*names, cap * sizeof **names);
            if (!grown) {
                st = WT_ERR_NOMEM;
                break;
            }
            *names = grown;
        }
        size_t len = strlen(name) + 1;
        char *copy = malloc(len);
        if (!copy) {
            st = WT_ERR_NOMEM;
            break;
        }
        memcpy(copy, name, len);
        (*names)[(*count)++] = copy;
#ifdef _WIN32
    } while (FindNextFileW(h, &fd));
    FindClose(h);
#else
    }
    closedir(d);
#endif
    if (st != WT_OK) {
        wt_free_list(*names, *count);
        *names = NULL;
        *count = 0;
    }
    return st;
}

wt_status wt_list_files(const char *dir, const char *suffix, char ***names, size_t *count)
{
    return list_dir(dir, suffix, NULL, names, count);
}

wt_status wt_list_folders(const char *dir, const char *prefix, char ***names, size_t *count)
{
    return list_dir(dir, NULL, prefix, names, count);
}

void wt_free_list(char **names, size_t count)
{
    for (size_t i = 0; i < count; i++)
        free(names[i]);
    free(names);
}

#ifdef _WIN32
void wt_registry_migrate(void)
{
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Bookr", 0, KEY_READ, &key) == ERROR_SUCCESS) {
        RegCloseKey(key); /* already done (or set up fresh) */
        return;
    }
    HKEY old;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\WorkTracer", 0, KEY_READ, &old) != ERROR_SUCCESS)
        return;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Bookr", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &key,
                        NULL) == ERROR_SUCCESS) {
        RegCopyTreeW(old, NULL, key);
        RegCloseKey(key);
    }
    RegCloseKey(old);
}
#else
void wt_registry_migrate(void) {}
#endif
