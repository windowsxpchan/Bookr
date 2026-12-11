/* Bookr - publishing the WebLink files by FTP (see publish.h). */
#include "publish.h"

#include "date.h"
#include "fsutil.h"
#include "strutil.h"
#include "weblink.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const wt_weblink_files[WT_WEBLINK_FILE_COUNT] = {"upload.dat", "sname.dat",
                                                             "webstock.dat", "currency.dat"};

char *wt_weblink_dir(const char *data_dir)
{
    return wt_path_join(data_dir, "weblink");
}

#ifdef _WIN32

#include <windows.h>
#include <wincrypt.h>
#include <wininet.h>

static wchar_t *widen(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = n > 0 ? malloc((size_t)n * sizeof *w) : NULL;
    if (w && !MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n)) {
        free(w);
        w = NULL;
    }
    return w;
}

/* The reason for the last WinINet failure, with the server's reply. */
static void inet_error(const char *what, char *err, size_t errsize)
{
    DWORD code = GetLastError();
    char reply[400] = "";
    if (code == ERROR_INTERNET_EXTENDED_ERROR) {
        DWORD ecode, n = sizeof reply;
        if (InternetGetLastResponseInfoA(&ecode, reply, &n)) {
            reply[sizeof reply - 1] = '\0';
            for (char *p = reply; *p; p++)
                if (*p == '\r' || *p == '\n')
                    *p = ' ';
            size_t len = strlen(reply);
            while (len && reply[len - 1] == ' ')
                reply[--len] = '\0';
        }
    }
    const char *why = reply[0] ? reply
                      : code == ERROR_INTERNET_NAME_NOT_RESOLVED ? "the server name wasn't found"
                      : code == ERROR_INTERNET_CANNOT_CONNECT    ? "the server didn't answer"
                      : code == ERROR_INTERNET_TIMEOUT           ? "the server stopped answering"
                      : code == ERROR_INTERNET_LOGIN_FAILURE     ? "the user name or password was refused"
                      : code == ERROR_INTERNET_INCORRECT_PASSWORD  ? "the user name or password was refused"
                      : code == ERROR_INTERNET_INCORRECT_USER_NAME ? "the user name or password was refused"
                      : code == ERROR_FILE_NOT_FOUND             ? "a local file is missing"
                                                                 : NULL;
    if (why)
        snprintf(err, errsize, "%s: %s", what, why);
    else
        snprintf(err, errsize, "%s (error %lu)", what, (unsigned long)code);
}

wt_status wt_ftp_upload(const char *host, int port, const char *user, const char *password,
                        const char *remote_dir, const char *local_dir,
                        const char *const *files, size_t nfiles, char *err, size_t errsize)
{
    err[0] = '\0';
    if (!host || !host[0]) {
        snprintf(err, errsize, "No FTP server is set.");
        return WT_ERR_INVALID;
    }
    wt_status st = WT_OK;
    wchar_t *whost = widen(host), *wuser = widen(user && user[0] ? user : "anonymous"),
            *wpw = widen(password ? password : ""), *wdir = widen(remote_dir ? remote_dir : "");
    HINTERNET net = NULL, ftp = NULL;
    if (!whost || !wuser || !wpw || !wdir) {
        snprintf(err, errsize, "Out of memory.");
        st = WT_ERR_NOMEM;
        goto done;
    }
    net = InternetOpenW(L"Bookr", INTERNET_OPEN_TYPE_DIRECT, NULL, NULL, 0);
    if (!net) {
        inet_error("Starting the upload failed", err, errsize);
        st = WT_ERR_IO;
        goto done;
    }
    DWORD timeout = 20000;
    InternetSetOptionW(net, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof timeout);
    InternetSetOptionW(net, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof timeout);
    InternetSetOptionW(net, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof timeout);
    ftp = InternetConnectW(net, whost, (INTERNET_PORT)(port > 0 ? port : 21), wuser, wpw,
                           INTERNET_SERVICE_FTP, INTERNET_FLAG_PASSIVE, 0);
    if (!ftp) {
        inet_error("Connecting to the FTP server failed", err, errsize);
        st = WT_ERR_IO;
        goto done;
    }
    if (wdir[0] && !FtpSetCurrentDirectoryW(ftp, wdir)) {
        inet_error("The folder on the server couldn't be opened", err, errsize);
        st = WT_ERR_NOT_FOUND;
        goto done;
    }
    for (size_t i = 0; st == WT_OK && i < nfiles; i++) {
        char *local = wt_path_join(local_dir, files[i]);
        char tmpname[80];
        snprintf(tmpname, sizeof tmpname, "%s.uploading", files[i]);
        wchar_t *wlocal = local ? widen(local) : NULL, *wname = widen(files[i]),
                *wtmp = widen(tmpname);
        if (!wlocal || !wname || !wtmp) {
            snprintf(err, errsize, "Out of memory.");
            st = WT_ERR_NOMEM;
        } else if (!FtpPutFileW(ftp, wlocal, wtmp, FTP_TRANSFER_TYPE_BINARY, 0)) {
            char what[120];
            snprintf(what, sizeof what, "Sending %s failed", files[i]);
            inet_error(what, err, errsize);
            st = WT_ERR_IO;
        } else {
            FtpDeleteFileW(ftp, wname); /* some servers won't rename over a file */
            if (!FtpRenameFileW(ftp, wtmp, wname)) {
                char what[120];
                snprintf(what, sizeof what, "Renaming %s on the server failed", files[i]);
                inet_error(what, err, errsize);
                st = WT_ERR_IO;
            }
        }
        free(local);
        free(wlocal);
        free(wname);
        free(wtmp);
    }
done:
    if (ftp)
        InternetCloseHandle(ftp);
    if (net)
        InternetCloseHandle(net);
    if (wpw)
        SecureZeroMemory(wpw, wcslen(wpw) * sizeof *wpw);
    free(whost);
    free(wuser);
    free(wpw);
    free(wdir);
    return st;
}

