/* Bookr web - the work scheduler, employees, holidays and breaks, and the
 * employee time clock. */
#include "web.h"

#include "invoice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *emp_name(const wt_db *db, uint32_t no)
{
    if (!no)
        return "Everyone";
    for (size_t i = 0; i < db->nemployees; i++)
        if (db->employees[i].number == no)
            return db->employees[i].name;
    return "?";
}

static void open_ticket_select(web_req *r, const wt_db *db, const char *name, const char *label,
                               const char *selected, bool allow_none)
{
    f_select_begin(r, label, name);
    if (allow_none)
        f_option(r, "", "(not for a ticket)", !selected[0]);
    for (size_t i = db->ntickets; i-- > 0;) {
        const wt_ticket *t = &db->tickets[i];
        if (t->sale || (t->closed && strcmp(t->number, selected) != 0))
            continue;
        const wt_customer *c = wt_db_customer((wt_db *)db, t->customer_no);
        f_option(r, t->number,
                 F("%s - %s, %s", t->number, t->description, c ? c->name : "?"),
                 strcmp(t->number, selected) == 0);
    }
    f_select_end(r);
}

/* ------------------------------------------------------------- scheduler */

/* why the employee is away for the slot, or NULL */
static const char *away(const wt_db *db, const wt_employee *e, wt_date d, int start, int end)
{
    int wd = wt_date_weekday(d);
    if (e->off_days & (1u << wd))
        return "Day off";
    for (size_t i = 0; i < db->nholidays; i++) {
        const wt_holiday *h = &db->holidays[i];
        if ((h->employee == 0 || h->employee == e->number) &&
            wt_date_compare(d, h->from) >= 0 && wt_date_compare(d, h->to) <= 0)
            return h->employee ? (h->note[0] ? h->note : "Holiday")
                               : (h->note[0] ? h->note : "Shop closed");
    }
    for (size_t i = 0; i < db->nbreaks; i++) {
        const wt_break *b = &db->breaks[i];
        if ((b->employee == 0 || b->employee == e->number) &&
            (!wt_date_is_set(b->date) || wt_date_compare(b->date, d) == 0) &&
            wt_times_overlap(start, end, b->start, b->end))
            return b->description[0] ? b->description : "Break";
    }
    return NULL;
}

static const wt_period *period_at(const wt_db *db, uint32_t emp, wt_date d, int start, int end)
{
    for (size_t i = 0; i < db->nperiods; i++) {
        const wt_period *p = &db->periods[i];
        if (p->employee == emp && wt_date_compare(p->date, d) == 0 &&
            wt_times_overlap(start, end, p->start, p->end))
            return p;
    }
    return NULL;
}

