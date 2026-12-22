/* Bookr - a TCP connection that can switch to TLS 1.2, using Winsock and
 * Windows' Schannel. Sending email (smtp.c) and uploading by FTPS (publish.c)
 * share it. The server's certificate must be valid for its name. Windows
 * only; the caller starts Winsock. */
#ifndef WT_NETCONN_H
#define WT_NETCONN_H

#include "wt_common.h"

#include <stdbool.h>
#include <stddef.h>

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef SECURITY_WIN32
#  define SECURITY_WIN32
#endif
#include <winsock2.h>
#include <windows.h>
#include <wincrypt.h>
#include <schannel.h>
#include <security.h>
#include <sspi.h>

#define WT_CONN_IO 32768
#define WT_CONN_RECORD 18432 /* the most text one TLS record can hold, with room to spare */

typedef struct {
    SOCKET s;
    bool tls;
    const char *peer; /* what it is, for messages: "email server" */
    CredHandle cred;
    const CredHandle *shared_cred; /* use this one instead of making one (not freed) */
    CtxtHandle ctx;
    bool have_cred, have_ctx;
    SecPkgContext_StreamSizes sizes;
    char raw[WT_CONN_IO + 2048]; /* received, not yet decrypted */
    size_t nraw;
    char plain[WT_CONN_IO];      /* decrypted (or plain) text not yet read */
    size_t nplain;
    char over[WT_CONN_RECORD];   /* decrypted text that didn't fit in plain yet */
    size_t nover;
    char *err;
    size_t errsize;
} wt_conn; /* large: allocate it */

void wt_conn_init(wt_conn *c, const char *peer, char *err, size_t errsize);
wt_status wt_conn_open(wt_conn *c, const char *host, int port);
wt_status wt_conn_tls(wt_conn *c, const char *host); /* encrypt from here on */
bool wt_conn_write(wt_conn *c, const char *data, size_t n);
/* More text into c->plain; false when the connection ends. */
bool wt_conn_fill(wt_conn *c);
/* Say that nothing more will be sent (ends an FTP upload cleanly). */
bool wt_conn_finish(wt_conn *c);
void wt_conn_close(wt_conn *c);

/* The first failure's message goes into err; returns WT_ERR_IO. */
wt_status wt_conn_fail(wt_conn *c, const char *fmt, ...);

#endif
#endif
