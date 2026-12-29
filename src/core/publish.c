/* Bookr - publishing the WebLink files by FTP (see publish.h). */
#include "publish.h"

#include "netconn.h"

#include "date.h"
#include "fsutil.h"
#include "strutil.h"
#include "weblink.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The name a file has while it is being sent. It keeps the ending, so a
 * protected file is never readable on the website, not even half-sent. */
#define TMP_NAME "uploading-%s"

char *wt_weblink_dir(const char *data_dir)
{
    return wt_path_join(data_dir, "weblink");
}

#ifdef _WIN32

#include <ws2tcpip.h>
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

/* ---- FTPS: FTP over TLS ----
 * WinINet has no FTPS, so this speaks FTP itself over netconn.c. The log-on
 * and every file are encrypted; if the server can't do that the upload stops,
 * and never goes on unencrypted. */

/* One reply; its code, or -1. Lines of a long reply, "220-...", are skipped
 * up to the last, which starts with the same code and a space. */
static int ftp_reply(wt_conn *c, char *text, size_t size)
{
    int first = 0;
    text[0] = '\0';
    for (;;) {
        char *nl;
        while (!(nl = memchr(c->plain, '\n', c->nplain)))
            if (c->nplain >= sizeof c->plain || !wt_conn_fill(c))
                return -1;
        size_t len = (size_t)(nl - c->plain) + 1;
        char line[512];
        size_t keep = len < sizeof line ? len : sizeof line - 1;
        memcpy(line, c->plain, keep);
        line[keep] = '\0';
        memmove(c->plain, c->plain + len, c->nplain - len);
        c->nplain -= len;
        line[strcspn(line, "\r\n")] = '\0';
        int code = 0;
        if (strspn(line, "0123456789") == 3)
            code = atoi(line);
        if (!first) {
            if (!code)
                return -1;
            first = code;
        }
        if (code == first && line[3] != '-') {
            snprintf(text, size, "%s", line);
            return code;
        }
    }
}

/* Send "VERB arg" and read the reply; -1 when the connection is lost. */
static int ftp_cmd(wt_conn *c, const char *verb, const char *arg, char *text, size_t size)
{
    char line[600];
    int n = snprintf(line, sizeof line, "%s%s%s\r\n", verb, arg ? " " : "", arg ? arg : "");
    text[0] = '\0';
    bool ok = n > 0 && (size_t)n < sizeof line && wt_conn_write(c, line, (size_t)n);
    SecureZeroMemory(line, sizeof line);
    return ok ? ftp_reply(c, text, size) : -1;
}

static wt_status ftp_failed(wt_conn *c, const char *what, int code, const char *text)
{
    if (code < 0)
        return wt_conn_fail(c, "%s: the server stopped answering", what);
    return wt_conn_fail(c, "%s: %s", what, text);
}

/* Ask for a data port. The server's own address in a PASV reply is ignored:
 * behind a router it is often wrong, and the files must go to this server. */
static int ftp_data_port(wt_conn *c, char *text, size_t size)
{
    const char *p;
    if (ftp_cmd(c, "EPSV", NULL, text, size) == 229 && (p = strstr(text, "(|||")) != NULL) {
        int port = atoi(p + 4);
        return port > 0 && port < 65536 ? port : -1;
    }
    if (ftp_cmd(c, "PASV", NULL, text, size) != 227)
        return -1;
    for (p = text + 3; *p; p++) {
        unsigned a[6];
        if (*p >= '0' && *p <= '9') {
            if (sscanf(p, "%u,%u,%u,%u,%u,%u", &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) == 6 &&
                a[4] < 256 && a[5] < 256)
                return (int)(a[4] * 256 + a[5]);
            return -1;
        }
    }
    return -1;
}

static bool one_line(const char *s)
{
    return !strpbrk(s, "\r\n");
}