void route_schedule(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    wt_date d = wt_date_today();
    if (P(r, "date") && *P(r, "date"))
        parse_date(r, "The date", P(r, "date"), &d, true);
    r->err = NULL;
    if (PB(r, "worksheet")) {
        uint32_t emp = 0;
        parse_uint(P(r, "emp"), &emp);
        char *path = data_file(&db, "worksheets", F("worksheet-%u-%s.html", (unsigned)emp, D(d)));
        wt_status st = path ? wt_worksheet_write(&db, emp, d, PB(r, "details"), path)
                            : WT_ERR_NOMEM;
        if (st == WT_OK)
            serve_file(r, path, "text/html; charset=utf-8", NULL);
        else
            web_error_page(r, 500, "The worksheet couldn't be made: %s.", status_text(st));
        free(path);
        wt_db_close(&db);
        return;
    }
    int wd = wt_date_weekday(d);
    page_begin(r, &db, "Scheduler");
    out(r, "<h1>Scheduler: %s %s</h1>", wt_weekday_long(wd), D(d));
    out(r, "<form class=\"bar\" method=\"get\" action=\"/schedule\"><a class=\"btn plain\" "
           "href=\"/schedule?date=%s\">&lt; Previous day</a> <a class=\"btn plain\" "
           "href=\"/schedule\">Today</a> <a class=\"btn plain\" href=\"/schedule?date=%s\">Next "
           "day &gt;</a> <input type=\"date\" name=\"date\" value=\"%s\"> <button>Go</button> "
           "<a class=\"btn plain\" href=\"/employees\">Employees</a> <a class=\"btn plain\" "
           "href=\"/holidays\">Holidays and breaks</a></form>",
        D(wt_date_add_days(d, -1)), D(wt_date_add_days(d, 1)), D(d));
    if (!db.nemployees) {
        out(r, "<p>Add the employees first. <a class=\"btn\" href=\"/employees\">Employees</a>"
               "</p>");
        page_end(r);
        wt_db_close(&db);
        return;
    }
    int start = db.settings.day_start, end = db.settings.day_end;
    int slot = db.settings.slot_minutes > 0 ? db.settings.slot_minutes : 30;
    out(r, "<div style=\"overflow-x:auto\"><table class=\"grid\"><tr><th>Employee</th>");
    for (int m = start; m < end; m += slot)
        out(r, "<th>%s</th>", T(m));
    out(r, "</tr>");
    for (size_t i = 0; i < db.nemployees; i++) {
        const wt_employee *e = &db.employees[i];
        out(r, "<tr><th><a href=\"/schedule?worksheet=1&emp=%u&date=%s\" target=\"_blank\" "
               "title=\"Print the worksheet\">%s</a></th>",
            (unsigned)e->number, D(d), E(e->name));
        for (int m = start; m < end;) {
            const wt_period *p = period_at(&db, e->number, d, m, m + slot);
            if (p) {
                int span = 0;
                int m2 = m;
                while (m2 < end && period_at(&db, e->number, d, m2, m2 + slot) == p) {
                    span++;
                    m2 += slot;
                }
                const wt_ticket *t = p->ticket_no[0] ? wt_db_ticket(&db, p->ticket_no) : NULL;
                const char *cls = !p->ticket_no[0] ? "s-other"
                                  : !t             ? "s-other"
                                  : t->closed      ? "s-closed"
                                  : t->completed   ? "s-done"
                                                   : "s-work";
                const wt_customer *c = t ? wt_db_customer(&db, t->customer_no) : NULL;
                out(r, "<td class=\"%s\" colspan=\"%d\"><a href=\"/period?n=%u\" title=\"%s-%s\">"
                       "%s%s%s%s</a></td>",
                    cls, span, (unsigned)p->number, T(p->start), T(p->end),
                    p->ticket_no[0] ? E(p->ticket_no) : "", c ? F(" %s", E(c->name)) : "",
                    t ? F("<br>%s", E(t->description)) : "",
                    p->notes[0] ? F("<br>%s", E(p->notes)) : "");
                m = m2;
                continue;
            }
            const char *why = away(&db, e, d, m, m + slot);
            if (why)
                out(r, "<td class=\"s-off small\">%s</td>", E(why));
            else
                out(r, "<td class=\"s-free\"><a href=\"/period?emp=%u&date=%s&start=%s\" "
                       "title=\"Book work at %s\">&nbsp;</a></td>",
                    (unsigned)e->number, D(d), T(m), T(m));
            m += slot;
        }
        out(r, "</tr>");
    }
    out(r, "</table></div><p class=\"small muted\">Click a free (blue) time to book work, or "
           "booked work to change it. Red: in progress &middot; green: completed &middot; "
           "grey: closed &middot; yellow: not for a ticket. Click a name to print their "
           "worksheet.</p>");
    page_end(r);
    wt_db_close(&db);
}