/* ---- the password, per PC ---- */

#define REG_KEY L"Software\\Bookr"
#define REG_VALUE L"FtpPassword"

wt_status wt_ftp_password_save(const char *pw)
{
    HKEY key;
    if (!pw || !pw[0]) {
        if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
            RegDeleteValueW(key, REG_VALUE);
            RegCloseKey(key);
        }
        return WT_OK;
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, NULL, 0, KEY_WRITE, NULL, &key, NULL) !=
        ERROR_SUCCESS)
        return WT_ERR_IO;
    wt_status st = WT_OK;
    DATA_BLOB in = {(DWORD)strlen(pw), (BYTE *)pw}, out = {0};
    if (!CryptProtectData(&in, L"Bookr FTP", NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        st = WT_ERR_IO;
    } else {
        if (RegSetValueExW(key, REG_VALUE, 0, REG_BINARY, out.pbData, out.cbData) != ERROR_SUCCESS)
            st = WT_ERR_IO;
        LocalFree(out.pbData);
    }
    RegCloseKey(key);
    return st;
}

bool wt_ftp_password_load(char *out, size_t size)
{
    out[0] = '\0';
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    BYTE blob[2048];
    DWORD n = sizeof blob, type;
    LONG r = RegQueryValueExW(key, REG_VALUE, NULL, &type, blob, &n);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS || type != REG_BINARY)
        return false;
    DATA_BLOB in = {n, blob}, plain = {0};
    if (!CryptUnprotectData(&in, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &plain))
        return false;
    bool ok = plain.cbData < size;
    if (ok) {
        memcpy(out, plain.pbData, plain.cbData);
        out[plain.cbData] = '\0';
    }
    SecureZeroMemory(plain.pbData, plain.cbData);
    LocalFree(plain.pbData);
    return ok;
}

/* ---- publishing ---- */

typedef struct {
    char host[121];
    int port;
    char user[81];
    char folder[241];
    char *local; /* malloc'd */
} job;

static job make_job(const wt_db *db)
{
    job j;
    memset(&j, 0, sizeof j);
    WT_SET(j.host, db->settings.ftp_host);
    j.port = db->settings.ftp_port;
    WT_SET(j.user, db->settings.ftp_user);
    WT_SET(j.folder, db->settings.ftp_folder);
    j.local = wt_weblink_dir(db->dir);
    return j;
}

static wt_status run_job(const job *j, const char *password, char *err, size_t errsize)
{
    char pw[256] = "";
    if (password)
        wt_strcpy(pw, sizeof pw, password);
    else
        wt_ftp_password_load(pw, sizeof pw);
    wt_status st = wt_ftp_upload(j->host, j->port, j->user, pw, j->folder, j->local,
                                 wt_weblink_files, WT_WEBLINK_FILE_COUNT, err, errsize);
    SecureZeroMemory(pw, sizeof pw);
    return st;
}

static wt_status export_files(const wt_db *db, char *err, size_t errsize)
{
    char *dir = wt_weblink_dir(db->dir);
    wt_status st = dir ? wt_weblink_export(db, dir) : WT_ERR_NOMEM;
    free(dir);
    if (st != WT_OK)
        snprintf(err, errsize, "The WebLink files couldn't be written: %s.", wt_status_str(st));
    return st;
}

