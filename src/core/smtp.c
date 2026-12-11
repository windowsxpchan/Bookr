/* Bookr - an SMTP client over Winsock and Schannel. */
#include "smtp.h"

#include "strutil.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *const k_sec_keys[] = {"starttls", "tls", "none"};

const char *wt_smtp_security_key(wt_smtp_security s)
{
    return s < WT_SMTP_SECURITY_COUNT ? k_sec_keys[s] : "";
}

bool wt_smtp_security_parse(const char *s, wt_smtp_security *out)
{
    for (int i = 0; i < WT_SMTP_SECURITY_COUNT; i++)
        if (wt_strcasecmp(s, k_sec_keys[i]) == 0) {
            *out = (wt_smtp_security)i;
            return true;
        }
    return false;
}

bool wt_base64(const void *data, size_t n, char *out, size_t size)
{
    static const char a[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char *p = data;
    if ((n + 2) / 3 * 4 + 1 > size)
        return false;
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = (unsigned)p[i] << 16;
        if (i + 1 < n)
            v |= (unsigned)p[i + 1] << 8;
        if (i + 2 < n)
            v |= p[i + 2];
        out[o++] = a[(v >> 18) & 63];
        out[o++] = a[(v >> 12) & 63];
        out[o++] = i + 1 < n ? a[(v >> 6) & 63] : '=';
        out[o++] = i + 2 < n ? a[v & 63] : '=';
    }
    out[o] = '\0';
    return true;
}

bool wt_email_valid(const char *addr)
{
    const char *at = strchr(addr, '@');
    if (!at || at == addr || strchr(at + 1, '@'))
        return false;
    const char *dot = strrchr(at, '.');
    if (!dot || dot == at + 1 || !dot[1])
        return false;
    for (const unsigned char *p = (const unsigned char *)addr; *p; p++)
        if (*p <= ' ' || *p == '<' || *p == '>' || *p == '"' || *p == ',' || *p == ';' ||
            *p == '\\' || *p == 0x7f)
            return false;
    return true;
}

/* "=?UTF-8?B?...?=" when s isn't plain ASCII, else s as it is. */
static bool header_word(const char *s, char *out, size_t size)
{
    bool ascii = true;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++)
        if (*p >= 0x80 || *p < 0x20 || *p == '"')
            ascii = false;
    if (ascii)
        return wt_strcpy(out, size, s);
    char b64[1024];
    if (!wt_base64(s, strlen(s), b64, sizeof b64))
        return false;
    return (size_t)snprintf(out, size, "=?UTF-8?B?%s?=", b64) < size;
}

typedef struct {
    char *p;
    size_t len, size;
    bool ok;
} sbuf;

static void put(sbuf *b, const char *fmt, ...)
{
    if (!b->ok)
        return;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b->p + b->len, b->size - b->len, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= b->size - b->len)
        b->ok = false;
    else
        b->len += (size_t)n;
}

bool wt_smtp_message(const wt_smtp_account *acct, const char *to, const char *subject,
                     const char *body, long long unix_time, char *out, size_t size)
{
    static const char *const days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    time_t t = (time_t)unix_time;
    struct tm g;
#ifdef _WIN32
    gmtime_s(&g, &t);
#else
    gmtime_r(&t, &g);
#endif
    char name[300], subj[1100];
    if (!header_word(acct->from_name ? acct->from_name : "", name, sizeof name) ||
        !header_word(subject, subj, sizeof subj))
        return false;
    sbuf b = {out, 0, size, true};
    out[0] = '\0';
    if (name[0])
        put(&b, "From: \"%s\" <%s>\r\n", name, acct->from);
    else
        put(&b, "From: <%s>\r\n", acct->from);
    const char *domain = strchr(acct->from, '@');
    put(&b,
        "To: <%s>\r\nSubject: %s\r\nDate: %s, %02d %s %04d %02d:%02d:%02d +0000\r\n"
        "Message-ID: <wt.%lld.%u%s>\r\nMIME-Version: 1.0\r\n"
        "Content-Type: text/plain; charset=UTF-8\r\nContent-Transfer-Encoding: base64\r\n\r\n",
        to, subj, days[g.tm_wday], g.tm_mday, months[g.tm_mon], g.tm_year + 1900, g.tm_hour,
        g.tm_min, g.tm_sec, unix_time, (unsigned)rand(), domain ? domain : "@bookr.invalid");
    /* the body with CR LF line ends, in 57-byte pieces = 76 base64 characters a line */
    size_t blen = strlen(body);
    char *crlf = malloc(blen * 2 + 1);
    if (!crlf)
        return false;
    size_t n = 0;
    for (size_t i = 0; i < blen; i++) {
        if (body[i] == '\n' && (i == 0 || body[i - 1] != '\r'))
            crlf[n++] = '\r';
        crlf[n++] = body[i];
    }
    for (size_t i = 0; i < n && b.ok; i += 57) {
        char line[80];
        wt_base64(crlf + i, n - i < 57 ? n - i : 57, line, sizeof line);
        put(&b, "%s\r\n", line);
    }
    free(crlf);
    return b.ok;
}

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#define SECURITY_WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wincrypt.h>
#include <schannel.h>
#include <security.h>
#include <sspi.h>

