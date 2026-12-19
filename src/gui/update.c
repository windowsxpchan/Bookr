/* Bookr GUI - updates from GitHub.
 *
 * At start (unless turned off in the Help menu) a background thread asks
 * GitHub for Bookr's latest release. If it is newer than this copy, it
 * downloads that release's program file for this build (64- or 32-bit),
 * checks its size and SHA-256 against what GitHub lists for it, and swaps
 * it in. Windows lets a running program's file be renamed, so the running
 * Bookr.exe becomes Bookr.exe.old (deleted at the next start) and the new
 * file takes its name. The new version runs from the next start; the main
 * window offers to restart straight away. bookr-cli.exe, when it sits next
 * to Bookr.exe, is updated the same way.
 *
 * The release must carry the program files as plain assets named
 * Bookr-windows-x64.exe, Bookr-windows-x86.exe, bookr-cli-windows-x64.exe
 * and bookr-cli-windows-x86.exe. */
#include "gui.h"

#include "sha256.h"
#include "strutil.h"

#include <wininet.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifndef BOOKR_UPDATE_API /* a test build points this at a local server */
#  define BOOKR_UPDATE_API "https://api.github.com/repos/windowsxpchan/Bookr/releases/latest"
#endif

#if defined(_WIN64)
#  define ARCH "x64"
#else
#  define ARCH "x86"
#endif

#define REG_KEY L"Software\\Bookr"
#define MAX_JSON (4u << 20)
#define MAX_EXE (64u << 20)

static volatile LONG s_busy;   /* a check is running */
static char s_message[600];    /* what the last check found, for the user */
static char s_installed[32];   /* version installed, waiting for a restart */
static wchar_t s_exe[MAX_PATH]; /* this program's path, read at start before any rename */
static HWND volatile s_notify; /* told when the check ends: the main window or the update window */
static volatile LONG s_phase;  /* UPDATE_PHASE_* */
static volatile LONG s_done, s_total; /* bytes of the program file downloaded so far, and in all */
static char s_newver[32];      /* the newer version found, while it downloads */

/* ------------------------------------------------------------ settings */

bool update_auto(void)
{
    DWORD v = 1, sz = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, REG_KEY, trw(L"AutoUpdate"), RRF_RT_REG_DWORD, NULL, &v, &sz) !=
        ERROR_SUCCESS)
        return true; /* on unless turned off */
    return v != 0;
}

void update_set_auto(bool on)
{
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) ==
        ERROR_SUCCESS) {
        DWORD v = on ? 1 : 0;
        RegSetValueExW(k, trw(L"AutoUpdate"), 0, REG_DWORD, (const BYTE *)&v, sizeof v);
        RegCloseKey(k);
    }
}

const char *update_message(void) { return s_message; }
const char *update_installed(void) { return s_installed; }

/* ------------------------------------------------------------ helpers */

static int version_cmp(const char *a, const char *b)
{
    int x[3] = {0}, y[3] = {0};
    if (*a == 'v' || *a == 'V')
        a++;
    if (*b == 'v' || *b == 'V')
        b++;
    sscanf(a, "%d.%d.%d", &x[0], &x[1], &x[2]);
    sscanf(b, "%d.%d.%d", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; i++)
        if (x[i] != y[i])
            return x[i] < y[i] ? -1 : 1;
    return 0;
}

static void inet_err(const char *what, char *err, size_t size)
{
    DWORD e = GetLastError();
    if (e == ERROR_INTERNET_NAME_NOT_RESOLVED || e == ERROR_INTERNET_CANNOT_CONNECT ||
        e == ERROR_INTERNET_TIMEOUT)
        snprintf(err, size, TR("%s: GitHub couldn't be reached. Is this computer on the internet?"),
                 what);
    else if (e == 12157 || e == 12045 || e == 12169 || e == 12037 || e == 12038 || e == 12044 ||
             e == 12175)
        snprintf(err, size,
                 TR("%s: this computer couldn't make a secure connection to GitHub (error %lu). "
                 "On Windows 7, install Windows Update KB3140245, tick \"Use TLS 1.2\" in "
                 "Internet Options > Advanced, and check the date and time are right."),
                 what, (unsigned long)e);
    else if (e >= 12000 && e <= 12200)
        snprintf(err, size, TR("%s (internet error %lu)."), what, (unsigned long)e);
    else
        snprintf(err, size, TR("%s (error %lu)."), what, (unsigned long)e);
}