static void period_page(web_req *r, const wt_db *db, const wt_period *p)
{
    bool is_new = !p->number;
    page_begin(r, db, is_new ? "Book work" : "Booked work");
    out(r, "<h1>%s</h1>", is_new ? "Book work" : "Booked work");
    form_begin(r, is_new ? "/period" : F("/period?n=%u", (unsigned)p->number));
    f_hidden(r, "do", "save");
    employee_select(r, db, "emp", p->employee, NULL);
    f_text(r, "Date", "date", D(p->date), 10, "type=\"date\"");
    f_text(r, "From", "start", T(p->start), 5, "type=\"time\"");
    f_text(r, "To", "end", T(p->end), 5, "type=\"time\"");
    out(r, "<br>");
    if (is_new)
        open_ticket_select(r, db, "ticket", "Ticket", p->ticket_no, true);
    else if (p->ticket_no[0])
        out(r, "<p>Ticket <a href=\"/ticket?n=%s\">%s</a></p>", U(p->ticket_no),
            E(p->ticket_no));
    f_text(r, "Notes", "notes", p->notes, 80, NULL);
    if (is_new)
        f_check(r, "Add the time to the ticket as labour", "labour", false);
    form_end(r, is_new ? "Book it" : "Save");
    if (!is_new) {
        out(r, "<div class=\"bar\">");
        if (p->ticket_no[0])
            button_form(r, F("/period?n=%u&do=labour", (unsigned)p->number),
                        "Add the time to the ticket as labour", NULL, NULL);
        button_form(r, F("/period?n=%u&do=remove", (unsigned)p->number), "Remove",
                    "Remove this booked work?", "danger");
        out(r, "</div>");
    }
    out(r, "<p><a href=\"/schedule?date=%s\">Back to the scheduler</a></p>", D(p->date));
    page_end(r);
}

void route_period(web_req *r)
{
    wt_db db;
    uint32_t no = 0;
    parse_uint(P(r, "n"), &no);
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    wt_period *cur = no ? wt_db_period(&db, no) : NULL;
    if (no && !cur) {
        wt_db_close(&db);
        web_error_page(r, 404, "That booked work is no longer there.");
        return;
    }
    wt_period p = {0};
    if (cur) {
        p = *cur;
    } else {
        p.date = wt_date_today();
        parse_uint(P(r, "emp"), &p.employee);
        if (P(r, "date"))
            wt_date_parse(P(r, "date"), &p.date);
        p.start = db.settings.day_start;
        if (P(r, "start"))
            wt_time_parse(P(r, "start"), &p.start);
        p.end = p.start + (db.settings.slot_minutes > 0 ? db.settings.slot_minutes : 30);
    }
    if (!r->post) {
        period_page(r, &db, &p);
        wt_db_close(&db);
        return;
    }
    const char *what = PV(r, "do", "save");
    const char *msg = "Saved.";
    bool ok = true;
    wt_status st;
    if (strcmp(what, "remove") == 0 && cur) {
        wt_date d = cur->date;
        wt_db_remove_period(&db, no);
        if (db_commit(r, &db))
            redirect(r, "/schedule?date=%s&msg=%s", D(d), U("Removed."));
        return;
    }
    if (strcmp(what, "labour") == 0 && cur) {
        if ((st = wt_db_period_to_labour(&db, no)) != WT_OK) {
            r->err = F("The labour couldn't be added: %s.", status_text(st));
            ok = false;
        }
        msg = F("Added the time to ticket %s.", cur->ticket_no);
    } else {
        int s, e;
        if (!parse_uint(P(r, "emp"), &p.employee) ||
            !parse_date(r, "The date", P(r, "date"), &p.date, true) ||
            !parse_time(r, "The start", P(r, "start"), &s, true) ||
            !parse_time(r, "The end", P(r, "end"), &e, true) ||
            !SETF(r, "The notes", p.notes, PV(r, "notes", "")) ||
            (!cur && !SETF(r, "The ticket", p.ticket_no, PV(r, "ticket", "")))) {
            if (!r->err)
                r->err = "Choose the employee.";
            ok = false;
        } else {
            p.start = s;
            p.end = e;
            st = cur ? wt_db_update_period(&db, &p) : wt_db_add_period(&db, &p);
            if (st == WT_ERR_CONFLICT) {
                char why[160];
                const char *w = wt_db_unavailable(&db, p.employee, p.date, p.start, p.end,
                                                  cur ? no : 0, why);
                r->err = w ? F("%s", w) : "That clashes with other work.";
                ok = false;
            } else if (st == WT_ERR_INVALID) {
                r->err = "The work must end after it starts.";
                ok = false;
            } else if (st != WT_OK) {
                r->err = F("It couldn't be booked: %s.", status_text(st));
                ok = false;
            } else if (!cur && PB(r, "labour") && p.ticket_no[0] &&
                       (st = wt_db_period_to_labour(&db, p.number)) != WT_OK) {
                r->err = F("Booked, but the labour couldn't be added: %s.", status_text(st));
                ok = false;
            }
            msg = cur ? "Moved." : "Booked.";
        }
    }
    if (!ok) {
        wt_db_close(&db);
        if (db_read(r, &db)) {
            period_page(r, &db, &p);
            wt_db_close(&db);
        }
        return;
    }
    if (db_commit(r, &db))
        redirect(r, "/schedule?date=%s&msg=%s", D(p.date), U(msg));
}