#ifndef SP_PROT_TLS1_2_CLIENT
#  define SP_PROT_TLS1_2_CLIENT 0x00000800
#endif

#define IO_SIZE 32768

typedef struct {
    SOCKET s;
    bool tls;
    CredHandle cred;
    CtxtHandle ctx;
    bool have_cred, have_ctx;
    SecPkgContext_StreamSizes sizes;
    char raw[IO_SIZE + 2048]; /* received, not yet decrypted */
    size_t nraw;
    char plain[IO_SIZE];      /* decrypted (or plain) text not yet read */
    size_t nplain;
    char *err;
    size_t errsize;
} conn;

static wt_status fail(conn *c, const char *fmt, ...)
{
    if (c->err && c->errsize && !c->err[0]) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(c->err, c->errsize, fmt, ap);
        va_end(ap);
    }
    return WT_ERR_IO;
}

static bool send_raw(conn *c, const void *data, size_t n)
{
    const char *p = data;
    while (n) {
        int w = send(c->s, p, (int)(n > 65536 ? 65536 : n), 0);
        if (w <= 0)
            return false;
        p += w;
        n -= (size_t)w;
    }
    return true;
}

static wt_status tls_handshake(conn *c, const char *host)
{
    SCHANNEL_CRED sc = {0};
    sc.dwVersion = SCHANNEL_CRED_VERSION;
    sc.grbitEnabledProtocols = SP_PROT_TLS1_2_CLIENT; /* also on Windows 7, where it's off by default */
    sc.dwFlags = SCH_CRED_AUTO_CRED_VALIDATION | SCH_CRED_NO_DEFAULT_CREDS;
    if (AcquireCredentialsHandleW(NULL, (SEC_WCHAR *)UNISP_NAME_W, SECPKG_CRED_OUTBOUND, NULL, &sc,
                                  NULL, NULL, &c->cred, NULL) != SEC_E_OK)
        return fail(c, "Windows could not start a secure connection.");
    c->have_cred = true;
    wchar_t whost[256];
    MultiByteToWideChar(CP_UTF8, 0, host, -1, whost, 256);
    const DWORD flags = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY |
                        ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM | ISC_REQ_EXTENDED_ERROR;
    c->nraw = 0;
    bool first = true, need_read = false;
    for (;;) {
        if (need_read) {
            if (c->nraw >= sizeof c->raw)
                return fail(c, "The secure handshake was too large.");
            int r = recv(c->s, c->raw + c->nraw, (int)(sizeof c->raw - c->nraw), 0);
            if (r <= 0)
                return fail(c, "The server closed the connection during the secure handshake.");
            c->nraw += (size_t)r;
        }
        SecBuffer inb[2] = {{(unsigned long)c->nraw, SECBUFFER_TOKEN, c->raw}, {0, SECBUFFER_EMPTY, NULL}};
        SecBufferDesc ind = {SECBUFFER_VERSION, 2, inb};
        SecBuffer outb[1] = {{0, SECBUFFER_TOKEN, NULL}};
        SecBufferDesc outd = {SECBUFFER_VERSION, 1, outb};
        DWORD got;
        SECURITY_STATUS ss = InitializeSecurityContextW(
            &c->cred, first ? NULL : &c->ctx, whost, flags, 0, 0, first ? NULL : &ind, 0,
            first ? &c->ctx : NULL, &outd, &got, NULL);
        if (first)
            c->have_ctx = true;
        first = false;
        if (outb[0].cbBuffer && outb[0].pvBuffer) {
            bool ok = send_raw(c, outb[0].pvBuffer, outb[0].cbBuffer);
            FreeContextBuffer(outb[0].pvBuffer);
            if (!ok)
                return fail(c, "The connection closed during the secure handshake.");
        }
        if (ss == SEC_I_INCOMPLETE_CREDENTIALS) {
            /* the server asks for a client certificate: go on without one */
            need_read = false;
            continue;
        }
        if (ss == SEC_E_INCOMPLETE_MESSAGE || ss == SEC_I_CONTINUE_NEEDED || ss == SEC_E_OK) {
            if (ss != SEC_E_INCOMPLETE_MESSAGE) {
                /* keep any bytes the handshake didn't use */
                if (inb[1].BufferType == SECBUFFER_EXTRA && inb[1].cbBuffer) {
                    memmove(c->raw, c->raw + c->nraw - inb[1].cbBuffer, inb[1].cbBuffer);
                    c->nraw = inb[1].cbBuffer;
                } else if (ss == SEC_I_CONTINUE_NEEDED || ss == SEC_E_OK) {
                    c->nraw = 0;
                }
            }
            if (ss == SEC_E_OK)
                break;
            need_read = ss == SEC_E_INCOMPLETE_MESSAGE || c->nraw == 0;
            continue;
        }
        if (ss == (SECURITY_STATUS)SEC_E_UNTRUSTED_ROOT || ss == (SECURITY_STATUS)SEC_E_WRONG_PRINCIPAL ||
            ss == (SECURITY_STATUS)SEC_E_CERT_EXPIRED || ss == (SECURITY_STATUS)CERT_E_CN_NO_MATCH)
            return fail(c, "The server's certificate isn't valid for %s (error 0x%08lX). Check the "
                           "server name.",
                        host, (unsigned long)ss);
        return fail(c, "The secure connection failed (error 0x%08lX). Check the server name, port "
                       "and security setting.",
                    (unsigned long)ss);
    }
    if (QueryContextAttributesW(&c->ctx, SECPKG_ATTR_STREAM_SIZES, &c->sizes) != SEC_E_OK)
        return fail(c, "The secure connection failed.");
    c->tls = true;
    return WT_OK;
}