/* Fetches a URL into memory (NUL-terminated). */
static bool http_get(HINTERNET net, const char *url, size_t max, char **out, size_t *outlen,
                     char *err, size_t errsize, bool track)
{
    *out = NULL;
    *outlen = 0;
    wchar_t *wurl = ui_wide(url);
    if (!wurl) {
        snprintf(err, errsize, "%s", TR("Out of memory."));
        return false;
    }
    HINTERNET h = InternetOpenUrlW(net, wurl, L"Accept: application/vnd.github+json\r\n",
                                   (DWORD)-1,
                                   INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE |
                                       INTERNET_FLAG_NO_COOKIES | INTERNET_FLAG_NO_UI |
                                       INTERNET_FLAG_NO_AUTH,
                                   0);
    free(wurl);
    if (!h) {
        inet_err(TR("Checking for updates failed"), err, errsize);
        return false;
    }
    DWORD code = 0, sz = sizeof code;
    if (HttpQueryInfoW(h, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &code, &sz, NULL) &&
        code != 200) {
        snprintf(err, errsize, TR("GitHub answered with error %lu."), (unsigned long)code);
        InternetCloseHandle(h);
        return false;
    }
    if (track) { /* the progress bar follows this download */
        DWORD total = 0;
        sz = sizeof total;
        if (!HttpQueryInfoW(h, HTTP_QUERY_CONTENT_LENGTH | HTTP_QUERY_FLAG_NUMBER, &total, &sz, NULL))
            total = 0;
        InterlockedExchange(&s_total, (LONG)total);
        InterlockedExchange(&s_done, 0);
    }
    size_t cap = 64 * 1024, len = 0;
    char *buf = malloc(cap + 1);
    bool ok = buf != NULL;
    while (ok) {
        if (cap - len < 32 * 1024) {
            if (cap >= max) {
                snprintf(err, errsize, "%s", TR("The download is larger than expected."));
                ok = false;
                break;
            }
            char *nb = realloc(buf, cap * 2 + 1);
            if (!nb) {
                ok = false;
                break;
            }
            buf = nb;
            cap *= 2;
        }
        DWORD got = 0;
        if (!InternetReadFile(h, buf + len, (DWORD)(cap - len), &got)) {
            inet_err(TR("The download stopped"), err, errsize);
            ok = false;
            break;
        }
        if (got == 0)
            break;
        len += got;
        if (track)
            InterlockedExchange(&s_done, (LONG)len);
    }
    InternetCloseHandle(h);
    if (!ok) {
        if (!err[0])
            snprintf(err, errsize, "%s", TR("Out of memory."));
        free(buf);
        return false;
    }
    buf[len] = 0;
    *out = buf;
    *outlen = len;
    return true;
}

/* Finds "key": in [p, end) and returns the start of its value. */
static const char *json_value(const char *p, const char *end, const char *key)
{
    char pat[64];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    size_t n = strlen(pat);
    for (const char *q = p; q && q + n <= end; q++) {
        q = strstr(q, pat);
        if (!q || q + n > end)
            return NULL;
        const char *v = q + n;
        while (v < end && (*v == ' ' || *v == '\t' || *v == '\r' || *v == '\n'))
            v++;
        if (v < end && *v == ':') {
            v++;
            while (v < end && (*v == ' ' || *v == '\t' || *v == '\r' || *v == '\n'))
                v++;
            return v;
        }
    }
    return NULL;
}

/* Copies a JSON string value (v points at its opening quote). */
static bool json_string(const char *v, const char *end, char *out, size_t size)
{
    if (!v || v >= end || *v != '"' || size == 0)
        return false;
    size_t n = 0;
    for (v++; v < end && *v != '"'; v++) {
        char c = *v;
        if (c == '\\' && v + 1 < end) {
            c = *++v;
            if (c == 'u') /* not used in the fields read here */
                return false;
            if (c == 'n')
                c = '\n';
        }
        if (n + 1 >= size)
            return false;
        out[n++] = c;
    }
    out[n] = 0;
    return v < end;
}