/* ------------------------------------------------------------- employees */

static void employee_fields(web_req *r, const wt_employee *e)
{
    f_text(r, "Name", "name", e->name, 30, "required");
    f_text(r, "Commission on labour %", "commission", M(e->commission_bp), 8, NULL);
    out(r, "<br><span class=\"small muted\">Days off every week:</span><br>");
    for (int d = 0; d < 7; d++)
        f_check(r, wt_weekday_long(d), F("off%d", d), (e->off_days & (1u << d)) != 0);
}

void route_employees(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    if (!need_setup(r, &db, WT_AREA_STAFF))
        return;
    page_begin(r, &db, "Employees");
    out(r, "<h1>Employees</h1><table class=\"list\"><tr><th>No.</th><th>Name</th>"
           "<th class=\"n\">Commission</th><th>Days off</th></tr>");
    for (size_t i = 0; i < db.nemployees; i++) {
        const wt_employee *e = &db.employees[i];
        char days[28];
        wt_days_format(e->off_days, days);
        out(r, "<tr><td>%u</td><td><a href=\"/employee?n=%u\">%s</a></td><td class=\"n\">%s%%"
               "</td><td>%s</td></tr>",
            (unsigned)e->number, (unsigned)e->number, E(e->name), M(e->commission_bp), E(days));
    }
    if (!db.nemployees)
        out(r, "<tr><td colspan=\"4\" class=\"muted\">None yet.</td></tr>");
    out(r, "</table><h2>Add an employee</h2>");
    form_begin(r, "/employee");
    f_hidden(r, "do", "save");
    wt_employee blank = {0};
    employee_fields(r, &blank);
    form_end(r, "Add employee");
    out(r, "<p><a href=\"/holidays\">Holidays and breaks</a> &middot; <a href=\"/schedule\">"
           "Scheduler</a></p>");
    page_end(r);
    wt_db_close(&db);
}

void route_employee(web_req *r)
{
    wt_db db;
    uint32_t no = 0;
    parse_uint(P(r, "n"), &no);
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    if (!need_setup(r, &db, WT_AREA_STAFF))
        return;
    wt_employee *cur = no ? wt_db_employee(&db, no) : NULL;
    if (no && !cur) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no employee %u.", (unsigned)no);
        return;
    }
    if (!r->post && cur) {
        page_begin(r, &db, cur->name);
        out(r, "<h1>%s</h1>", E(cur->name));
        form_begin(r, F("/employee?n=%u", (unsigned)no));
        f_hidden(r, "do", "save");
        employee_fields(r, cur);
        form_end(r, "Save");
        out(r, "<div class=\"bar\">");
        button_form(r, F("/employee?n=%u&do=remove", (unsigned)no), "Remove employee",
                    "Remove this employee?", "danger");
        out(r, "</div><p><a href=\"/employees\">All employees</a></p>");
        page_end(r);
        wt_db_close(&db);
        return;
    }
    if (!r->post) {
        wt_db_close(&db);
        redirect(r, "/employees");
        return;
    }
    wt_status st;
    if (strcmp(PV(r, "do", ""), "remove") == 0 && cur) {
        if ((st = wt_db_remove_employee(&db, no)) != WT_OK) {
            wt_db_close(&db);
            web_error_page(r, 400, "The employee can't be removed: %s",
                           st == WT_ERR_CONFLICT
                               ? "they have booked work or time clock entries, which keep their "
                                 "name in the reports."
                               : status_text(st));
            return;
        }
        if (db_commit(r, &db))
            redirect(r, "/employees?msg=%s", U("Removed the employee."));
        return;
    }
    wt_employee e = cur ? *cur : (wt_employee){0};
    bool ok = SETF(r, "The name", e.name, PV(r, "name", "")) &&
              parse_money(r, "The commission", P(r, "commission"), &e.commission_bp, false);
    e.off_days = 0;
    for (int d = 0; d < 7; d++)
        if (PB(r, F("off%d", d)))
            e.off_days |= 1u << d;
    if (ok && !e.name[0]) {
        r->err = "The name is needed.";
        ok = false;
    }
    if (ok && (st = cur ? wt_db_update_employee(&db, &e) : wt_db_add_employee(&db, &e)) != WT_OK) {
        r->err = F("It couldn't be saved: %s.", status_text(st));
        ok = false;
    }
    if (!ok) {
        wt_db_close(&db);
        web_error_page(r, 400, "%s", r->err);
        return;
    }
    if (db_commit(r, &db))
        redirect(r, "/employees?msg=%s", U(cur ? "Saved." : "Added the employee."));
}

