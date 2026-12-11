/* Bookr - sending email through the shop's own SMTP account (as the
 * original's Setup > Configure email), over TLS using Windows' Schannel.
 *
 * The account (server, port, user, from address) lives in the shared
 * settings; the password does not: each PC keeps its own copy, encrypted for
 * the Windows user with DPAPI, in HKCU\Software\Bookr. */
#ifndef WT_SMTP_H
#define WT_SMTP_H

#include "wt_common.h"

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    WT_SMTP_STARTTLS = 0, /* plain connect, then STARTTLS (usually port 587) */
    WT_SMTP_TLS,          /* TLS from the start (usually port 465) */
    WT_SMTP_NONE,         /* no encryption: only for a server on the local network */
    WT_SMTP_SECURITY_COUNT
} wt_smtp_security;

const char *wt_smtp_security_key(wt_smtp_security s); /* "starttls", "tls", "none" */
bool wt_smtp_security_parse(const char *s, wt_smtp_security *out);

typedef struct {
    const char *host;
    int port;
    wt_smtp_security security;
    const char *user;      /* "" = no login */
    const char *password;
    const char *from;      /* the shop's address */
    const char *from_name; /* shown as the sender, e.g. the shop name */
} wt_smtp_account;

/* Send one plain-text UTF-8 message. On failure err gets a readable reason
 * (with the server's reply where there is one). */
wt_status wt_smtp_send(const wt_smtp_account *acct, const char *to, const char *subject,
                       const char *body, char *err, size_t errsize);

/* Build the message (headers and base64 body) as sent after DATA; for
 * tests. Returns false if out is too small. */
bool wt_smtp_message(const wt_smtp_account *acct, const char *to, const char *subject,
                     const char *body, long long unix_time, char *out, size_t size);

/* Standard base64 of n bytes; false if out is too small. */
bool wt_base64(const void *data, size_t n, char *out, size_t size);

/* Does it look like an email address (something@something.something)? */
bool wt_email_valid(const char *addr);

/* The password on this PC (DPAPI-encrypted in the registry). Saving "" or
 * NULL removes it. */
wt_status wt_smtp_password_save(const char *pw);
bool wt_smtp_password_load(char *out, size_t size);

#endif