static wt_status ftps_put(wt_conn *c, const char *host, const char *addr, const char *local,
                          const char *name, char *err, size_t errsize)
{
    char what[120], text[512];
    snprintf(what, sizeof what, "Sending %s failed", name);
    FILE *fp = wt_fopen(local, "rb");
    if (!fp)
        return wt_conn_fail(c, "%s: a local file is missing", what);
    int port = ftp_data_port(c, text, sizeof text);
    if (port < 0) {
        fclose(fp);
        return wt_conn_fail(c, "%s: the server gave no data connection. %s", what, text);
    }
    wt_conn *d = malloc(sizeof *d);
    if (!d) {
        fclose(fp);
        return WT_ERR_NOMEM;
    }
    wt_conn_init(d, "FTP server", err, errsize);
    d->shared_cred = &c->cred; /* many servers insist the session is resumed */
    wt_status st = wt_conn_open(d, addr, port);
    if (st == WT_OK) {
        int code = ftp_cmd(c, "STOR", name, text, sizeof text);
        if (code != 150 && code != 125)
            st = ftp_failed(c, what, code, text);
    }
    if (st == WT_OK)
        st = wt_conn_tls(d, host);
    if (st == WT_OK) {
        char buf[8192];
        size_t n;
        while (st == WT_OK && (n = fread(buf, 1, sizeof buf, fp)) > 0)
            if (!wt_conn_write(d, buf, n))
                st = wt_conn_fail(c, "%s: the connection was lost", what);
        if (st == WT_OK && ferror(fp))
            st = wt_conn_fail(c, "%s: the local file couldn't be read", what);
        if (st == WT_OK && !wt_conn_finish(d))
            st = wt_conn_fail(c, "%s: the connection was lost", what);
    }
    fclose(fp);
    wt_conn_close(d);
    free(d);
    if (st == WT_OK) {
        int code = ftp_reply(c, text, sizeof text);
        if (code < 200 || code > 299)
            st = ftp_failed(c, what, code, text);
    }
    return st;
}

static wt_status ftps_session(wt_conn *c, const char *host, int port, const char *user,
                              const char *password, const char *dir, const char *local_dir,
                              const char *const *files, size_t nfiles, const char *const *gone,
                              size_t ngone, char *err, size_t errsize)
{
    char text[512];
    int code;
    bool implicit = port == 990; /* the old way: encrypted from the start */
    wt_status st = wt_conn_open(c, host, port);
    if (st == WT_OK && implicit)
        st = wt_conn_tls(c, host);
    if (st != WT_OK)
        return st;
    if ((code = ftp_reply(c, text, sizeof text)) != 220)
        return ftp_failed(c, "Connecting to the FTP server failed", code, text);
    if (!implicit) {
        code = ftp_cmd(c, "AUTH", "TLS", text, sizeof text);
        if (code != 234)
            return ftp_failed(c, "The server doesn't offer FTPS, so nothing was sent", code, text);
        if ((st = wt_conn_tls(c, host)) != WT_OK)
            return st;
    }
    code = ftp_cmd(c, "USER", user, text, sizeof text);
    if (code == 331)
        code = ftp_cmd(c, "PASS", password, text, sizeof text);
    if (code != 230 && code != 232)
        return ftp_failed(c, "The user name or password was refused", code, text);
    if ((code = ftp_cmd(c, "PBSZ", "0", text, sizeof text)) != 200 ||
        (code = ftp_cmd(c, "PROT", "P", text, sizeof text)) != 200)
        return ftp_failed(c, "The server won't encrypt the files, so nothing was sent", code, text);
    if ((code = ftp_cmd(c, "TYPE", "I", text, sizeof text)) != 200)
        return ftp_failed(c, "Starting the upload failed", code, text);
    if (dir[0] && (code = ftp_cmd(c, "CWD", dir, text, sizeof text)) / 100 != 2) {
        ftp_failed(c, "The folder on the server couldn't be opened", code, text);
        return WT_ERR_NOT_FOUND;
    }

    /* data connections go to the very machine this one reached */
    struct sockaddr_storage sa;
    int salen = sizeof sa;
    char addr[NI_MAXHOST];
    if (getpeername(c->s, (struct sockaddr *)&sa, &salen) != 0 ||
        getnameinfo((struct sockaddr *)&sa, salen, addr, sizeof addr, NULL, 0, NI_NUMERICHOST) != 0)
        return wt_conn_fail(c, "The connection to the FTP server was lost.");
    for (size_t i = 0; st == WT_OK && i < nfiles; i++) {
        char *local = wt_path_join(local_dir, files[i]);
        char tmpname[80];
        snprintf(tmpname, sizeof tmpname, TMP_NAME, files[i]);
        st = local ? ftps_put(c, host, addr, local, tmpname, err, errsize) : WT_ERR_NOMEM;
        free(local);
        if (st != WT_OK)
            break;
        ftp_cmd(c, "DELE", files[i], text, sizeof text); /* some servers won't rename over a file */
        code = ftp_cmd(c, "RNFR", tmpname, text, sizeof text);
        if (code == 350)
            code = ftp_cmd(c, "RNTO", files[i], text, sizeof text);
        if (code != 250) {
            char what[120];
            snprintf(what, sizeof what, "Renaming %s on the server failed", files[i]);
            st = ftp_failed(c, what, code, text);
        }
    }
    for (size_t i = 0; st == WT_OK && i < ngone; i++) {
        /* 550: not there, as usual */
        code = ftp_cmd(c, "DELE", gone[i], text, sizeof text);
        if (code < 0)
            st = ftp_failed(c, "Removing the old files failed", code, text);
    }
    if (st == WT_OK)
        ftp_cmd(c, "QUIT", NULL, text, sizeof text); /* the files are up; its reply doesn't matter */
    return st;
}

