/* Bookr web - the HTTP server: one request at a time, each on its own
 * connection. Listens on this PC only, or on the shop's network with --lan. */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>

#include "web.h"

#include "fsutil.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define MAX_HEAD 32768
#define MAX_BODY (4 * 1024 * 1024)

/* ------------------------------------------------------------ sessions */

typedef struct {
    char token[65];
    ULONGLONG last;
} session;

static session g_sessions[64];
#define SESSION_IDLE_MS (8ull * 60 * 60 * 1000) /* a working day */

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

bool web_logged_on(const web_req *r)
{
    return find_session(r->session) != NULL;
}

void web_log_on(web_req *r)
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
    out(r, "%s", ""); /* keep the body valid */
    char h[160];
    snprintf(h, sizeof h, "Set-Cookie: bookr=%s; Path=/; HttpOnly; SameSite=Strict\r\n",
             slot->token);
    wt_buf_puts(&r->head, h);
}

void web_log_off(web_req *r)
{
    session *s = find_session(r->session);
    if (s)
        s->token[0] = '\0';
    r->session[0] = '\0';
}

/* ------------------------------------------------------------- parsing */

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

static void add_params(web_req *r, char *s)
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
            web_kv *n = realloc(r->params, (r->nparams + 1) * sizeof *n);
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

/* The value of header name (lower case) in head, or NULL. */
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

/* The host part of an Origin or Referer value, e.g. "localhost:8085". */
static void url_host(const char *url, char *out, size_t size)
{
    const char *p = strstr(url, "://");
    p = p ? p + 3 : url;
    size_t n = strcspn(p, "/?#");
    if (n >= size)
        n = size - 1;
    memcpy(out, p, n);
    out[n] = '\0';
}

/* ------------------------------------------------------------- routing */

static void route_style(web_req *r);
static void route_icon(web_req *r);
static void route_logoff(web_req *r);

static const web_route k_routes[] = {
    {"/", route_home},
    {"/style.css", route_style},
    {"/favicon.ico", route_icon},
    {"/logon", route_logon},
    {"/logoff", route_logoff},
    {"/theme", route_theme},
    {"/tickets", route_tickets},
    {"/ticket", route_ticket},
    {"/ticket/new", route_ticket_new},
    {"/slip", route_slip},
    {"/notify", route_notify},
    {"/customers", route_customers},
    {"/customer", route_customer},
    {"/stock", route_stock},
    {"/stock/item", route_stock_item},
    {"/sell", route_sell},
    {"/laybys", route_laybys},
    {"/layby", route_layby},
    {"/quotes", route_quotes},
    {"/quote", route_quote},
    {"/suppliers", route_suppliers},
    {"/supplier", route_supplier},
    {"/orders", route_orders},
    {"/order", route_order},
    {"/accounts", route_accounts},
    {"/holder", route_holder},
    {"/payment", route_payment},
    {"/invoice", route_invoice},
    {"/statement", route_statement},
    {"/contracts", route_contracts},
    {"/contract", route_contract},
    {"/reports", route_reports},
    {"/schedule", route_schedule},
    {"/period", route_period},
    {"/employees", route_employees},
    {"/employee", route_employee},
    {"/holidays", route_holidays},
    {"/clock", route_clock},
    {"/clock/entry", route_clock_entry},
    {"/setup", route_setup},
    {"/passwords", route_passwords},
    {"/email", route_email},
    {"/backup", route_backup},
    {"/import", route_import},
    {"/reset", route_reset},
};

static void route_logoff(web_req *r)
{
    if (r->post)
        web_log_off(r);
    redirect(r, "/");
}

static void route_icon(web_req *r)
{
    HRSRC res = FindResourceW(NULL, MAKEINTRESOURCEW(2), MAKEINTRESOURCEW(10)); /* RCDATA */
    HGLOBAL g = res ? LoadResource(NULL, res) : NULL;
    const void *data = g ? LockResource(g) : NULL;
    if (!data) {
        r->status = 404;
        return;
    }
    r->ctype = "image/x-icon";
    wt_buf_append(&r->body, data, SizeofResource(NULL, res));
    wt_buf_puts(&r->head, "Cache-Control: max-age=86400\r\n");
}