typedef struct {
    char url[1024];
    char sha[65];       /* lower-case hex, or empty when GitHub didn't list one */
    unsigned long size; /* 0 when not listed */
} asset;

/* Finds the asset called name in the release JSON. */
static bool find_asset(const char *json, const char *end, const char *name, asset *a)
{
    memset(a, 0, sizeof *a);
    const char *p = json_value(json, end, "assets");
    while (p && p < end) {
        const char *v = json_value(p, end, "name");
        if (!v)
            return false;
        char got[200];
        const char *next = v + 1;
        if (json_string(v, end, got, sizeof got) && strcmp(got, name) == 0) {
            /* this asset's fields run up to the next asset's "name" */
            const char *stop = json_value(v + 1, end, "name");
            stop = stop ? stop : end;
            if (!json_string(json_value(v, stop, "browser_download_url"), stop, a->url,
                             sizeof a->url))
                return false;
            const char *s = json_value(v, stop, "size");
            if (s)
                a->size = strtoul(s, NULL, 10);
            char dig[100];
            if (json_string(json_value(v, stop, "digest"), stop, dig, sizeof dig) &&
                strncmp(dig, "sha256:", 7) == 0 && strlen(dig + 7) == 64) {
                for (int i = 0; i < 64; i++)
                    a->sha[i] = (char)((dig[7 + i] >= 'A' && dig[7 + i] <= 'F')
                                           ? dig[7 + i] + 32
                                           : dig[7 + i]);
                a->sha[64] = 0;
            }
            return true;
        }
        p = next;
    }
    return false;
}

/* True if data is a Windows program for this build's processor. */
static bool is_our_exe(const unsigned char *d, size_t len)
{
    if (len < 0x200 || d[0] != 'M' || d[1] != 'Z')
        return false;
    unsigned long pe = (unsigned long)d[0x3c] | (unsigned long)d[0x3d] << 8 |
                       (unsigned long)d[0x3e] << 16 | (unsigned long)d[0x3f] << 24;
    if (pe + 6 > len || memcmp(d + pe, "PE\0\0", 4) != 0)
        return false;
    unsigned machine = (unsigned)d[pe + 4] | (unsigned)d[pe + 5] << 8;
#if defined(_WIN64)
    return machine == 0x8664;
#else
    return machine == 0x14c;
#endif
}

static bool check_download(const asset *a, const unsigned char *d, size_t len, char *err,
                           size_t errsize)
{
    if (a->size && a->size != len) {
        snprintf(err, errsize, TR("The download was incomplete (%zu of %lu bytes)."), len, a->size);
        return false;
    }
    if (a->sha[0]) {
        uint8_t h[WT_SHA256_LEN];
        char hex[65];
        wt_sha256(d, len, h);
        for (int i = 0; i < WT_SHA256_LEN; i++)
            snprintf(hex + i * 2, 3, "%02x", h[i]);
        if (strcmp(hex, a->sha) != 0) {
            snprintf(err, errsize, "%s", TR("The download didn't match its checksum, so it wasn't used."));
            return false;
        }
    }
    if (!is_our_exe(d, len)) {
        snprintf(err, errsize, TR("The download isn't a %s Windows program, so it wasn't used."), ARCH);
        return false;
    }
    return true;
}

/* The folder the running Bookr.exe is in, with a trailing backslash. */
static bool exe_folder(wchar_t *out, size_t n)
{
    DWORD got = GetModuleFileNameW(NULL, out, (DWORD)n);
    if (got == 0 || got >= n)
        return false;
    wchar_t *slash = wcsrchr(out, L'\\');
    if (!slash)
        return false;
    slash[1] = 0;
    return true;
}

static void path_in(wchar_t *out, size_t n, const wchar_t *dir, const wchar_t *name,
                    const wchar_t *ext)
{
    _snwprintf(out, n, L"%ls%ls%ls", dir, name, ext);
    out[n - 1] = 0;
}