void route_holidays(web_req *r)
{
    wt_db db;
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    if (!need_setup(r, &db, WT_AREA_STAFF))
        return;
    if (r->post) {
        const char *what = PV(r, "do", "");
        uint32_t id = 0, emp = 0;
        parse_uint(P(r, "id"), &id);
        parse_uint(PV(r, "emp", "0"), &emp);
        wt_status st = WT_OK;
        bool ok = true;
        if (strcmp(what, "unholiday") == 0) {
            st = wt_db_remove_holiday(&db, id);
        } else if (strcmp(what, "unbreak") == 0) {
            st = wt_db_remove_break(&db, id);
        } else if (strcmp(what, "holiday") == 0) {
            wt_holiday h = {0};
            h.employee = emp;
            ok = parse_date(r, "From", P(r, "from"), &h.from, true) &&
                 parse_date(r, "To", PV(r, "to", ""), &h.to, false) &&
                 SETF(r, "The note", h.note, PV(r, "note", ""));
            if (ok && !wt_date_is_set(h.to))
                h.to = h.from;
            if (ok)
                st = wt_db_add_holiday(&db, &h);
        } else if (strcmp(what, "break") == 0) {
            wt_break b = {0};
            b.employee = emp;
            ok = parse_date(r, "The date", PV(r, "date", ""), &b.date, false) &&
                 parse_time(r, "The start", P(r, "start"), &b.start, true) &&
                 parse_time(r, "The end", P(r, "end"), &b.end, true) &&
                 SETF(r, "The description", b.description, PV(r, "desc", ""));
            if (ok)
                st = wt_db_add_break(&db, &b);
        }
        if (!ok || st != WT_OK) {
            wt_db_close(&db);
            web_error_page(r, 400, "%s", r->err ? r->err
                                                : F("That couldn't be saved: %s.",
                                                    st == WT_ERR_INVALID
                                                        ? "check the dates and times"
                                                        : status_text(st)));
            return;
        }
        if (db_commit(r, &db))
            redirect(r, "/holidays?msg=%s", U("Saved."));
        return;
    }
    page_begin(r, &db, "Holidays and breaks");
    out(r, "<h1>Holidays and breaks</h1><h2>Holidays and days the shop is closed</h2>"
           "<table class=\"list\"><tr><th>Who</th><th>From</th><th>To</th><th>Note</th><th></th>"
           "</tr>");
    for (size_t i = 0; i < db.nholidays; i++) {
        const wt_holiday *h = &db.holidays[i];
        out(r, "<tr><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>", E(emp_name(&db, h->employee)),
            D(h->from), D(h->to), E(h->note));
        button_form(r, F("/holidays?do=unholiday&id=%u", (unsigned)h->number), "Remove", NULL,
                    "plain");
        out(r, "</td></tr>");
    }
    out(r, "</table>");
    form_begin(r, "/holidays");
    f_hidden(r, "do", "holiday");
    employee_select(r, &db, "emp", 0, "Everyone (the shop is closed)");
    f_text(r, "From", "from", "", 10, "type=\"date\" required");
    f_text(r, "To", "to", "", 10, "type=\"date\"");
    f_text(r, "Note", "note", "", 40, NULL);
    form_end(r, "Add holiday");

    out(r, "<h2>Breaks</h2><table class=\"list\"><tr><th>Who</th><th>Date</th><th>From</th>"
           "<th>To</th><th>Description</th><th></th></tr>");
    for (size_t i = 0; i < db.nbreaks; i++) {
        const wt_break *b = &db.breaks[i];
        out(r, "<tr><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>",
            E(emp_name(&db, b->employee)), wt_date_is_set(b->date) ? D(b->date) : "Every day",
            T(b->start), T(b->end), E(b->description));
        button_form(r, F("/holidays?do=unbreak&id=%u", (unsigned)b->number), "Remove", NULL,
                    "plain");
        out(r, "</td></tr>");
    }
    out(r, "</table>");
    form_begin(r, "/holidays");
    f_hidden(r, "do", "break");
    employee_select(r, &db, "emp", 0, "Everyone");
    f_text(r, "Date (blank = every day)", "date", "", 10, "type=\"date\"");
    f_text(r, "From", "start", "", 5, "type=\"time\" required");
    f_text(r, "To", "end", "", 5, "type=\"time\" required");
    f_text(r, "Description", "desc", "", 40, NULL);
    form_end(r, "Add break");
    page_end(r);
    wt_db_close(&db);
}

