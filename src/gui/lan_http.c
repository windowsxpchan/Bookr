/* Bookr - the network ticket view's HTTP server: a background thread in
 * Bookr.exe, one request at a time, each on its own connection. */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>

#include "lan.h"
#include "sha256.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define MAX_HEAD 32768
#define MAX_BODY (256 * 1024)

/* ------------------------------------------------------------ sessions */

typedef struct {
    char token[65];
    ULONGLONG last;
} session;

static session g_sessions[64];
#define SESSION_IDLE_MS (12ull * 60 * 60 * 1000) /* a working day */

static session *find_session(const char *token)
{
    if (!token[0])
        return NULL;
    ULONGLONG now = GetTickCount64();
    for (size_t i = 0; i < WT_ARRAY_LEN(g_sessions); i++) {
        session *s = &g_sessions[i];
        if (s->token[0] && now - s->last > SESSION_IDLE_MS)
            s->token[0] = '\0';
        if (s->token[0] && strcmp(s->token, token) == 0) {
            s->last = now;
            return s;
        }
    }
    return NULL;
}

bool lan_logged_on(const lan_req *r)
{
    return find_session(r->session) != NULL;
}

void lan_log_on(lan_req *r)
{
    unsigned char rnd[32];
    if (BCryptGenRandom(NULL, rnd, sizeof rnd, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        return;
    session *slot = &g_sessions[0];
    for (size_t i = 0; i < WT_ARRAY_LEN(g_sessions); i++) {
        if (!g_sessions[i].token[0]) {
            slot = &g_sessions[i];
            break;
        }
        if (g_sessions[i].last < slot->last)
            slot = &g_sessions[i];
    }
    for (size_t i = 0; i < sizeof rnd; i++)
        snprintf(slot->token + i * 2, 3, "%02x", rnd[i]);
    slot->last = GetTickCount64();
    WT_SET(r->session, slot->token);
    char h[160];
    snprintf(h, sizeof h, "Set-Cookie: bookr=%s; Path=/; HttpOnly; SameSite=Strict\r\n",
             slot->token);
    wt_buf_puts(&r->head, h);
}

void lan_log_off(lan_req *r)
{
    session *s = find_session(r->session);
    if (s)
        s->token[0] = '\0';
    r->session[0] = '\0';
}

/* ----------------------------------------------------- wrong passwords */

typedef struct {
    char peer[46];
    int wrong;
    ULONGLONG last;
    uint8_t last_pw[WT_SHA256_LEN]; /* a phone retrying one old password isn't guessing */
} guesser;

static guesser g_guessers[64];

static guesser *find_guesser(const char *peer)
{
    ULONGLONG now = GetTickCount64();
    for (size_t i = 0; i < WT_ARRAY_LEN(g_guessers); i++) {
        guesser *g = &g_guessers[i];
        if (g->wrong && now - g->last > LAN_WAIT_MIN * 60000ull)
            memset(g, 0, sizeof *g);
        if (g->wrong && strcmp(g->peer, peer) == 0)
            return g;
    }
    return NULL;
}

bool lan_locked(const lan_req *r)
{
    const guesser *g = find_guesser(r->peer);
    return g && g->wrong >= LAN_TRIES;
}

void lan_wrong_password(const lan_req *r, const char *pw)
{
    uint8_t h[WT_SHA256_LEN];
    wt_sha256(pw, strlen(pw), h);
    guesser *g = find_guesser(r->peer);
    if (g && memcmp(g->last_pw, h, sizeof h) == 0)
        return;
    if (!g) {
        g = &g_guessers[0]; /* a free place, or else the oldest */
        for (size_t i = 0; i < WT_ARRAY_LEN(g_guessers) && g->wrong; i++)
            if (!g_guessers[i].wrong || g_guessers[i].last < g->last)
                g = &g_guessers[i];
        memset(g, 0, sizeof *g);
        WT_SET(g->peer, r->peer);
    }
    g->wrong++;
    g->last = GetTickCount64();
    memcpy(g->last_pw, h, sizeof h);
}

/* ------------------------------------------------------------ requests */

const char *P(const lan_req *r, const char *name)
{
    for (size_t i = r->nparams; i-- > 0;) /* the last one wins */
        if (strcmp(r->params[i].key, name) == 0)
            return r->params[i].val;
    return NULL;
}

const char *PV(const lan_req *r, const char *name, const char *dflt)
{
    const char *v = P(r, name);
    return v ? v : dflt;
}

void out(lan_req *r, const char *fmt, ...)
{
    char small[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(small, sizeof small, fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    if ((size_t)n < sizeof small) {
        wt_buf_append(&r->body, small, (size_t)n);
        return;
    }
    char *big = malloc((size_t)n + 1);
    if (!big)
        return;
    va_start(ap, fmt);
    vsnprintf(big, (size_t)n + 1, fmt, ap);
    va_end(ap);
    wt_buf_append(&r->body, big, (size_t)n);
    free(big);
}

void outs(lan_req *r, const char *s)
{
    wt_buf_puts(&r->body, s);
}

#define RING 64
#define RING_SIZE 8192
static char g_ring[RING][RING_SIZE];
static unsigned g_next;

static char *ring(void)
{
    return g_ring[g_next++ % RING];
}

const char *E(const char *s)
{
    char *o = ring();
    size_t w = 0;
    for (; s && *s && w + 8 < RING_SIZE; s++) {
        const char *rep = NULL;
        switch (*s) {
        case '&': rep = "&amp;"; break;
        case '<': rep = "&lt;"; break;
        case '>': rep = "&gt;"; break;
        case '"': rep = "&quot;"; break;
        case '\'': rep = "&#39;"; break;
        default: break;
        }
        if (rep) {
            size_t n = strlen(rep);
            memcpy(o + w, rep, n);
            w += n;
        } else {
            o[w++] = *s;
        }
    }
    o[w] = '\0';
    return o;
}

const char *U(const char *s)
{
    char *o = ring();
    size_t w = 0;
    for (; s && *s && w + 4 < RING_SIZE; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            o[w++] = (char)c;
        } else {
            snprintf(o + w, 4, "%%%02X", c);
            w += 3;
        }
    }
    o[w] = '\0';
    return o;
}

const char *F(const char *fmt, ...)
{
    char *o = ring();
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(o, RING_SIZE, fmt, ap);
    va_end(ap);
    return o;
}

void redirect(lan_req *r, const char *fmt, ...)
{
    char loc[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(loc, sizeof loc, fmt, ap);
    va_end(ap);
    r->status = 303;
    r->body.len = 0;
    wt_buf_puts(&r->head, "Location: ");
    wt_buf_puts(&r->head, loc);
    wt_buf_puts(&r->head, "\r\n");
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/* Decode a URL-encoded string in place. */
static void url_decode(char *s)
{
    char *w = s;
    for (const char *p = s; *p; p++) {
        if (*p == '+') {
            *w++ = ' ';
        } else if (*p == '%' && hexval(p[1]) >= 0 && hexval(p[2]) >= 0) {
            char c = (char)(hexval(p[1]) * 16 + hexval(p[2]));
            *w++ = c ? c : ' ';
            p += 2;
        } else {
            *w++ = *p;
        }
    }
    *w = '\0';
}

static void add_params(lan_req *r, char *s)
{
    while (s && *s) {
        char *amp = strchr(s, '&');
        if (amp)
            *amp = '\0';
        char *eq = strchr(s, '=');
        if (eq)
            *eq = '\0';
        url_decode(s);
        if (eq)
            url_decode(eq + 1);
        if (*s) {
            lan_kv *n = realloc(r->params, (r->nparams + 1) * sizeof *n);
            if (!n)
                return;
            r->params = n;
            n[r->nparams].key = _strdup(s);
            n[r->nparams].val = _strdup(eq ? eq + 1 : "");
            if (n[r->nparams].key && n[r->nparams].val)
                r->nparams++;
        }
        s = amp ? amp + 1 : NULL;
    }
}

/* The value of header name in head, or NULL. */
static const char *header(const char *head, const char *name, char *buf, size_t size)
{
    size_t n = strlen(name);
    for (const char *p = head; p && *p;) {
        const char *eol = strstr(p, "\r\n");
        if (!eol)
            break;
        if ((size_t)(eol - p) > n && _strnicmp(p, name, n) == 0 && p[n] == ':') {
            const char *v = p + n + 1;
            while (*v == ' ' || *v == '\t')
                v++;
            size_t len = (size_t)(eol - v);
            if (len >= size)
                len = size - 1;
            memcpy(buf, v, len);
            buf[len] = '\0';
            return buf;
        }
        p = eol + 2;
    }
    return NULL;
}

/* The host part of an Origin or Referer value, e.g. "192.168.1.20:8080". */
static void url_host(const char *url, char *outb, size_t size)
{
    const char *p = strstr(url, "://");
    p = p ? p + 3 : url;
    size_t n = strcspn(p, "/?#");
    if (n >= size)
        n = size - 1;
    memcpy(outb, p, n);
    outb[n] = '\0';
}

static const char *reason(int status)
{
    switch (status) {
    case 200: return "OK";
    case 303: return "See Other";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 413: return "Payload Too Large";
    case 500: return "Internal Server Error";
    case 503: return "Service Unavailable";
    default: return "OK";
    }
}

static bool send_all(SOCKET s, const char *p, size_t n)
{
    while (n) {
        int chunk = n > 65536 ? 65536 : (int)n;
        int k = send(s, p, chunk, 0);
        if (k <= 0)
            return false;
        p += k;
        n -= (size_t)k;
    }
    return true;
}

static void free_req(lan_req *r)
{
    for (size_t i = 0; i < r->nparams; i++) {
        free(r->params[i].key);
        free(r->params[i].val);
    }
    free(r->params);
    wt_buf_free(&r->head);
    wt_buf_free(&r->body);
}

static char g_dir[MAX_PATH * 3];

static void handle(SOCKET s)
{
    DWORD tmo = 8000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tmo, sizeof tmo);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tmo, sizeof tmo);

    char *buf = malloc(MAX_HEAD + 1);
    if (!buf)
        return;
    size_t got = 0;
    char *end = NULL;
    while (got < MAX_HEAD) {
        int k = recv(s, buf + got, (int)(MAX_HEAD - got), 0);
        if (k <= 0)
            break;
        got += (size_t)k;
        buf[got] = '\0';
        if ((end = strstr(buf, "\r\n\r\n")) != NULL)
            break;
    }
    if (!end) {
        free(buf);
        return;
    }
    end[2] = '\0'; /* keep the last header's CRLF */
    char *rest = end + 4;
    size_t have = got - (size_t)(rest - buf);

    lan_req r = {0};
    r.dir = g_dir;
    r.status = 200;
    r.ctype = "text/html; charset=utf-8";
    struct sockaddr_in from_addr;
    int from_len = sizeof from_addr;
    if (getpeername(s, (struct sockaddr *)&from_addr, &from_len) == 0) {
        const unsigned char *b = (const unsigned char *)&from_addr.sin_addr;
        snprintf(r.peer, sizeof r.peer, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    }

    char target[2048] = "";
    if (sscanf(buf, "%7s %2047s", r.method, target) != 2) {
        free(buf);
        return;
    }
    r.post = strcmp(r.method, "POST") == 0;
    char *q = strchr(target, '?');
    if (q)
        *q++ = '\0';
    url_decode(target);
    WT_SET(r.path, target);
    size_t plen = strlen(r.path);
    if (plen > 1 && r.path[plen - 1] == '/')
        r.path[plen - 1] = '\0';
    if (q)
        add_params(&r, q);

    char hv[2048];
    const char *head = strstr(buf, "\r\n");
    head = head ? head + 2 : "";
    if (header(head, "host", hv, sizeof hv))
        WT_SET(r.host, hv);
    if (header(head, "cookie", hv, sizeof hv)) {
        char *ctx = NULL;
        for (char *c = strtok_s(hv, ";", &ctx); c; c = strtok_s(NULL, ";", &ctx)) {
            while (*c == ' ')
                c++;
            if (strncmp(c, "bookr=", 6) == 0) {
                WT_SET(r.session, c + 6);
            } else if (strncmp(c, "who=", 4) == 0) {
                char w[200];
                WT_SET(w, c + 4);
                url_decode(w);
                WT_SET(r.who, w);
            }
        }
    }

    bool ok = true;
    if (r.post) {
        /* a form posted from another site is refused */
        char from[256] = "";
        if (header(head, "origin", hv, sizeof hv) && strcmp(hv, "null") != 0)
            url_host(hv, from, sizeof from);
        else if (header(head, "referer", hv, sizeof hv))
            url_host(hv, from, sizeof from);
        if (!from[0] || _stricmp(from, r.host) != 0) {
            lan_error_page(&r, 403, "That form came from another web page, so it was refused. "
                                    "Open Bookr's own page and try again.");
            ok = false;
        }
        size_t len = 0;
        if (ok && header(head, "content-length", hv, sizeof hv))
            len = (size_t)strtoull(hv, NULL, 10);
        if (ok && len > MAX_BODY) {
            lan_error_page(&r, 413, "That was too much to send.");
            ok = false;
        }
        if (ok) {
            char *body = malloc(len + 1);
            if (body) {
                size_t n = have < len ? have : len;
                memcpy(body, rest, n);
                while (n < len) {
                    int k = recv(s, body + n, (int)(len - n > 65536 ? 65536 : len - n), 0);
                    if (k <= 0)
                        break;
                    n += (size_t)k;
                }
                body[n] = '\0';
                add_params(&r, body);
                free(body);
            }
        }
    }
    free(buf);

    if (ok)
        lan_dispatch(&r);

    char top[512];
    int n = snprintf(top, sizeof top,
                     "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
                     "Connection: close\r\nX-Frame-Options: DENY\r\n"
                     "X-Content-Type-Options: nosniff\r\nReferrer-Policy: same-origin\r\n",
                     r.status, reason(r.status), r.ctype, r.body.len);
    bool cached = r.head.data && strstr(r.head.data, "Cache-Control");
    if (send_all(s, top, (size_t)n) &&
        (cached || send_all(s, "Cache-Control: no-store\r\n", 25)) &&
        (!r.head.len || send_all(s, r.head.data, r.head.len)) && send_all(s, "\r\n", 2))
        send_all(s, r.body.data ? r.body.data : "", r.body.len);
    shutdown(s, SD_SEND);
    free_req(&r);
}

/* -------------------------------------------------------------- server */

static SOCKET g_ls = INVALID_SOCKET;
static HANDLE g_thread;
static volatile LONG g_stopping;
static int g_port;
static bool g_wsa;

static DWORD WINAPI serve(LPVOID arg)
{
    SOCKET ls = (SOCKET)(uintptr_t)arg;
    while (!g_stopping) {
        SOCKET c = accept(ls, NULL, NULL);
        if (c == INVALID_SOCKET) {
            if (g_stopping)
                break;
            Sleep(50);
            continue;
        }
        handle(c);
        closesocket(c);
    }
    return 0;
}

/* ------------------------------------------------------------ discovery */

/* The Android app finds Bookr by broadcasting "BOOKR?" to this UDP port on
 * the shop's network; Bookr answers "BOOKR <port>" so it can connect. */
#define DISCOVERY_PORT 48270

static SOCKET g_us = INVALID_SOCKET;
static HANDLE g_uthread;

static DWORD WINAPI discover(LPVOID arg)
{
    SOCKET us = (SOCKET)(uintptr_t)arg;
    char buf[64];
    while (!g_stopping) {
        struct sockaddr_in from;
        int flen = sizeof from;
        int n = recvfrom(us, buf, (int)sizeof buf - 1, 0, (struct sockaddr *)&from, &flen);
        if (n < 0) {
            if (g_stopping)
                break;
            Sleep(50);
            continue;
        }
        buf[n] = '\0';
        if (strncmp(buf, "BOOKR?", 6) != 0)
            continue;
        char reply[32];
        int len = snprintf(reply, sizeof reply, "BOOKR %d", g_port);
        sendto(us, reply, len, 0, (struct sockaddr *)&from, flen);
    }
    return 0;
}

static void discovery_start(void)
{
    SOCKET us = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (us == INVALID_SOCKET)
        return;
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(DISCOVERY_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(us, (struct sockaddr *)&addr, sizeof addr) != 0) {
        closesocket(us); /* another copy of Bookr answers; the app still works by address */
        return;
    }
    g_us = us;
    g_uthread = CreateThread(NULL, 0, discover, (LPVOID)(uintptr_t)us, 0, NULL);
    if (!g_uthread) {
        closesocket(us);
        g_us = INVALID_SOCKET;
    }
}

static void discovery_stop(void)
{
    if (!g_uthread)
        return;
    closesocket(g_us); /* recvfrom() returns */
    WaitForSingleObject(g_uthread, 5000);
    CloseHandle(g_uthread);
    g_uthread = NULL;
    g_us = INVALID_SOCKET;
}

void lan_stop(void)
{
    if (!g_thread)
        return;
    InterlockedExchange(&g_stopping, 1);
    discovery_stop();
    closesocket(g_ls); /* accept() returns */
    WaitForSingleObject(g_thread, 20000);
    CloseHandle(g_thread);
    g_thread = NULL;
    g_ls = INVALID_SOCKET;
    g_port = 0;
}

bool lan_running(int *port)
{
    if (port)
        *port = g_port;
    return g_thread != NULL;
}

bool lan_apply(bool on, const char *dir, int port, char *err, size_t errsize)
{
    if (err && errsize)
        err[0] = '\0';
    if (g_thread && on && port == g_port && strcmp(dir, g_dir) == 0)
        return true; /* already serving it */
    lan_stop();
    if (!on)
        return true;
    if (!g_wsa) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            snprintf(err, errsize, "Networking is not available on this PC.");
            return false;
        }
        g_wsa = true;
    }
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    BOOL excl = TRUE;
    if (ls != INVALID_SOCKET)
        setsockopt(ls, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&excl, sizeof excl);
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((u_short)port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (ls == INVALID_SOCKET || bind(ls, (struct sockaddr *)&addr, sizeof addr) != 0 ||
        listen(ls, SOMAXCONN) != 0) {
        if (ls != INVALID_SOCKET)
            closesocket(ls);
        snprintf(err, errsize,
                 "Port %d can't be used: another program (or another copy of Bookr) on this "
                 "PC is already using it. Choose another port number, such as 8081.",
                 port);
        return false;
    }
    WT_SET(g_dir, dir);
    InterlockedExchange(&g_stopping, 0);
    g_ls = ls;
    g_port = port;
    g_thread = CreateThread(NULL, 0, serve, (LPVOID)(uintptr_t)ls, 0, NULL);
    if (!g_thread) {
        closesocket(ls);
        g_ls = INVALID_SOCKET;
        g_port = 0;
        snprintf(err, errsize, "The network ticket view couldn't be started.");
        return false;
    }
    discovery_start();
    return true;
}

void lan_addresses(int port, char *outb, size_t size)
{
    outb[0] = '\0';
    char host[256];
    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_family = AF_INET;
    if (!g_wsa || gethostname(host, sizeof host) != 0 || getaddrinfo(host, NULL, &hints, &res) != 0)
        return;
    size_t w = 0;
    for (struct addrinfo *a = res; a; a = a->ai_next) {
        char ip[64];
        const struct sockaddr_in *sin = (const struct sockaddr_in *)a->ai_addr;
        if (!inet_ntop(AF_INET, (void *)&sin->sin_addr, ip, sizeof ip) ||
            strncmp(ip, "127.", 4) == 0 || strncmp(ip, "169.254.", 8) == 0)
            continue;
        int k = snprintf(outb + w, size - w, "%shttp://%s:%d/", w ? "\r\n" : "", ip, port);
        if (k < 0 || (size_t)k >= size - w)
            break;
        w += (size_t)k;
    }
    freeaddrinfo(res);
}

uint64_t lan_stamp(const char *dir)
{
    wchar_t wdir[MAX_PATH * 2];
    if (!MultiByteToWideChar(CP_UTF8, 0, dir, -1, wdir, MAX_PATH * 2 - 8))
        return 0;
    wcscat(wdir, L"\\*.tsv");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(wdir, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    uint64_t stamp = 1469598103934665603ull; /* FNV-1a over names, times and sizes */
    do {
        uint64_t parts[3] = {
            ((uint64_t)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime,
            ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow, 0};
        for (const wchar_t *c = fd.cFileName; *c; c++)
            parts[2] = parts[2] * 31 + *c;
        const unsigned char *p = (const unsigned char *)parts;
        for (size_t i = 0; i < sizeof parts; i++) {
            stamp ^= p[i];
            stamp *= 1099511628211ull;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return stamp;
}