static bool conn_write(conn *c, const char *data, size_t n)
{
    if (!c->tls)
        return send_raw(c, data, n);
    char *buf = malloc(c->sizes.cbHeader + c->sizes.cbMaximumMessage + c->sizes.cbTrailer);
    if (!buf)
        return false;
    bool ok = true;
    while (n && ok) {
        size_t take = n < c->sizes.cbMaximumMessage ? n : c->sizes.cbMaximumMessage;
        memcpy(buf + c->sizes.cbHeader, data, take);
        SecBuffer b[4] = {{c->sizes.cbHeader, SECBUFFER_STREAM_HEADER, buf},
                          {(unsigned long)take, SECBUFFER_DATA, buf + c->sizes.cbHeader},
                          {c->sizes.cbTrailer, SECBUFFER_STREAM_TRAILER, buf + c->sizes.cbHeader + take},
                          {0, SECBUFFER_EMPTY, NULL}};
        SecBufferDesc d = {SECBUFFER_VERSION, 4, b};
        ok = EncryptMessage(&c->ctx, 0, &d, 0) == SEC_E_OK &&
             send_raw(c, buf, b[0].cbBuffer + b[1].cbBuffer + b[2].cbBuffer);
        data += take;
        n -= take;
    }
    free(buf);
    return ok;
}