/* ------------------------------------------------------------ time clock */

void route_clock(web_req *r)
{
    wt_db db;
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    wt_date today = wt_date_today();
    int now = wt_time_now();
    if (r->post) {
        const char *what = PV(r, "do", "");
        uint32_t emp = 0;
        parse_uint(P(r, "emp"), &emp);
        wt_status st;
        const char *msg = "Saved.";
        if (strcmp(what, "on") == 0) {
            wt_clock k = {0};
            k.employee = emp;
            k.on_date = today;
            k.on_time = now;
            k.rate = db.settings.labour_rate;
            bool ok = SETF(r, "The ticket", k.ticket_no, PV(r, "ticket", "")) &&
                      SETF(r, "The type of labour", k.labour, PV(r, "labour", "Labour")) &&
                      parse_money(r, "The rate", PV(r, "rate", M(k.rate)), &k.rate, true);
            if (ok && !k.labour[0])
                WT_SET(k.labour, "Labour");
            if (ok && !k.ticket_no[0]) {
                r->err = "Choose the ticket.";
                ok = false;
            }
            if (ok && (st = wt_db_clock_on(&db, &k)) != WT_OK) {
                r->err = st == WT_ERR_DUPLICATE ? "They are already clocked on: clock off first."
                         : st == WT_ERR_CONFLICT ? "That ticket is closed."
                                                 : F("Clocking on failed: %s.", status_text(st));
                ok = false;
            }
            if (!ok) {
                wt_db_close(&db);
                web_error_page(r, 400, "%s", r->err);
                return;
            }
            msg = F("%s clocked on to ticket %s.", emp_name(&db, emp), k.ticket_no);
        } else if (strcmp(what, "off") == 0) {
            uint32_t no = 0;
            st = wt_db_clock_off(&db, emp, today, now, &no);
            if (st == WT_OK && PB(r, "labour")) {
                wt_status ls = wt_db_clock_to_labour(&db, no);
                msg = ls == WT_OK ? "Clocked off, and the time is on the ticket as labour."
                      : ls == WT_ERR_INVALID ? "Clocked off. Less than a minute was worked, so no "
                                               "labour was added."
                      : ls == WT_ERR_CONFLICT ? "Clocked off. The ticket is closed, so no labour "
                                                "was added."
                                              : "Clocked off, but the labour couldn't be added.";
            } else {
                msg = "Clocked off.";
            }
            if (st != WT_OK) {
                wt_db_close(&db);
                web_error_page(r, 400, "Clocking off failed: %s.",
                               st == WT_ERR_NOT_FOUND ? "they aren't clocked on" : status_text(st));
                return;
            }
        }
        if (db_commit(r, &db))
            redirect(r, "/clock?msg=%s", U(msg));
        return;
    }

    page_begin(r, &db, "Time clock");
    out(r, "<h1>Employee time clock</h1><h2>Clocked on now</h2><table class=\"list\"><tr>"
           "<th>Employee</th><th>Ticket</th><th>Labour</th><th>Since</th><th>Time</th><th></th>"
           "</tr>");
    size_t n = 0;
    for (size_t i = 0; i < db.nclocks; i++) {
        const wt_clock *k = &db.clocks[i];
        if (!wt_clock_is_on(k))
            continue;
        n++;
        char mm[24];
        wt_minutes_format(wt_clock_minutes(k, today, now), mm);
        out(r, "<tr class=\"pending\"><td>%s</td><td><a href=\"/ticket?n=%s\">%s</a></td><td>%s"
               "</td><td>%s %s</td><td>%s</td><td><form class=\"inline\" method=\"post\" "
               "action=\"/clock?do=off&emp=%u\"><label class=\"chk\"><input type=\"checkbox\" "
               "name=\"labour\" value=\"1\" checked> add to the ticket</label> <button>Clock off"
               "</button></form></td></tr>",
            E(emp_name(&db, k->employee)), U(k->ticket_no), E(k->ticket_no), E(k->labour),
            D(k->on_date), T(k->on_time), mm, (unsigned)k->employee);
    }
    if (!n)
        out(r, "<tr><td colspan=\"6\" class=\"muted\">Nobody is clocked on.</td></tr>");
    out(r, "</table>");
    if (db.nemployees) {
        out(r, "<h2>Clock on</h2>");
        form_begin(r, "/clock");
        f_hidden(r, "do", "on");
        employee_select(r, &db, "emp", 0, NULL);
        open_ticket_select(r, &db, "ticket", "Ticket", "", false);
        f_text(r, "Type of labour", "labour", "Labour", 40, NULL);
        f_text(r, "Rate per hour", "rate", M(db.settings.labour_rate), 10, NULL);
        form_end(r, "Clock on");
    } else {
        out(r, "<p>Add the employees first: <a href=\"/employees\">Employees</a></p>");
    }

    const char *show = PV(r, "show", "today");
    wt_date from = today;
    if (strcmp(show, "week") == 0)
        from = wt_date_add_days(today, -wt_date_weekday(today));
    out(r, "<h2>Entries</h2><div class=\"bar\"><a class=\"btn plain\" href=\"/clock?show=today\">"
           "Today</a> <a class=\"btn plain\" href=\"/clock?show=week\">This week</a> "
           "<a class=\"btn plain\" href=\"/clock?show=all\">All</a></div><table class=\"list\">"
           "<tr><th>No.</th><th>Employee</th><th>Ticket</th><th>Labour</th><th>On</th><th>Off</th>"
           "<th>Time</th><th>On the ticket</th></tr>");
    n = 0;
    for (size_t i = db.nclocks; i-- > 0;) {
        const wt_clock *k = &db.clocks[i];
        if (strcmp(show, "all") != 0 && wt_date_compare(k->on_date, from) < 0)
            continue;
        n++;
        char mm[24];
        wt_minutes_format(wt_clock_minutes(k, today, now), mm);
        out(r, "<tr><td><a href=\"/clock/entry?n=%u\">%u</a></td><td>%s</td><td>%s</td><td>%s"
               "</td><td>%s %s</td><td>%s %s</td><td>%s</td><td>%s</td></tr>",
            (unsigned)k->number, (unsigned)k->number, E(emp_name(&db, k->employee)),
            E(k->ticket_no), E(k->labour), D(k->on_date), T(k->on_time),
            wt_clock_is_on(k) ? "clocked on" : D(k->off_date), T(k->off_time), mm,
            k->labour_added ? "yes" : "");
    }
    if (!n)
        out(r, "<tr><td colspan=\"8\" class=\"muted\">No entries.</td></tr>");
    out(r, "</table>");
    page_end(r);
    wt_db_close(&db);
}

