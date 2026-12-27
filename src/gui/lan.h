/* Bookr - the network ticket view: Bookr.exe serves the tickets as web pages,
 * so technicians at other PCs on the shop network can open
 * http://<this PC>:<port>/ in a browser, read tickets, add notes, change the
 * status, mark work complete and notify the customer. Every change is saved
 * to the data folder like a change made in Bookr itself, and uploads the
 * WebLink files when automatic upload is on.
 *
 * One background thread serves one request at a time; each request opens the
 * data folder itself (taking the folder lock to save), so it never touches the
 * window's snapshot. */
#ifndef WT_LAN_H
#define WT_LAN_H

#include "db.h"
#include "strutil.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- the server (lan_http.c) ---- */

/* Start serving dir on port, or restart with new values; stops it when !on.
 * False with a reason in err when the port can't be opened. */
bool lan_apply(bool on, const char *dir, int port, char *err, size_t errsize);
void lan_stop(void);
bool lan_running(int *port);
/* This PC's network addresses as "http://192.168.1.20:8080/" lines, for showing
 * the user what to type on the other PCs; "" if none. */
void lan_addresses(int port, char *out, size_t size);

/* A number that changes whenever a data file in dir changes (their times and
 * sizes), so pages and the window can tell when to refresh. */
uint64_t lan_stamp(const char *dir);

/* ---- one request (lan_http.c) ---- */

typedef struct {
    char *key, *val;
} lan_kv;

typedef struct {
    char method[8];
    char path[256];
    lan_kv *params; /* query string and form body, in order */
    size_t nparams;
    char host[128];
    char session[65]; /* the session cookie, or "" */
    char peer[46];    /* the address of the PC asking */
    char who[61];     /* the technician's name (cookie), or "" */
    bool post;
    const char *dir;  /* the data folder */

    int status;
    const char *ctype;
    wt_buf head;      /* extra response headers */
    wt_buf body;
    const char *err;  /* shown at the top of the page */
    const char *ok;
} lan_req;

const char *P(const lan_req *r, const char *name); /* NULL if absent */
const char *PV(const lan_req *r, const char *name, const char *dflt);

void out(lan_req *r, const char *fmt, ...);
void outs(lan_req *r, const char *s);
const char *E(const char *s); /* HTML-escaped, in a rotating buffer */
const char *U(const char *s); /* URL-encoded, in a rotating buffer */
const char *F(const char *fmt, ...);
void redirect(lan_req *r, const char *fmt, ...);
void lan_error_page(lan_req *r, int status, const char *fmt, ...);

bool lan_logged_on(const lan_req *r);
void lan_log_on(lan_req *r);
void lan_log_off(lan_req *r);
/* Wrong passwords, counted per PC: after LAN_TRIES different ones that PC has to
 * wait LAN_WAIT_MIN minutes. lan_locked: is it waiting now? */
#define LAN_TRIES 5
#define LAN_WAIT_MIN 5
bool lan_locked(const lan_req *r);
void lan_wrong_password(const lan_req *r, const char *pw);

/* ---- the pages (lan_pages.c) ---- */

extern const char *const lan_css[];
void lan_dispatch(lan_req *r);

#endif