/* More text into c->plain; false when the connection ends. */
static bool conn_fill(conn *c)
{
    if (!c->tls) {
        int r = recv(c->s, c->plain + c->nplain, (int)(sizeof c->plain - c->nplain), 0);
        if (r <= 0)
            return false;
        c->nplain += (size_t)r;
        return true;
    }
    for (;;) {
        if (c->nraw) {
            SecBuffer b[4] = {{(unsigned long)c->nraw, SECBUFFER_DATA, c->raw},
                              {0, SECBUFFER_EMPTY, NULL},
                              {0, SECBUFFER_EMPTY, NULL},
                              {0, SECBUFFER_EMPTY, NULL}};
            SecBufferDesc d = {SECBUFFER_VERSION, 4, b};
            SECURITY_STATUS ss = DecryptMessage(&c->ctx, &d, 0, NULL);
            if (ss == SEC_E_OK) {
                size_t got = 0, extra = 0;
                char *extra_p = NULL;
                for (int i = 0; i < 4; i++) {
                    if (b[i].BufferType == SECBUFFER_DATA) {
                        size_t room = sizeof c->plain - c->nplain;
                        got = b[i].cbBuffer < room ? b[i].cbBuffer : room;
                        memcpy(c->plain + c->nplain, b[i].pvBuffer, got);
                        c->nplain += got;
                    } else if (b[i].BufferType == SECBUFFER_EXTRA) {
                        extra = b[i].cbBuffer;
                        extra_p = b[i].pvBuffer;
                    }
                }
                if (extra && extra_p)
                    memmove(c->raw, extra_p, extra);
                c->nraw = extra;
                if (got)
                    return true;
                continue;
            }
            if (ss != SEC_E_INCOMPLETE_MESSAGE)
                return false; /* closed or renegotiation: not needed for SMTP */
        }
        if (c->nraw >= sizeof c->raw)
            return false;
        int r = recv(c->s, c->raw + c->nraw, (int)(sizeof c->raw - c->nraw), 0);
        if (r <= 0)
            return false;
        c->nraw += (size_t)r;
    }
}

/* One reply (possibly several "250-" lines). Returns its code, or -1. The
 * last line goes into text. */
static int reply(conn *c, char *text, size_t size, char *all, size_t allsize)
{
    if (all && allsize)
        all[0] = '\0';
    for (;;) {
        char *nl;
        while (!(nl = memchr(c->plain, '\n', c->nplain)))
            if (c->nplain >= sizeof c->plain - 1 || !conn_fill(c))
                return -1;
        size_t len = (size_t)(nl - c->plain) + 1;
        char line[1024];
        size_t keep = len < sizeof line ? len : sizeof line - 1;
        memcpy(line, c->plain, keep);
        line[keep] = '\0';
        memmove(c->plain, c->plain + len, c->nplain - len);
        c->nplain -= len;
        line[strcspn(line, "\r\n")] = '\0';
        if (all && allsize) {
            size_t a = strlen(all);
            snprintf(all + a, allsize - a, "%s\n", line);
        }
        if (strlen(line) < 3)
            return -1;
        if (line[3] != '-') {
            wt_strcpy(text, size, line);
            return atoi(line);
        }
    }
}

/* Send a command and check the reply code. shown: what to say on failure. */
static wt_status cmd(conn *c, const char *line, int want, const char *shown, char *all,
                     size_t allsize)
{
    char text[1024];
    if (line && (!conn_write(c, line, strlen(line)) || !conn_write(c, "\r\n", 2)))
        return fail(c, "The connection to the email server was lost.");
    int code = reply(c, text, sizeof text, all, allsize);
    if (code < 0)
        return fail(c, "The email server stopped answering.");
    if (code != want)
        return fail(c, "%s. The server said: %s", shown, text);
    return WT_OK;
}

static wt_status connect_to(conn *c, const char *host, int port)
{
    char p[8];
    snprintf(p, sizeof p, "%d", port);
    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_family = AF_UNSPEC;
    if (getaddrinfo(host, p, &hints, &res) != 0)
        return fail(c, "Can't find the email server %s. Check the server name and the internet "
                       "connection.",
                    host);
    for (struct addrinfo *a = res; a; a = a->ai_next) {
        SOCKET s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (s == INVALID_SOCKET)
            continue;
        DWORD ms = 20000;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&ms, sizeof ms);
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&ms, sizeof ms);
        if (connect(s, a->ai_addr, (int)a->ai_addrlen) == 0) {
            c->s = s;
            freeaddrinfo(res);
            return WT_OK;
        }
        closesocket(s);
    }
    freeaddrinfo(res);
    return fail(c, "Can't connect to %s on port %d. Check the server name and port.", host, port);
}