/* Puts data in place of dir\name, keeping the old file as name.old. */
static bool install_file(const wchar_t *dir, const wchar_t *name, const void *data, size_t len,
                         char *err, size_t errsize)
{
    wchar_t target[MAX_PATH], fresh[MAX_PATH], old[MAX_PATH];
    path_in(target, MAX_PATH, dir, name, L"");
    path_in(fresh, MAX_PATH, dir, name, L".new");
    path_in(old, MAX_PATH, dir, name, L".old");

    HANDLE f = CreateFileW(fresh, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                           NULL);
    if (f == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        snprintf(err, errsize,
                 e == ERROR_ACCESS_DENIED
                     ? TR("Bookr's program folder can't be written to, so the update couldn't be "
                       "installed. Move Bookr to a folder you can change (not Program Files), or "
                       "install the new version by hand.")
                     : TR("The new program file couldn't be saved (error %lu)."),
                 (unsigned long)e);
        return false;
    }
    DWORD wrote = 0;
    bool ok = WriteFile(f, data, (DWORD)len, &wrote, NULL) && wrote == len && FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok) {
        DeleteFileW(fresh);
        snprintf(err, errsize, "%s", TR("The new program file couldn't be saved. Is the disk full?"));
        return false;
    }
    DeleteFileW(old); /* left from an earlier update */
    bool had = GetFileAttributesW(target) != INVALID_FILE_ATTRIBUTES;
    if (had && !MoveFileExW(target, old, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(fresh);
        snprintf(err, errsize, TR("The old program file couldn't be moved aside (error %lu)."),
                 (unsigned long)GetLastError());
        return false;
    }
    if (!MoveFileExW(fresh, target, 0)) {
        DWORD e = GetLastError();
        if (had)
            MoveFileExW(old, target, 0); /* put the old one back */
        DeleteFileW(fresh);
        snprintf(err, errsize, TR("The new program file couldn't be put in place (error %lu)."),
                 (unsigned long)e);
        return false;
    }
    return true;
}

/* ------------------------------------------------------------ the check */

typedef struct {
    HWND notify;
    bool loud;
} job;