extern const char *const web_css[];
static void route_style(web_req *r)
{
    r->ctype = "text/css; charset=utf-8";
    for (size_t i = 0; web_css[i]; i++)
        outs(r, web_css[i]);
}

static void dispatch(web_req *r)
{
    for (size_t i = 0; i < WT_ARRAY_LEN(k_routes); i++)
        if (strcmp(k_routes[i].path, r->path) == 0) {
            k_routes[i].fn(r);
            return;
        }
    web_error_page(r, 404, "There is no page %s.", r->path);
}

static const char *reason(int status)
{
    switch (status) {
    case 200: return "OK";
    case 303: return "See Other";
    case 400: return "Bad Request";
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

static void free_req(web_req *r)
{
    for (size_t i = 0; i < r->nparams; i++) {
        free(r->params[i].key);
        free(r->params[i].val);
    }
    free(r->params);
    wt_buf_free(&r->head);
    wt_buf_free(&r->body);
}

static const char *g_dir;
static bool g_quiet;

static void handle(SOCKET s)
{
    DWORD tmo = 15000;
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
    *end = '\0';
    char *rest = end + 4;
    size_t have = got - (size_t)(rest - buf);

    web_req r = {0};
    r.dir = g_dir;
    r.status = 200;
    r.ctype = "text/html; charset=utf-8";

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
    char *headcopy = malloc(strlen(head) + 3);
    if (headcopy) {
        strcpy(headcopy, head);
        strcat(headcopy, "\r\n");
    }
    if (headcopy && header(headcopy, "host", hv, sizeof hv))
        WT_SET(r.host, hv);
    if (headcopy && header(headcopy, "cookie", hv, sizeof hv)) {
        for (char *c = strtok(hv, ";"); c; c = strtok(NULL, ";")) {
            while (*c == ' ')
                c++;
            if (strncmp(c, "bookr=", 6) == 0)
                WT_SET(r.session, c + 6);
            else if (strcmp(c, "theme=light") == 0)
                r.light = true;
        }
    }

    bool ok = true;
    if (r.post) {
        /* a form posted from another site is refused */
        char from[256] = "";
        if (headcopy && header(headcopy, "origin", hv, sizeof hv) && strcmp(hv, "null") != 0)
            url_host(hv, from, sizeof from);
        else if (headcopy && header(headcopy, "referer", hv, sizeof hv))
            url_host(hv, from, sizeof from);
        if (!from[0] || _stricmp(from, r.host) != 0) {
            web_error_page(&r, 403, "That form came from another web page, so it was refused. "
                                    "Open Bookr's own page and try again.");
            ok = false;
        }
        size_t len = 0;
        if (ok && headcopy && header(headcopy, "content-length", hv, sizeof hv))
            len = (size_t)strtoull(hv, NULL, 10);
        if (ok && len > MAX_BODY) {
            web_error_page(&r, 413, "That was too much to send.");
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
    free(headcopy);
    free(buf);

    if (ok)
        dispatch(&r);

    if (!g_quiet)
        printf("%s %s -> %d\n", r.method, r.path, r.status);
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

/* ---------------------------------------------------------------- main */

static char *narrow(const wchar_t *w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = n > 0 ? malloc((size_t)n) : NULL;
    if (s)
        WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}

static char *default_dir(void)
{
    const wchar_t *env = _wgetenv(L"BOOKR_DATA");
    if (env && *env)
        return narrow(env);
    wchar_t buf[MAX_PATH * 2];
    DWORD sz = sizeof buf;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Bookr", L"DataFolder", RRF_RT_REG_SZ, NULL,
                     buf, &sz) == ERROR_SUCCESS)
        return narrow(buf);
    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return _strdup("data");
    wchar_t *slash = wcsrchr(exe, L'\\');
    if (slash)
        *slash = 0;
    char *d = narrow(exe);
    char *data = d ? wt_path_join(d, "data") : NULL;
    free(d);
    return data;
}

static void usage(void)
{
    puts("bookr-web " WT_VERSION " - Bookr in a web browser\n\n"
         "usage: bookr-web [--data FOLDER] [--port N] [--lan] [--no-open] [--quiet]\n\n"
         "  --data FOLDER  the data folder (default: the one Bookr.exe used last)\n"
         "  --port N       the port to listen on (default 8085)\n"
         "  --lan          let other computers, tablets and phones on the shop's\n"
         "                 network use it (default: this PC only)\n"
         "  --no-open      don't open the web browser\n"
         "  --quiet        don't list each request");
}

int main(void)
{
    SetConsoleOutputCP(CP_UTF8);
    wt_registry_migrate();
    int argc;
    wchar_t **wargv = CommandLineToArgvW(GetCommandLineW(), &argc);
    char *dir = NULL;
    int port = 8085;
    bool lan = false, open = true;
    for (int i = 1; wargv && i < argc; i++) {
        if (wcscmp(wargv[i], L"--data") == 0 && i + 1 < argc) {
            free(dir);
            dir = narrow(wargv[++i]);
        } else if (wcscmp(wargv[i], L"--port") == 0 && i + 1 < argc) {
            port = _wtoi(wargv[++i]);
        } else if (wcscmp(wargv[i], L"--lan") == 0) {
            lan = true;
        } else if (wcscmp(wargv[i], L"--no-open") == 0) {
            open = false;
        } else if (wcscmp(wargv[i], L"--quiet") == 0) {
            g_quiet = true;
        } else if (wcscmp(wargv[i], L"--version") == 0) {
            puts("bookr-web " WT_VERSION);
            return 0;
        } else {
            usage();
            return wcscmp(wargv[i], L"--help") == 0 ? 0 : 2;
        }
    }
    if (wargv)
        LocalFree(wargv);
    if (port <= 0 || port > 65535) {
        fprintf(stderr, "bookr-web: --port must be 1-65535\n");
        return 2;
    }
    if (!dir)
        dir = default_dir();
    if (!dir) {
        fprintf(stderr, "bookr-web: out of memory\n");
        return 1;
    }
    g_dir = dir;

    wt_db db;
    wt_status st = wt_db_open(&db, dir, false, NULL);
    if (st == WT_ERR_NOT_FOUND || st == WT_ERR_IO) {
        if (wt_db_init_dir(dir) == WT_OK)
            st = wt_db_open(&db, dir, false, NULL);
    }
    if (st != WT_OK) {
        fprintf(stderr, "bookr-web: can't open the data folder %s: %s\n", dir,
                wt_status_str(st));
        return 1;
    }
    wt_db_close(&db);

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "bookr-web: networking is not available\n");
        return 1;
    }
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    BOOL excl = TRUE;
    setsockopt(ls, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&excl, sizeof excl);
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((u_short)port);
    addr.sin_addr.s_addr = htonl(lan ? INADDR_ANY : INADDR_LOOPBACK);
    if (ls == INVALID_SOCKET || bind(ls, (struct sockaddr *)&addr, sizeof addr) != 0 ||
        listen(ls, SOMAXCONN) != 0) {
        fprintf(stderr, "bookr-web: can't listen on port %d (is Bookr web already running? "
                        "Try --port with another number.)\n", port);
        return 1;
    }

    printf("Bookr web %s\nData folder: %s\n\nOpen in a web browser:\n  http://localhost:%d/\n",
           WT_VERSION, dir, port);
    if (lan) {
        char host[256];
        struct addrinfo hints = {0}, *res = NULL;
        hints.ai_family = AF_INET;
        if (gethostname(host, sizeof host) == 0 && getaddrinfo(host, NULL, &hints, &res) == 0) {
            for (struct addrinfo *a = res; a; a = a->ai_next) {
                char ip[64];
                const struct sockaddr_in *sin = (const struct sockaddr_in *)a->ai_addr;
                if (inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof ip))
                    printf("  http://%s:%d/   (from other devices on the network)\n", ip, port);
            }
            freeaddrinfo(res);
        }
    } else {
        printf("(Only this PC can use it. Start it with --lan for tablets and other PCs.)\n");
    }
    printf("\nClose this window, or press Ctrl+C, to stop it.\n\n");
    fflush(stdout);

    if (open) {
        wchar_t url[64];
        swprintf(url, 64, L"http://localhost:%d/", port);
        ShellExecuteW(NULL, L"open", url, NULL, NULL, SW_SHOWNORMAL);
    }

    for (;;) {
        SOCKET c = accept(ls, NULL, NULL);
        if (c == INVALID_SOCKET)
            continue;
        handle(c);
        closesocket(c);
    }
}