static bool has_auth(const char *ehlo, const char *mech)
{
    for (const char *l = ehlo; *l;) {
        const char *e = strchr(l, '\n');
        size_t n = e ? (size_t)(e - l) : strlen(l);
        if (n > 9 && (strncmp(l + 4, "AUTH ", 5) == 0 || strncmp(l + 4, "AUTH=", 5) == 0)) {
            char line[512];
            snprintf(line, sizeof line, " %.*s ", (int)(n - 9), l + 9);
            char want[40];
            snprintf(want, sizeof want, " %s ", mech);
            for (char *q = line; *q; q++)
                if (*q >= 'a' && *q <= 'z')
                    *q = (char)(*q - 32);
            if (strstr(line, want))
                return true;
        }
        l += n + (e ? 1 : 0);
    }
    return false;
}

static wt_status smtp_session(conn *c, const wt_smtp_account *a, const char *to,
                              const char *subject, const char *body)
{
    wt_status st = connect_to(c, a->host, a->port);
    if (st == WT_OK && a->security == WT_SMTP_TLS)
        st = tls_handshake(c, a->host);
    char ehlo[4096];
    if (st == WT_OK)
        st = cmd(c, NULL, 220, "The email server didn't accept the connection", NULL, 0);
    if (st == WT_OK)
        st = cmd(c, "EHLO bookr-cli", 250, "The email server didn't accept EHLO", ehlo, sizeof ehlo);
    if (st == WT_OK && a->security == WT_SMTP_STARTTLS) {
        st = cmd(c, "STARTTLS", 220,
                 "The email server can't start a secure connection on this port (try \"TLS\" with "
                 "port 465)",
                 NULL, 0);
        if (st == WT_OK)
            st = tls_handshake(c, a->host);
        if (st == WT_OK)
            st = cmd(c, "EHLO bookr-cli", 250, "The email server didn't accept EHLO", ehlo,
                     sizeof ehlo);
    }
    if (st == WT_OK && a->user && a->user[0]) {
        char buf[1024], b64[1500];
        if (has_auth(ehlo, "PLAIN") || !has_auth(ehlo, "LOGIN")) {
            size_t ul = strlen(a->user), pl = strlen(a->password ? a->password : "");
            if (ul + pl + 2 > sizeof buf)
                return fail(c, "The user name or password is too long.");
            buf[0] = '\0';
            memcpy(buf + 1, a->user, ul);
            buf[1 + ul] = '\0';
            memcpy(buf + 2 + ul, a->password, pl);
            wt_base64(buf, ul + pl + 2, b64, sizeof b64);
            char line[1600];
            snprintf(line, sizeof line, "AUTH PLAIN %s", b64);
            SecureZeroMemory(buf, sizeof buf);
            st = cmd(c, line, 235,
                     "The email server refused the user name or password (some, like Gmail, need "
                     "an app password)",
                     NULL, 0);
            SecureZeroMemory(line, sizeof line);
        } else {
            st = cmd(c, "AUTH LOGIN", 334, "The email server refused to log on", NULL, 0);
            if (st == WT_OK) {
                wt_base64(a->user, strlen(a->user), b64, sizeof b64);
                st = cmd(c, b64, 334, "The email server refused the user name", NULL, 0);
            }
            if (st == WT_OK) {
                wt_base64(a->password, strlen(a->password), b64, sizeof b64);
                st = cmd(c, b64, 235,
                         "The email server refused the user name or password (some, like Gmail, "
                         "need an app password)",
                         NULL, 0);
            }
        }
        SecureZeroMemory(b64, sizeof b64);
    }
    char line[400];
    if (st == WT_OK) {
        snprintf(line, sizeof line, "MAIL FROM:<%s>", a->from);
        st = cmd(c, line, 250, "The email server refused the shop's address as the sender", NULL, 0);
    }
    if (st == WT_OK) {
        snprintf(line, sizeof line, "RCPT TO:<%s>", to);
        char text[1024];
        if (!conn_write(c, line, strlen(line)) || !conn_write(c, "\r\n", 2))
            return fail(c, "The connection to the email server was lost.");
        int code = reply(c, text, sizeof text, NULL, 0);
        if (code != 250 && code != 251)
            return fail(c, "The email server refused the customer's address %s. The server said: %s",
                        to, code < 0 ? "nothing" : text);
    }
    if (st == WT_OK)
        st = cmd(c, "DATA", 354, "The email server refused the message", NULL, 0);
    if (st == WT_OK) {
        size_t size = strlen(body) * 3 + strlen(subject) * 2 + 4096;
        char *msg = malloc(size);
        if (!msg)
            return WT_ERR_NOMEM;
        if (!wt_smtp_message(a, to, subject, body, (long long)time(NULL), msg, size)) {
            free(msg);
            return fail(c, "The message is too long.");
        }
        bool ok = conn_write(c, msg, strlen(msg));
        free(msg);
        if (!ok)
            return fail(c, "The connection to the email server was lost.");
        st = cmd(c, ".", 250, "The email server refused the message", NULL, 0);
    }
    if (st == WT_OK)
        cmd(c, "QUIT", 221, "", NULL, 0); /* the message is sent; QUIT's reply doesn't matter */
    return st;
}