static int run_check(char *msg, size_t msgsize, char *newver, size_t vsize)
{
    int result = UPDATE_FAILED;
    char *json = NULL, *exe = NULL, *cli = NULL;
    size_t jlen = 0, elen = 0, clen = 0;
    msg[0] = 0;

    HINTERNET net = InternetOpenW(L"Bookr-updater", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!net) {
        inet_err(TR("Checking for updates failed"), msg, msgsize);
        return UPDATE_FAILED;
    }
    DWORD timeout = 20000;
    InternetSetOptionW(net, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof timeout);
    InternetSetOptionW(net, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof timeout);
#ifndef INTERNET_OPTION_SECURE_PROTOCOLS
#  define INTERNET_OPTION_SECURE_PROTOCOLS 151
#endif
    /* GitHub needs TLS 1.2, which Windows 7 leaves off unless asked. Windows 7 also
     * refuses the whole request if it names TLS 1.3, so fall back to 1.2 alone. */
    DWORD protos = 0x00000800 | 0x00002000; /* TLS 1.2 and 1.3 */
    if (!InternetSetOptionW(net, INTERNET_OPTION_SECURE_PROTOCOLS, &protos, sizeof protos)) {
        protos = 0x00000800;
        InternetSetOptionW(net, INTERNET_OPTION_SECURE_PROTOCOLS, &protos, sizeof protos);
    }

    if (!http_get(net, BOOKR_UPDATE_API, MAX_JSON, &json, &jlen, msg, msgsize, false))
        goto done;
    const char *end = json + jlen;
    char tag[40];
    if (!json_string(json_value(json, end, "tag_name"), end, tag, sizeof tag)) {
        snprintf(msg, msgsize, "%s", TR("GitHub's answer didn't name a version."));
        goto done;
    }
    const char *ver = (tag[0] == 'v' || tag[0] == 'V') ? tag + 1 : tag;
    snprintf(newver, vsize, "%s", ver);
    if (version_cmp(ver, WT_GUI_VERSION) <= 0) {
        snprintf(msg, msgsize, TR("You have the latest version of Bookr (%s)."), WT_GUI_VERSION);
        result = UPDATE_LATEST;
        goto done;
    }

    snprintf(s_newver, sizeof s_newver, "%s", ver);
    InterlockedExchange(&s_total, 0);
    InterlockedExchange(&s_done, 0);
    InterlockedExchange(&s_phase, UPDATE_PHASE_DOWNLOADING);
    if (s_notify) /* the main window may open the update window to show it */
        PostMessageW(s_notify, WM_BOOKR_UPDATE_FOUND, 0, 0);

    asset a, c;
    if (!find_asset(json, end, "Bookr-windows-" ARCH ".exe", &a)) {
        snprintf(msg, msgsize,
                 TR("Bookr %s is out, but it can't be installed automatically. Download it from "
                 "github.com/windowsxpchan/Bookr/releases."),
                 ver);
        goto done;
    }
    if (!http_get(net, a.url, MAX_EXE, &exe, &elen, msg, msgsize, true) ||
        !check_download(&a, (unsigned char *)exe, elen, msg, msgsize))
        goto done;

    wchar_t dir[MAX_PATH], clipath[MAX_PATH];
    if (!exe_folder(dir, MAX_PATH)) {
        snprintf(msg, msgsize, "%s", TR("Bookr's program folder couldn't be found."));
        goto done;
    }
    /* bookr-cli.exe next to it: fetched first, so both change together */
    path_in(clipath, MAX_PATH, dir, L"bookr-cli.exe", L"");
    bool want_cli = GetFileAttributesW(clipath) != INVALID_FILE_ATTRIBUTES &&
                    find_asset(json, end, "bookr-cli-windows-" ARCH ".exe", &c);
    if (want_cli && (!http_get(net, c.url, MAX_EXE, &cli, &clen, msg, msgsize, false) ||
                     !check_download(&c, (unsigned char *)cli, clen, msg, msgsize)))
        goto done;

    InterlockedExchange(&s_phase, UPDATE_PHASE_INSTALLING);
    if (!install_file(dir, L"Bookr.exe", exe, elen, msg, msgsize))
        goto done;
    if (want_cli && !install_file(dir, L"bookr-cli.exe", cli, clen, msg, msgsize))
        goto done; /* Bookr.exe is in; say why the command line wasn't */
    snprintf(msg, msgsize, TR("Bookr %s has been installed."), ver);
    result = UPDATE_INSTALLED;
done:
    free(json);
    free(exe);
    free(cli);
    InternetCloseHandle(net);
    return result;
}

static DWORD WINAPI check_thread(void *arg)
{
    job j = *(job *)arg;
    free(arg);
    char msg[sizeof s_message], ver[32] = "";
    int r = run_check(msg, sizeof msg, ver, sizeof ver);
    memcpy(s_message, msg, sizeof s_message);
    if (r == UPDATE_INSTALLED)
        snprintf(s_installed, sizeof s_installed, "%s", ver);
    InterlockedExchange(&s_phase, UPDATE_PHASE_IDLE);
    InterlockedExchange(&s_busy, 0);
    HWND to = s_notify ? s_notify : j.notify;
    PostMessageW(to, WM_BOOKR_UPDATE, (WPARAM)r, (LPARAM)j.loud);
    return 0;
}

void update_cleanup(void)
{
    DWORD got = GetModuleFileNameW(NULL, s_exe, MAX_PATH);
    if (got == 0 || got >= MAX_PATH)
        s_exe[0] = 0;
    wchar_t dir[MAX_PATH], p[MAX_PATH];
    if (!exe_folder(dir, MAX_PATH))
        return;
    static const wchar_t *const names[] = {L"Bookr.exe", L"bookr-cli.exe"};
    for (size_t i = 0; i < 2; i++) {
        path_in(p, MAX_PATH, dir, names[i], L".old");
        DeleteFileW(p);
        path_in(p, MAX_PATH, dir, names[i], L".new");
        DeleteFileW(p);
    }
}