static wt_status ftps_upload(const char *host, int port, const char *user, const char *password,
                             const char *remote_dir, const char *local_dir,
                             const char *const *files, size_t nfiles, const char *const *gone,
                             size_t ngone, char *err, size_t errsize)
{
    user = user && user[0] ? user : "anonymous";
    password = password ? password : "";
    remote_dir = remote_dir ? remote_dir : "";
    if (!one_line(user) || !one_line(password) || !one_line(remote_dir)) {
        snprintf(err, errsize, "The user name, password and folder must each be one line.");
        return WT_ERR_INVALID;
    }
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        snprintf(err, errsize, "Starting the upload failed.");
        return WT_ERR_IO;
    }
    wt_conn *c = malloc(sizeof *c);
    wt_status st = WT_ERR_NOMEM;
    if (c) {
        wt_conn_init(c, "FTP server", err, errsize);
        st = ftps_session(c, host, port > 0 ? port : 21, user, password, remote_dir, local_dir,
                          files, nfiles, gone, ngone, err, errsize);
        wt_conn_close(c);
        SecureZeroMemory(c, sizeof *c);
        free(c);
    }
    WSACleanup();
    if (st == WT_ERR_NOMEM)
        snprintf(err, errsize, "Out of memory.");
    return st;
}

wt_status wt_ftp_upload(const char *host, int port, bool tls, const char *user,
                        const char *password, const char *remote_dir, const char *local_dir,
                        const char *const *files, size_t nfiles, const char *const *gone,
                        size_t ngone, char *err, size_t errsize)
{
    err[0] = '\0';
    if (!host || !host[0]) {
        snprintf(err, errsize, "No FTP server is set.");
        return WT_ERR_INVALID;
    }
    if (tls)
        return ftps_upload(host, port, user, password, remote_dir, local_dir, files, nfiles, gone,
                           ngone, err, errsize);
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
        snprintf(tmpname, sizeof tmpname, TMP_NAME, files[i]);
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
    for (size_t i = 0; st == WT_OK && i < ngone; i++) {
        wchar_t *w = widen(gone[i]);
        if (w)
            FtpDeleteFileW(ftp, w); /* it usually isn't there */
        free(w);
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
    bool tls;
    bool protect;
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
    j.tls = db->settings.ftp_tls;
    j.protect = db->settings.weblink_protect;
    WT_SET(j.user, db->settings.ftp_user);
    WT_SET(j.folder, db->settings.ftp_folder);
    j.local = wt_weblink_dir(db->dir);
    return j;
}

/* ---- a private copy to upload from ----
 * Windows won't replace a file that is being read, so uploading straight from
 * the data folder made the next save wait for a slow upload, and then fail to
 * write the files. They are copied to this user's temporary folder first. */

#define STAGE_PREFIX "bookr-upload-"

static char *temp_dir(void)
{
    wchar_t w[MAX_PATH + 1];
    DWORD n = GetTempPathW(MAX_PATH + 1, w);
    if (n == 0 || n > MAX_PATH)
        return NULL;
    int size = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = size > 0 ? malloc((size_t)size) : NULL;
    if (s && !WideCharToMultiByte(CP_UTF8, 0, w, -1, s, size, NULL, NULL)) {
        free(s);
        s = NULL;
    }
    return s;
}

static void stage_remove(const char *dir)
{
    for (int k = 0; k < 2; k++)
        for (size_t i = 0; i < WT_WEBLINK_FILE_COUNT; i++) {
            char *p = wt_path_join(dir, wt_weblink_names(k != 0)[i]);
            if (p)
                wt_remove(p);
            free(p);
        }
    wt_rmdir(dir);
}

/* Remove copies left by a Bookr that was closed in the middle of an upload. */
static void stage_clean(const char *temp)
{
    char **names;
    size_t n;
    if (wt_list_folders(temp, STAGE_PREFIX, &names, &n) != WT_OK)
        return;
    for (size_t i = 0; i < n; i++) {
        DWORD pid = (DWORD)strtoul(names[i] + strlen(STAGE_PREFIX), NULL, 10);
        HANDLE h = pid ? OpenProcess(SYNCHRONIZE, FALSE, pid) : NULL;
        if (h) {
            CloseHandle(h); /* still running, perhaps still uploading */
        } else if (pid && GetLastError() == ERROR_INVALID_PARAMETER) { /* no such program */
            char *dir = wt_path_join(temp, names[i]);
            if (dir)
                stage_remove(dir);
            free(dir);
        }
    }
    wt_free_list(names, n);
}

static bool copy_file(const char *from, const char *to)
{
    FILE *in = NULL;
    /* a save may be replacing it at this moment: try for up to 2 seconds */
    for (int tries = 0; !(in = wt_fopen(from, "rb")) && tries < 40; tries++)
        Sleep(50);
    if (!in)
        return false;
    FILE *out = wt_fopen(to, "wb");
    bool ok = out != NULL;
    char buf[8192];
    size_t n;
    while (ok && (n = fread(buf, 1, sizeof buf, in)) > 0)
        ok = fwrite(buf, 1, n, out) == n;
    ok = ok && !ferror(in);
    fclose(in);
    if (out && fclose(out) != 0)
        ok = false;
    return ok;
}

/* Copy the files into a new folder; its path (malloc'd), or NULL. */
static char *stage_files(const char *local, const char *const *files, size_t nfiles)
{
    static volatile LONG count;
    char *temp = temp_dir();
    if (!temp)
        return NULL;
    stage_clean(temp);
    char name[60];
    snprintf(name, sizeof name, STAGE_PREFIX "%lu-%ld", (unsigned long)GetCurrentProcessId(),
             (long)InterlockedIncrement(&count));
    char *dir = wt_path_join(temp, name);
    free(temp);
    if (!dir)
        return NULL;
    bool ok = wt_mkdir(dir) == WT_OK;
    for (size_t i = 0; ok && i < nfiles; i++) {
        char *from = wt_path_join(local, files[i]), *to = wt_path_join(dir, files[i]);
        ok = from && to && copy_file(from, to);
        free(from);
        free(to);
    }
    if (!ok) {
        stage_remove(dir);
        free(dir);
        dir = NULL;
    }
    return dir;
}

static wt_status run_job(const job *j, const char *password, char *err, size_t errsize)
{
    const char *const *files = wt_weblink_names(j->protect);
    char *stage = stage_files(j->local, files, WT_WEBLINK_FILE_COUNT);
    if (!stage) {
        snprintf(err, errsize, "The WebLink files couldn't be copied for sending.");
        return WT_ERR_IO;
    }
    char pw[256] = "";
    if (password)
        wt_strcpy(pw, sizeof pw, password);
    else
        wt_ftp_password_load(pw, sizeof pw);
    wt_status st = wt_ftp_upload(j->host, j->port, j->tls, j->user, pw, j->folder, stage,
                                 files, WT_WEBLINK_FILE_COUNT,
                                 wt_weblink_names(!j->protect), WT_WEBLINK_FILE_COUNT, err, errsize);
    SecureZeroMemory(pw, sizeof pw);
    stage_remove(stage);
    free(stage);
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

wt_status wt_ftp_upload(const char *host, int port, bool tls, const char *user,
                        const char *password, const char *remote_dir, const char *local_dir,
                        const char *const *files, size_t nfiles, const char *const *gone,
                        size_t ngone, char *err, size_t errsize)
{
    (void)gone, (void)ngone;
    (void)tls, (void)host, (void)port, (void)user, (void)password, (void)remote_dir, (void)local_dir;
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