void route_clock_entry(web_req *r)
{
    wt_db db;
    uint32_t no = 0;
    parse_uint(P(r, "n"), &no);
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    wt_clock *k = wt_db_clock(&db, no);
    if (!k) {
        wt_db_close(&db);
        web_error_page(r, 404, "There is no time clock entry %u.", (unsigned)no);
        return;
    }
    if (!r->post) {
        page_begin(r, &db, F("Time clock entry %u", (unsigned)no));
        out(r, "<h1>Time clock entry %u</h1>", (unsigned)no);
        if (k->labour_added) {
            out(r, "<p>The time is on ticket <a href=\"/ticket?n=%s\">%s</a> as labour, so the "
                   "entry can't be changed: change the labour line on the ticket instead.</p>",
                U(k->ticket_no), E(k->ticket_no));
        } else {
            form_begin(r, F("/clock/entry?n=%u", (unsigned)no));
            f_hidden(r, "do", "save");
            employee_select(r, &db, "emp", k->employee, NULL);
            open_ticket_select(r, &db, "ticket", "Ticket", k->ticket_no, false);
            f_text(r, "Type of labour", "labour", k->labour, 40, NULL);
            f_text(r, "Rate per hour", "rate", M(k->rate), 10, NULL);
            out(r, "<br>");
            f_text(r, "Clocked on", "ondate", D(k->on_date), 10, "type=\"date\"");
            f_text(r, "at", "ontime", T(k->on_time), 5, "type=\"time\"");
            f_text(r, "Clocked off", "offdate", D(k->off_date), 10, "type=\"date\"");
            f_text(r, "at", "offtime", T(k->off_time), 5, "type=\"time\"");
            form_end(r, "Save");
            out(r, "<div class=\"bar\">");
            if (!wt_clock_is_on(k))
                button_form(r, F("/clock/entry?n=%u&do=labour", (unsigned)no),
                            "Add the time to the ticket", NULL, NULL);
            out(r, "</div>");
        }
        out(r, "<div class=\"bar\">");
        button_form(r, F("/clock/entry?n=%u&do=remove", (unsigned)no), "Remove entry",
                    "Remove this time clock entry?", "danger");
        out(r, "</div><p><a href=\"/clock\">Back to the time clock</a></p>");
        page_end(r);
        wt_db_close(&db);
        return;
    }
    const char *what = PV(r, "do", "save");
    wt_status st = WT_OK;
    const char *msg = "Saved.";
    if (strcmp(what, "labour") == 0) {
        st = wt_db_clock_to_labour(&db, no);
        msg = "The time is on the ticket.";
    } else {
        if (!need_setup(r, &db, WT_AREA_TIMECLOCK))
            return;
        if (strcmp(what, "remove") == 0) {
            st = wt_db_remove_clock(&db, no);
            if (st == WT_OK && db_commit(r, &db)) {
                redirect(r, "/clock?msg=%s", U("Removed the entry."));
                return;
            }
        } else {
            wt_clock c = *k;
            bool ok = parse_uint(P(r, "emp"), &c.employee) &&
                      SETF(r, "The ticket", c.ticket_no, PV(r, "ticket", "")) &&
                      SETF(r, "The type of labour", c.labour, PV(r, "labour", "")) &&
                      parse_money(r, "The rate", P(r, "rate"), &c.rate, true) &&
                      parse_date(r, "Clocked on", P(r, "ondate"), &c.on_date, true) &&
                      parse_time(r, "Clocked on at", P(r, "ontime"), &c.on_time, true) &&
                      parse_date(r, "Clocked off", P(r, "offdate"), &c.off_date, false) &&
                      parse_time(r, "Clocked off at", P(r, "offtime"), &c.off_time, false);
            if (ok && wt_date_is_set(c.off_date) && c.off_time < 0)
                c.off_time = wt_time_now();
            if (ok && !wt_date_is_set(c.off_date))
                c.off_time = -1;
            if (!ok) {
                wt_db_close(&db);
                web_error_page(r, 400, "%s", r->err ? r->err : "A value isn't valid.");
                return;
            }
            st = wt_db_update_clock(&db, &c);
        }
    }
    if (st != WT_OK) {
        wt_db_close(&db);
        web_error_page(r, 400, "That couldn't be done: %s",
                       st == WT_ERR_CONFLICT ? "the time is already on the ticket, or the ticket "
                                               "is closed."
                       : st == WT_ERR_INVALID ? "it would end before it starts, or no time was "
                                                "worked."
                       : st == WT_ERR_DUPLICATE ? "that employee is already clocked on, or the "
                                                  "time is already on the ticket."
                                                : status_text(st));
        return;
    }
    if (db_commit(r, &db))
        redirect(r, "/clock/entry?n=%u&msg=%s", (unsigned)no, U(msg));
}
