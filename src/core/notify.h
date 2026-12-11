/* Bookr - customer notifications: a message built from a template for
 * one ticket ("your phone is ready to collect"), sent by email, WhatsApp or
 * a text from the shop phone, and a log of what was sent.
 *
 * Templates (in settings) may use: {name} {ticket} {item} {status}
 * {balance} {shop} {shop_phone}. */
#ifndef WT_NOTIFY_H
#define WT_NOTIFY_H

#include "date.h"
#include "wt_common.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WT_TEMPLATE_MAX 241

typedef enum { WT_NOTE_READY = 0, WT_NOTE_UPDATE, WT_NOTE_KIND_COUNT } wt_note_kind;
typedef enum {
    WT_NOTE_EMAIL = 0,
    WT_NOTE_WHATSAPP,
    WT_NOTE_TEXT,   /* copied for a text message from the shop phone */
    WT_NOTE_PHONED, /* rang the customer */
    WT_NOTE_METHOD_COUNT
} wt_note_method;

const char *wt_note_kind_key(wt_note_kind k);     /* "ready", "update" */
const char *wt_note_kind_label(wt_note_kind k);   /* "Ready to collect" */
const char *wt_note_method_key(wt_note_method m); /* "email" ... */
const char *wt_note_method_label(wt_note_method m);
bool wt_note_kind_parse(const char *s, wt_note_kind *out);
bool wt_note_method_parse(const char *s, wt_note_method *out);

typedef struct {
    uint32_t number;
    wt_date date;
    int time;           /* minutes since midnight */
    char ticket_no[9];
    uint32_t customer_no;
    wt_note_kind kind;
    wt_note_method method;
} wt_notification;

/* Fill in a template. Unknown {words} are left as they are. Returns false if
 * the result was cut short to fit. */
typedef struct {
    const char *name, *ticket, *item, *status, *balance, *shop, *shop_phone;
} wt_note_fields;
bool wt_note_fill(const char *tmpl, const wt_note_fields *f, char *out, size_t size);

/* A phone number in international form for WhatsApp: digits only, a leading
 * 0 replaced by the country code ("07700 900123", "44" -> "447700900123"); a
 * leading + or 00 is kept as already international. False if fewer than 7
 * digits. */
bool wt_phone_international(const char *phone, const char *country, char *out, size_t size);

/* Percent-encode UTF-8 for a URL (mailto: or https:); line breaks become
 * %0D%0A. False if out is too small. */
bool wt_url_encode(const char *s, char *out, size_t size);

#endif