bool update_start(HWND notify, bool loud)
{
    if (s_installed[0]) { /* already done this session */
        PostMessageW(notify, WM_BOOKR_UPDATE, UPDATE_INSTALLED, (LPARAM)loud);
        return true;
    }
    if (InterlockedCompareExchange(&s_busy, 1, 0) != 0)
        return false;
    InterlockedExchange(&s_phase, UPDATE_PHASE_CHECKING);
    s_newver[0] = 0;
    if (!s_notify)
        s_notify = notify;
    job *j = malloc(sizeof *j);
    HANDLE t = NULL;
    if (j) {
        j->notify = notify;
        j->loud = loud;
        t = CreateThread(NULL, 0, check_thread, j, 0, NULL);
    }
    if (!t) {
        free(j);
        InterlockedExchange(&s_busy, 0);
        InterlockedExchange(&s_phase, UPDATE_PHASE_IDLE);
        return false;
    }
    CloseHandle(t);
    return true;
}

void update_relaunch(void)
{
    wchar_t exe[MAX_PATH];
    if (!s_exe[0])
        return;
    wcscpy(exe, s_exe);
    size_t n = wcslen(exe);
    if (n > 4 && _wcsicmp(exe + n - 4, L".old") == 0)
        exe[n - 4] = 0; /* the running file was moved aside: start the new one */
    /* the same command line, so the same data folder opens */
    wchar_t *cmd = _wcsdup(GetCommandLineW());
    STARTUPINFOW si;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    PROCESS_INFORMATION pi;
    if (cmd && CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    free(cmd);
}

/* ------------------------------------------------- progress and changelog */

int update_progress(long *done, long *total, char *ver, size_t vsize)
{
    *done = s_done;
    *total = s_total;
    snprintf(ver, vsize, "%s", s_newver);
    return (int)s_phase;
}

void update_set_notify(HWND notify)
{
    s_notify = notify;
}

/* Appends the code point u to b as UTF-8. */
static void put_cp(wt_buf *b, unsigned long u)
{
    char c[4];
    size_t n;
    if (u < 0x80) {
        c[0] = (char)u;
        n = 1;
    } else if (u < 0x800) {
        c[0] = (char)(0xC0 | (u >> 6));
        c[1] = (char)(0x80 | (u & 0x3F));
        n = 2;
    } else if (u < 0x10000) {
        c[0] = (char)(0xE0 | (u >> 12));
        c[1] = (char)(0x80 | ((u >> 6) & 0x3F));
        c[2] = (char)(0x80 | (u & 0x3F));
        n = 3;
    } else {
        c[0] = (char)(0xF0 | (u >> 18));
        c[1] = (char)(0x80 | ((u >> 12) & 0x3F));
        c[2] = (char)(0x80 | ((u >> 6) & 0x3F));
        c[3] = (char)(0x80 | (u & 0x3F));
        n = 4;
    }
    wt_buf_append(b, c, n);
}

static unsigned long hex4(const char *p)
{
    unsigned long u = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        u = u * 16 + (unsigned long)(c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0');
    }
    return u;
}

/* A JSON string (v at its opening quote) appended to b, all escapes undone. */
static const char *json_text(const char *v, const char *end, wt_buf *b)
{
    if (!v || v >= end || *v != '"')
        return v;
    for (v++; v < end && *v != '"'; v++) {
        if (*v != '\\' || v + 1 >= end) {
            wt_buf_append(b, v, 1);
            continue;
        }
        char c = *++v;
        if (c == 'n')
            wt_buf_puts(b, "\n");
        else if (c == 't')
            wt_buf_puts(b, "  ");
        else if (c == 'r' || c == 'b' || c == 'f')
            ;
        else if (c == 'u' && v + 4 < end) {
            unsigned long u = hex4(v + 1);
            v += 4;
            if (u >= 0xD800 && u < 0xDC00 && v + 6 < end && v[1] == '\\' && v[2] == 'u') {
                unsigned long lo = hex4(v + 3);
                u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                v += 6;
            }
            put_cp(b, u);
        } else
            wt_buf_append(b, &c, 1);
    }
    return v;
}

/* One release's notes as plain text: Markdown marks taken out, list items
 * as bullets, Windows line breaks. */
static void put_notes(wt_buf *out, const char *md)
{
    const char *line = md;
    while (*line) {
        size_t n = strcspn(line, "\n");
        const char *s = line, *e = line + n;
        while (s < e && (*s == ' ' || *s == '#'))
            s++;
        if (e > s && e[-1] == '\r')
            e--;
        size_t indent = 0;
        while (line + indent < s && line[indent] == ' ')
            indent++;
        if (s + 1 < e && (*s == '-' || *s == '*') && s[1] == ' ') {
            for (size_t i = 0; i < indent; i++)
                wt_buf_puts(out, " ");
            wt_buf_puts(out, "  \xE2\x80\xA2 "); /* a bullet */
            s += 2;
        }
        for (; s < e; s++) {
            if (*s == '*' || *s == '`')
                continue;
            wt_buf_append(out, s, 1);
        }
        wt_buf_puts(out, "\r\n");
        line += n + (line[n] == '\n');
    }
}

static DWORD WINAPI changelog_thread(void *arg)
{
    HWND to = (HWND)arg;
    wt_buf out = {0};
    char err[400] = "";
    char *json = NULL;
    size_t jlen = 0;
    char url[300];
    /* the list of releases sits next to the latest one in GitHub's API */
    snprintf(url, sizeof url, "%s", BOOKR_UPDATE_API);
    char *tail = strstr(url, "/latest");
    if (tail)
        snprintf(tail, sizeof url - (size_t)(tail - url), "?per_page=10");
    HINTERNET net = InternetOpenW(L"Bookr-updater", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (net) {
        DWORD timeout = 20000, protos = 0x00000800 | 0x00002000;
        InternetSetOptionW(net, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof timeout);
        InternetSetOptionW(net, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof timeout);
        if (!InternetSetOptionW(net, INTERNET_OPTION_SECURE_PROTOCOLS, &protos, sizeof protos)) {
            protos = 0x00000800;
            InternetSetOptionW(net, INTERNET_OPTION_SECURE_PROTOCOLS, &protos, sizeof protos);
        }
    }
    if (!net)
        inet_err(TR("Loading the changes failed"), err, sizeof err);
    else if (http_get(net, url, MAX_JSON, &json, &jlen, err, sizeof err, false)) {
        const char *end = json + jlen;
        const char *p = json_value(json, end, "tag_name");
        int shown = 0;
        while (p && shown < 10) {
            char tag[40] = "", date[40] = "";
            json_string(p, end, tag, sizeof tag);
            const char *next = json_value(p + 1, end, "tag_name");
            const char *stop = next ? next : end;
            const char *d = json_value(p, stop, "published_at");
            if (d)
                json_string(d, stop, date, sizeof date);
            date[strcspn(date, "T")] = 0; /* 2026-12-18T09:00:00Z -> 2026-12-18 */
            const char *ver = (tag[0] == 'v' || tag[0] == 'V') ? tag + 1 : tag;
            char head[120];
            snprintf(head, sizeof head, TR("Bookr %s  (%s)"), ver, date);
            wt_buf_puts(&out, head);
            wt_buf_puts(&out, "\r\n\r\n");
            const char *b = json_value(p, stop, "body");
            wt_buf md = {0};
            if (b && *b == '"')
                json_text(b, stop, &md);
            if (md.data && md.len) {
                wt_buf_append(&md, "", 1);
                put_notes(&out, md.data);
            } else {
                wt_buf_puts(&out, TR("(no notes for this version)"));
                wt_buf_puts(&out, "\r\n");
            }
            wt_buf_free(&md);
            wt_buf_puts(&out, "\r\n");
            shown++;
            p = next;
        }
        if (!shown)
            snprintf(err, sizeof err, "%s", TR("GitHub's answer listed no versions."));
    }
    free(json);
    if (net)
        InternetCloseHandle(net);
    char *text;
    if (err[0] || !out.data) {
        text = _strdup(err[0] ? err : TR("Loading the changes failed."));
    } else {
        wt_buf_append(&out, "", 1);
        text = out.data;
        out.data = NULL;
    }
    wt_buf_free(&out);
    if (!text || !PostMessageW(to, WM_BOOKR_CHANGELOG, 0, (LPARAM)text))
        free(text);
    return 0;
}

void update_changelog_start(HWND notify)
{
    HANDLE t = CreateThread(NULL, 0, changelog_thread, notify, 0, NULL);
    if (t)
        CloseHandle(t);
    else
        PostMessageW(notify, WM_BOOKR_CHANGELOG, 0, (LPARAM)_strdup(TR("Loading the changes failed.")));
}
