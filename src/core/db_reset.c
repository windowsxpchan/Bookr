/* Bookr - clearing all tickets, or all customers, from the database. */
#include "db.h"

#include <stdlib.h>
#include <string.h>

static void clear_tickets(wt_db *db)
{
    for (size_t i = 0; i < db->ntickets; i++)
        wt_ticket_free(&db->tickets[i]);
    db->ntickets = 0;
    db->npayments = 0; /* every account payment is against a ticket */
    db->nnotes = 0;    /* notification log */
    db->nclocks = 0;   /* time clock entries */
    size_t w = 0;      /* scheduled work: keep what isn't for a ticket */
    for (size_t i = 0; i < db->nperiods; i++)
        if (db->periods[i].ticket_no[0] == '\0')
            db->periods[w++] = db->periods[i];
    db->nperiods = w;
}

wt_status wt_db_reset(wt_db *db, bool customers, bool tickets)
{
    if (!customers && !tickets)
        return WT_ERR_INVALID;
    clear_tickets(db); /* tickets can't stay without their customers */
    db->log_cleared = true; /* their activity log goes with them */
    if (!customers)
        return WT_OK;
    for (size_t i = 0; i < db->nquotes; i++)
        wt_quote_free(&db->quotes[i]);
    db->nquotes = 0;
    db->ncontracts = 0;
    db->ncontract_payments = 0;
    for (size_t i = 0; i < db->nlaybys; i++) { /* items set aside go back on the shelf */
        const wt_layby *l = &db->laybys[i];
        if (wt_layby_state_of(l) == WT_LAYBY_OPEN && l->stock_no[0]) {
            wt_stock_item *s = wt_db_stock(db, l->stock_no);
            if (s)
                s->quantity++;
        }
    }
    db->nlaybys = 0;
    db->nlayby_payments = 0;
    db->ncustomers = 0;
    return WT_OK;
}

wt_status wt_db_remove_ticket(wt_db *db, const char *number, size_t *restocked)
{
    if (restocked)
        *restocked = 0;
    wt_ticket *t = wt_db_ticket(db, number);
    if (!t)
        return WT_ERR_NOT_FOUND;
    char no[WT_TICKET_NO_LEN + 1];
    memcpy(no, t->number, sizeof no);
    for (size_t i = 0; i < db->npayments; i++)
        if (!db->payments[i].cancelled && strcmp(db->payments[i].ticket, no) == 0)
            return WT_ERR_CONFLICT; /* money taken against it: cancel that first */

    /* stock it used goes back on the shelf */
    for (size_t i = 0; i < t->ncharges; i++) {
        const wt_charge *c = &t->charges[i];
        if (c->kind == WT_CHARGE_STOCK && c->inventory) {
            wt_stock_item *s = wt_db_stock(db, c->stock_no);
            if (s) {
                s->quantity += c->quantity;
                if (restocked)
                    *restocked += (size_t)c->quantity;
            }
        }
    }

    size_t w = 0;
    for (size_t i = 0; i < db->npayments; i++) /* cancelled ones */
        if (strcmp(db->payments[i].ticket, no) != 0)
            db->payments[w++] = db->payments[i];
    db->npayments = w;
    w = 0;
    for (size_t i = 0; i < db->nnotes; i++)
        if (strcmp(db->notes[i].ticket_no, no) != 0)
            db->notes[w++] = db->notes[i];
    db->nnotes = w;
    w = 0;
    for (size_t i = 0; i < db->nclocks; i++)
        if (strcmp(db->clocks[i].ticket_no, no) != 0)
            db->clocks[w++] = db->clocks[i];
    db->nclocks = w;
    w = 0;
    for (size_t i = 0; i < db->nperiods; i++)
        if (strcmp(db->periods[i].ticket_no, no) != 0)
            db->periods[w++] = db->periods[i];
    db->nperiods = w;
    for (size_t i = 0; i < db->nquotes; i++) /* a quotation it came from is unlocked */
        if (strcmp(db->quotes[i].ticket_no, no) == 0)
            db->quotes[i].ticket_no[0] = '\0';

    size_t idx = (size_t)(t - db->tickets);
    wt_ticket_free(t);
    memmove(&db->tickets[idx], &db->tickets[idx + 1],
            (db->ntickets - idx - 1) * sizeof db->tickets[0]);
    db->ntickets--;
    return WT_OK;
}
