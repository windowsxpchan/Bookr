/* Bookr - a network connection with optional TLS (see netconn.h). */
#include "netconn.h"

#ifdef _WIN32

#include "strutil.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ws2tcpip.h>

#ifndef SP_PROT_TLS1_2_CLIENT
#  define SP_PROT_TLS1_2_CLIENT 0x00000800
#endif

wt_status wt_conn_fail(wt_conn *c, const char *fmt, ...)
{
    if (c->err && c->errsize && !c->err[0]) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(c->err, c->errsize, fmt, ap);
        va_end(ap);
    }
    return WT_ERR_IO;
}

static bool send_raw(wt_conn *c, const void *data, size_t n)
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

wt_status wt_conn_tls(wt_conn *c, const char *host)
{
    SCHANNEL_CRED sc = {0};
    sc.dwVersion = SCHANNEL_CRED_VERSION;
    sc.grbitEnabledProtocols = SP_PROT_TLS1_2_CLIENT; /* also on Windows 7, where it's off by default */
    sc.dwFlags = SCH_CRED_AUTO_CRED_VALIDATION | SCH_CRED_NO_DEFAULT_CREDS;
    if (c->shared_cred) {
        c->cred = *c->shared_cred; /* the same handle lets the server resume the session */
    } else if (AcquireCredentialsHandleW(NULL, (SEC_WCHAR *)UNISP_NAME_W, SECPKG_CRED_OUTBOUND, NULL, &sc,
                                  NULL, NULL, &c->cred, NULL) != SEC_E_OK) {
            return wt_conn_fail(c, "Windows could not start a secure connection.");
    } else {
        c->have_cred = true;
    }
    wchar_t whost[256];
    MultiByteToWideChar(CP_UTF8, 0, host, -1, whost, 256);
    const DWORD flags = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY |
                        ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM | ISC_REQ_EXTENDED_ERROR;
    c->nraw = c->nplain = c->nover = 0; /* nothing received before the encryption counts after it */
    bool first = true, need_read = false;
    for (;;) {
        if (need_read) {
            if (c->nraw >= sizeof c->raw)
                return wt_conn_fail(c, "The secure handshake was too large.");
            int r = recv(c->s, c->raw + c->nraw, (int)(sizeof c->raw - c->nraw), 0);
            if (r <= 0)
                return wt_conn_fail(c, "The server closed the connection during the secure handshake.");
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
                return wt_conn_fail(c, "The connection closed during the secure handshake.");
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
            return wt_conn_fail(c, "The server's certificate isn't valid for %s (error 0x%08lX). Check the "
                           "server name.",
                        host, (unsigned long)ss);
        return wt_conn_fail(c, "The secure connection failed (error 0x%08lX). Check the server name, port "
                       "and security setting.",
                    (unsigned long)ss);
    }
    if (QueryContextAttributesW(&c->ctx, SECPKG_ATTR_STREAM_SIZES, &c->sizes) != SEC_E_OK)
        return wt_conn_fail(c, "The secure connection failed.");
    c->tls = true;
    return WT_OK;
}

bool wt_conn_write(wt_conn *c, const char *data, size_t n)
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
bool wt_conn_fill(wt_conn *c)
{
    if (!c->tls) {
        int r = recv(c->s, c->plain + c->nplain, (int)(sizeof c->plain - c->nplain), 0);
        if (r <= 0)
            return false;
        c->nplain += (size_t)r;
        return true;
    }
    if (c->nover) {
        /* text decrypted earlier that didn't fit then */
        size_t room = sizeof c->plain - c->nplain;
        size_t take = c->nover < room ? c->nover : room;
        if (!take)
            return false;
        memcpy(c->plain + c->nplain, c->over, take);
        c->nplain += take;
        memmove(c->over, c->over + take, c->nover - take);
        c->nover -= take;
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
                        got = b[i].cbBuffer;
                        size_t now = got < room ? got : room, later = got - now;
                        if (later > sizeof c->over)
                            return false; /* larger than any TLS record */
                        memcpy(c->plain + c->nplain, b[i].pvBuffer, now);
                        c->nplain += now;
                        /* keep the rest for the next read, rather than lose it */
                        memcpy(c->over, (const char *)b[i].pvBuffer + now, later);
                        c->nover = later;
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
                return false; /* closed, or a renegotiation, which isn't needed here */
        }
        if (c->nraw >= sizeof c->raw)
            return false;
        int r = recv(c->s, c->raw + c->nraw, (int)(sizeof c->raw - c->nraw), 0);
        if (r <= 0)
            return false;
        c->nraw += (size_t)r;
    }
}

wt_status wt_conn_open(wt_conn *c, const char *host, int port)
{
    char p[8];
    snprintf(p, sizeof p, "%d", port);
    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_family = AF_UNSPEC;
    if (getaddrinfo(host, p, &hints, &res) != 0)
        return wt_conn_fail(c, "Can't find the %s %s. Check the server name and the internet "
                       "connection.",
                    c->peer, host);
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
    return wt_conn_fail(c, "Can't connect to %s on port %d. Check the server name and port.", host, port);
}

void wt_conn_init(wt_conn *c, const char *peer, char *err, size_t errsize)
{
    memset(c, 0, sizeof *c);
    c->s = INVALID_SOCKET;
    c->peer = peer;
    c->err = err;
    c->errsize = errsize;
}

bool wt_conn_finish(wt_conn *c)
{
    bool ok = true;
    if (c->tls) {
        DWORD type = SCHANNEL_SHUTDOWN;
        SecBuffer in = {sizeof type, SECBUFFER_TOKEN, &type};
        SecBufferDesc ind = {SECBUFFER_VERSION, 1, &in};
        SecBuffer outb = {0, SECBUFFER_TOKEN, NULL};
        SecBufferDesc outd = {SECBUFFER_VERSION, 1, &outb};
        DWORD got;
        ok = ApplyControlToken(&c->ctx, &ind) == SEC_E_OK;
        if (ok)
            InitializeSecurityContextW(&c->cred, &c->ctx, NULL,
                                       ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT |
                                           ISC_REQ_CONFIDENTIALITY | ISC_REQ_ALLOCATE_MEMORY |
                                           ISC_REQ_STREAM,
                                       0, 0, NULL, 0, &c->ctx, &outd, &got, NULL);
        if (outb.pvBuffer) {
            ok = ok && send_raw(c, outb.pvBuffer, outb.cbBuffer);
            FreeContextBuffer(outb.pvBuffer);
        }
    }
    shutdown(c->s, SD_SEND);
    return ok;
}

void wt_conn_close(wt_conn *c)
{
    if (c->have_ctx)
        DeleteSecurityContext(&c->ctx);
    if (c->have_cred)
        FreeCredentialsHandle(&c->cred);
    if (c->s != INVALID_SOCKET)
        closesocket(c->s);
    c->have_ctx = c->have_cred = c->tls = false;
    c->s = INVALID_SOCKET;
}

#endif