wt_status wt_weblink_publish(const wt_db *db, const char *password, char *err, size_t errsize)
{
    err[0] = '\0';
    if (!db->settings.ftp_host[0]) {
        snprintf(err, errsize, "No FTP server is set.");
        return WT_ERR_INVALID;
    }
    wt_status st = export_files(db, err, errsize);
    if (st != WT_OK)
        return st;
    job j = make_job(db);
    st = j.local ? run_job(&j, password, err, errsize) : WT_ERR_NOMEM;
    free(j.local);
    return st;
}

/* the background uploader: one at a time, with the newest job waiting */
static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_lock;
static HANDLE g_thread;
static bool g_have_next;
static job g_next;
static char g_status[400];

static BOOL CALLBACK init_lock(PINIT_ONCE once, PVOID param, PVOID *ctx)
{
    (void)once;
    (void)param;
    (void)ctx;
    InitializeCriticalSection(&g_lock);
    return TRUE;
}

static DWORD WINAPI uploader(LPVOID arg)
{
    (void)arg;
    for (;;) {
        EnterCriticalSection(&g_lock);
        if (!g_have_next) {
            CloseHandle(g_thread);
            g_thread = NULL;
            LeaveCriticalSection(&g_lock);
            return 0;
        }
        job j = g_next;
        g_have_next = false;
        LeaveCriticalSection(&g_lock);

        char err[300] = "", when[6];
        wt_status st = run_job(&j, NULL, err, sizeof err);
        free(j.local);
        wt_time_format(wt_time_now(), when);
        EnterCriticalSection(&g_lock);
        if (st == WT_OK)
            snprintf(g_status, sizeof g_status, "WebLink uploaded at %s", when);
        else
            snprintf(g_status, sizeof g_status, "WebLink upload failed at %s: %s", when, err);
        LeaveCriticalSection(&g_lock);
    }
}

void wt_weblink_publish_async(const wt_db *db)
{
    if (!db->settings.ftp_auto || !db->settings.ftp_host[0])
        return;
    InitOnceExecuteOnce(&g_once, init_lock, NULL, NULL);
    char err[300];
    if (export_files(db, err, sizeof err) != WT_OK) {
        EnterCriticalSection(&g_lock);
        WT_SET(g_status, err);
        LeaveCriticalSection(&g_lock);
        return;
    }
    job j = make_job(db);
    if (!j.local)
        return;
    EnterCriticalSection(&g_lock);
    if (g_have_next)
        free(g_next.local);
    g_next = j;
    g_have_next = true;
    if (!g_thread) {
        g_thread = CreateThread(NULL, 0, uploader, NULL, 0, NULL);
        if (!g_thread) {
            g_have_next = false;
            free(g_next.local);
        }
    }
    LeaveCriticalSection(&g_lock);
}

bool wt_weblink_publish_wait(unsigned ms)
{
    InitOnceExecuteOnce(&g_once, init_lock, NULL, NULL);
    ULONGLONG end = GetTickCount64() + ms;
    for (;;) {
        EnterCriticalSection(&g_lock);
        bool busy = g_thread != NULL;
        LeaveCriticalSection(&g_lock);
        if (!busy)
            return true;
        if (GetTickCount64() >= end)
            return false;
        Sleep(50);
    }
}

void wt_weblink_publish_status(char *out, size_t size)
{
    InitOnceExecuteOnce(&g_once, init_lock, NULL, NULL);
    EnterCriticalSection(&g_lock);
    wt_strcpy(out, size, g_status);
    LeaveCriticalSection(&g_lock);
}

#else /* not Windows: uploading isn't built in */

wt_status wt_ftp_upload(const char *host, int port, const char *user, const char *password,
                        const char *remote_dir, const char *local_dir,
                        const char *const *files, size_t nfiles, char *err, size_t errsize)
{
    (void)host, (void)port, (void)user, (void)password, (void)remote_dir, (void)local_dir;
    (void)files, (void)nfiles;
    snprintf(err, errsize, "FTP upload needs Windows.");
    return WT_ERR_IO;
}
wt_status wt_ftp_password_save(const char *pw)
{
    (void)pw;
    return WT_ERR_IO;
}
bool wt_ftp_password_load(char *out, size_t size)
{
    if (size)
        out[0] = '\0';
    return false;
}
wt_status wt_weblink_publish(const wt_db *db, const char *password, char *err, size_t errsize)
{
    (void)db, (void)password;
    snprintf(err, errsize, "FTP upload needs Windows.");
    return WT_ERR_IO;
}
void wt_weblink_publish_async(const wt_db *db)
{
    (void)db;
}
bool wt_weblink_publish_wait(unsigned ms)
{
    (void)ms;
    return true;
}
void wt_weblink_publish_status(char *out, size_t size)
{
    if (size)
        out[0] = '\0';
}

#endif