wt_status wt_smtp_send(const wt_smtp_account *acct, const char *to, const char *subject,
                       const char *body, char *err, size_t errsize)
{
    if (err && errsize)
        err[0] = '\0';
    conn *c = calloc(1, sizeof *c);
    if (!c)
        return WT_ERR_NOMEM;
    c->s = INVALID_SOCKET;
    c->err = err;
    c->errsize = errsize;
    if (!acct->host || !acct->host[0] || acct->port <= 0 || acct->port > 65535 ||
        !wt_email_valid(acct->from ? acct->from : "")) {
        fail(c, "Set up the email account first (Setup > Email account).");
        free(c);
        return WT_ERR_INVALID;
    }
    if (!wt_email_valid(to)) {
        fail(c, "\"%s\" isn't an email address.", to);
        free(c);
        return WT_ERR_INVALID;
    }
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        free(c);
        return WT_ERR_IO;
    }
    wt_status st = smtp_session(c, acct, to, subject, body);
    if (c->have_ctx)
        DeleteSecurityContext(&c->ctx);
    if (c->have_cred)
        FreeCredentialsHandle(&c->cred);
    if (c->s != INVALID_SOCKET)
        closesocket(c->s);
    WSACleanup();
    SecureZeroMemory(c, sizeof *c);
    free(c);
    return st;
}

/* ---- the password, per PC ---- */

#define REG_KEY L"Software\\Bookr"
#define REG_VALUE L"SmtpPassword"

wt_status wt_smtp_password_save(const char *pw)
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
    if (!pw || !pw[0]) {
        RegDeleteValueW(key, REG_VALUE);
    } else {
        DATA_BLOB in = {(DWORD)strlen(pw), (BYTE *)pw}, out = {0};
        if (!CryptProtectData(&in, L"Bookr email", NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN,
                              &out))
            st = WT_ERR_IO;
        else {
            if (RegSetValueExW(key, REG_VALUE, 0, REG_BINARY, out.pbData, out.cbData) != ERROR_SUCCESS)
                st = WT_ERR_IO;
            LocalFree(out.pbData);
        }
    }
    RegCloseKey(key);
    return st;
}

bool wt_smtp_password_load(char *out, size_t size)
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

#else /* not Windows: sending isn't built in */

wt_status wt_smtp_send(const wt_smtp_account *acct, const char *to, const char *subject,
                       const char *body, char *err, size_t errsize)
{
    (void)acct;
    (void)to;
    (void)subject;
    (void)body;
    if (err && errsize)
        snprintf(err, errsize, "Sending email is only built in on Windows.");
    return WT_ERR_IO;
}

wt_status wt_smtp_password_save(const char *pw)
{
    (void)pw;
    return WT_ERR_IO;
}

bool wt_smtp_password_load(char *out, size_t size)
{
    if (size)
        out[0] = '\0';
    return false;
}

#endif
