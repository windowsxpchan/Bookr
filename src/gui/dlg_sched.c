/* Bookr GUI - the work scheduler: a day's grid of employees against
 * time, booking work against tickets, employees, holidays and breaks, and
 * the printed worksheet.
 *
 * Colours in the grid follow the original: blue = free, red = a ticket in
 * progress, green = completed, grey = closed, yellow = work not on a
 * ticket. Days off, holidays and breaks are shaded and labelled. An arrow
 * at the end of a block means more work is booked on that ticket on a later
 * day. F10 and F12 go to the previous and next day. */
#include "gui.h"

#include "invoice.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================ helpers */

static void hhmm(int m, char out[6])
{
    if (m >= WT_DAY_MINUTES)
        memcpy(out, "24:00", 6);
    else
        wt_time_format(m, out);
}

static const char *emp_name(uint32_t n)
{
    if (!n)
        return TR("Everyone");
    const wt_employee *e = wt_db_employee(&g_app.snap, n);
    return e ? e->name : "?";
}

/* Fill a combo with the employees (item data = number); everyone_first adds
 * "Everyone" (0) at the top. Selects sel, or the first. */
static void fill_employees(HWND dlg, int id, bool everyone_first, uint32_t sel)
{
    HWND c = GetDlgItem(dlg, id);
    SendMessageW(c, CB_RESETCONTENT, 0, 0);
    int pick = 0;
    if (everyone_first) {
        int i = (int)SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)trw(L"Everyone (the shop)"));
        SendMessageW(c, CB_SETITEMDATA, (WPARAM)i, 0);
    }
    for (size_t k = 0; k < g_app.snap.nemployees; k++) {
        const wt_employee *e = &g_app.snap.employees[k];
        wchar_t *w = ui_wide(e->name);
        int i = (int)SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
        SendMessageW(c, CB_SETITEMDATA, (WPARAM)i, e->number);
        if (e->number == sel)
            pick = i;
    }
    SendMessageW(c, CB_SETCURSEL, (WPARAM)pick, 0);
}

/* Time boxes show hours and minutes, without seconds. */
static void hm_format(HWND dlg, const int *ids, int n)
{
    for (int i = 0; i < n; i++)
        SendDlgItemMessageW(dlg, ids[i], DTM_SETFORMATW, 0, (LPARAM)L"HH:mm");
}

static uint32_t combo_data(HWND dlg, int id)
{
    LRESULT i = SendDlgItemMessageW(dlg, id, CB_GETCURSEL, 0, 0);
    if (i == CB_ERR)
        return 0;
    return (uint32_t)SendDlgItemMessageW(dlg, id, CB_GETITEMDATA, (WPARAM)i, 0);
}

static bool need_employees(HWND owner)
{
    if (g_app.snap.nemployees)
        return true;
    ui_msg(owner, MB_ICONINFORMATION,
           TR("Add your employees first: Scheduler > Employees, or the Employees button."));
    return false;
}

/* ================================================================ booking */

typedef struct {
    uint32_t number;     /* 0 = new */
    uint32_t employee;
    wt_date date;
    int start, end;
    char ticket[WT_TICKET_NO_LEN + 1];
    bool changed;
} period_form;

/* Tickets in the combo: "(none)" then the open ones, newest first; item data
 * is the ticket's index in the snapshot + 1. */
static void fill_tickets(HWND dlg, const char *sel)
{
    HWND c = GetDlgItem(dlg, IDC_P_TICKET);
    SendMessageW(c, CB_RESETCONTENT, 0, 0);
    int i = (int)SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)trw(L"(no ticket)"));
    SendMessageW(c, CB_SETITEMDATA, (WPARAM)i, 0);
    int pick = 0;
    for (size_t k = g_app.snap.ntickets; k-- > 0;) {
        const wt_ticket *t = &g_app.snap.tickets[k];
        bool selected = sel && strcmp(t->number, sel) == 0;
        if (t->closed && !selected)
            continue;
        const wt_customer *cu = wt_db_customer(&g_app.snap, t->customer_no);
        char line[200];
        snprintf(line, sizeof line, "%s  %s - %s", t->number, cu ? cu->name : TR("Walk-in"),
                 t->description);
        wchar_t *w = ui_wide(line);
        i = (int)SendMessageW(c, CB_INSERTSTRING, (WPARAM)-1, (LPARAM)w);
        free(w);
        SendMessageW(c, CB_SETITEMDATA, (WPARAM)i, (LPARAM)(k + 1));
        if (selected)
            pick = i;
    }
    SendMessageW(c, CB_SETCURSEL, (WPARAM)pick, 0);
}

static const char *chosen_ticket(HWND dlg)
{
    uint32_t k = combo_data(dlg, IDC_P_TICKET);
    return k && k <= g_app.snap.ntickets ? g_app.snap.tickets[k - 1].number : "";
}

static void period_buttons(HWND dlg, const period_form *f)
{
    bool has_ticket = chosen_ticket(dlg)[0] != 0;
    ui_enable(dlg, IDC_P_LABOUR, has_ticket);
    if (!has_ticket)
        ui_set_check(dlg, IDC_P_LABOUR, false);
    ui_enable(dlg, IDC_P_OPEN, has_ticket);
    ui_enable(dlg, IDC_P_ADD_LABOUR, f->number && has_ticket);
}

/* Read the form into p; false (with a message) if something is wrong. */
static bool read_period(HWND dlg, wt_period *p)
{
    p->employee = combo_data(dlg, IDC_P_EMPLOYEE);
    p->date = ui_get_date(dlg, IDC_P_DATE);
    p->start = ui_get_time(dlg, IDC_P_START);
    p->end = ui_get_time(dlg, IDC_P_END);
    if (p->end == 0)
        p->end = WT_DAY_MINUTES; /* 00:00 = midnight */
    WT_SET(p->ticket_no, chosen_ticket(dlg));
    if (!ui_get_text(dlg, IDC_P_NOTES, p->notes, sizeof p->notes, "Work / notes"))
        return false;
    if (p->start < 0 || p->end <= p->start) {
        ui_msg(dlg, MB_ICONWARNING, TR("The work must end after it starts."));
        SetFocus(GetDlgItem(dlg, IDC_P_END));
        return false;
    }
    return true;
}

/* Save the booking: false keeps the form open. */
static bool save_period(HWND dlg, period_form *f)
{
    wt_period p = {0};
    if (!read_period(dlg, &p))
        return false;
    bool labour = ui_get_check(dlg, IDC_P_LABOUR);
    wt_db db;
    if (!app_begin(&db))
        return false;
    wt_status st;
    char why[160] = "";
    if (f->number) {
        p.number = f->number;
        st = wt_db_update_period(&db, &p);
    } else {
        st = wt_db_add_period(&db, &p);
    }
    if (st == WT_ERR_CONFLICT &&
        !wt_db_unavailable(&db, p.employee, p.date, p.start, p.end, f->number, why))
        WT_SET(why, "That time is not free.");
    if (st == WT_OK && labour)
        st = wt_db_period_to_labour(&db, p.number);
    if (st != WT_OK) {
        app_abort(&db); /* release the folder before any message */
        if (why[0])
            ui_msg(dlg, MB_ICONWARNING, "%s", why);
        else if (st == WT_ERR_NOT_FOUND)
            ui_msg(dlg, MB_ICONWARNING, TR("That employee or ticket no longer exists."));
        else
            ui_error(dlg, TR("Booking the work failed"), st);
        return false;
    }
    if (!app_commit(&db))
        return false;
    f->changed = true;
    return true;
}

static INT_PTR CALLBACK period_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    period_form *f = (period_form *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        f = (period_form *)lp;
        const wt_period *p = f->number ? wt_db_period(&g_app.snap, f->number) : NULL;
        if (p) {
            f->employee = p->employee;
            f->date = p->date;
            f->start = p->start;
            f->end = p->end;
            WT_SET(f->ticket, p->ticket_no);
            ui_set_text(dlg, IDC_P_NOTES, p->notes);
        }
        ui_set_window_text(dlg, p ? TR("Booked work") : TR("Book work"));
        fill_employees(dlg, IDC_P_EMPLOYEE, false, f->employee);
        ui_set_date(dlg, IDC_P_DATE, f->date);
        ui_set_time(dlg, IDC_P_START, f->start);
        ui_set_time(dlg, IDC_P_END, f->end % WT_DAY_MINUTES);
        static const int times[] = {IDC_P_START, IDC_P_END};
        hm_format(dlg, times, 2);
        fill_tickets(dlg, f->ticket);
        SendDlgItemMessageW(dlg, IDC_P_NOTES, EM_SETLIMITTEXT, 80, 0);
        ui_show(dlg, IDC_P_DELETE, p != NULL);
        ui_show(dlg, IDC_P_ADD_LABOUR, p != NULL);
        ui_show(dlg, IDC_P_LABOUR, p == NULL);
        period_buttons(dlg, f);
        SetFocus(GetDlgItem(dlg, IDC_P_TICKET));
        return FALSE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_P_TICKET:
            if (HIWORD(wp) == CBN_SELCHANGE)
                period_buttons(dlg, f);
            break;
        case IDC_P_NEW_TICKET: {
            size_t before = g_app.snap.ntickets;
            if (dlg_new_ticket(dlg))
                f->changed = true;
            /* a ticket made just now goes straight into the booking */
            char newest[WT_TICKET_NO_LEN + 1] = "";
            if (g_app.snap.ntickets > before)
                WT_SET(newest, g_app.snap.tickets[g_app.snap.ntickets - 1].number);
            fill_tickets(dlg, newest[0] ? newest : chosen_ticket(dlg));
            period_buttons(dlg, f);
            break;
        }
        case IDC_P_OPEN: {
            char no[WT_TICKET_NO_LEN + 1];
            WT_SET(no, chosen_ticket(dlg));
            if (no[0] && dlg_ticket(dlg, no))
                f->changed = true;
            fill_tickets(dlg, no);
            break;
        }
        case IDC_P_ADD_LABOUR: {
            if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION,
                       TR("Add this time to ticket %s as labour, at the standard rate?"),
                       chosen_ticket(dlg)) != IDYES)
                break;
            wt_db db;
            if (!app_begin(&db))
                break;
            wt_status st = wt_db_period_to_labour(&db, f->number);
            if (st != WT_OK) {
                app_abort(&db);
                if (st == WT_ERR_CONFLICT)
                    ui_msg(dlg, MB_ICONWARNING, TR("The ticket is closed."));
                else
                    ui_error(dlg, TR("Adding the labour failed"), st);
            } else if (app_commit(&db)) {
                f->changed = true;
                ui_msg(dlg, MB_ICONINFORMATION, TR("Added to the ticket as labour."));
            }
            break;
        }
        case IDC_P_DELETE: {
            if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION, TR("Remove this booked work?")) != IDYES)
                break;
            wt_db db;
            if (!app_begin(&db))
                break;
            wt_db_remove_period(&db, f->number);
            if (app_commit(&db))
                f->changed = true;
            EndDialog(dlg, IDOK);
            break;
        }
        case IDOK:
            if (save_period(dlg, f))
                EndDialog(dlg, IDOK);
            break;
        case IDCANCEL: EndDialog(dlg, IDCANCEL); break;
        }
        return TRUE;
    }
    return FALSE;
}

static bool book(HWND owner, uint32_t number, uint32_t employee, wt_date date, int start)
{
    if (!number && !need_employees(owner))
        return false;
    const wt_settings *s = &g_app.snap.settings;
    period_form f = {0};
    f.number = number;
    f.employee = employee;
    f.date = date;
    f.start = start >= 0 ? start : s->day_start;
    f.end = f.start + 60 > s->day_end ? s->day_end : f.start + 60;
    if (f.end <= f.start)
        f.end = f.start + s->slot_minutes;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_PERIOD), owner, period_proc, (LPARAM)&f);
    return f.changed;
}

/* ============================================================== worksheet */

typedef struct {
    uint32_t employee;
    wt_date date;
    bool details;
} sheet_args;

static wt_status write_sheet(const void *arg, const char *path)
{
    const sheet_args *a = arg;
    return wt_worksheet_write(&g_app.snap, a->employee, a->date, a->details, path);
}

static INT_PTR CALLBACK sheet_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    sheet_args *a = (sheet_args *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        a = (sheet_args *)lp;
        fill_employees(dlg, IDC_P_EMPLOYEE, false, a->employee);
        ui_set_date(dlg, IDC_P_DATE, a->date);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            a->employee = combo_data(dlg, IDC_P_EMPLOYEE);
            a->date = ui_get_date(dlg, IDC_P_DATE);
            a->details = ui_get_check(dlg, IDC_W_DETAILS);
            EndDialog(dlg, IDOK);
        } else if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        }
        return TRUE;
    }
    return FALSE;
}

void dlg_worksheet(HWND owner, uint32_t employee, wt_date date)
{
    if (!need_employees(owner))
        return;
    sheet_args a = {employee, wt_date_is_set(date) ? date : wt_date_today(), false};
    if (DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_WORKSHEET), owner, sheet_proc,
                        (LPARAM)&a) != IDOK)
        return;
    char ds[11], name[64];
    wt_date_format(a.date, ds);
    snprintf(name, sizeof name, "worksheet-%u-%s.html", (unsigned)a.employee, ds);
    ui_make_page(owner, "worksheets", name, write_sheet, &a);
}

/* ============================================================== employees */

typedef struct {
    uint32_t number; /* 0 = new */
    bool changed;
} emp_form;

static INT_PTR CALLBACK employee_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    emp_form *f = (emp_form *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        f = (emp_form *)lp;
        const wt_employee *e = f->number ? wt_db_employee(&g_app.snap, f->number) : NULL;
        ui_set_window_text(dlg, e ? TR("Edit employee") : TR("New employee"));
        SendDlgItemMessageW(dlg, IDC_E_NAME, EM_SETLIMITTEXT, 30, 0);
        if (e) {
            ui_set_text(dlg, IDC_E_NAME, e->name);
            ui_set_money(dlg, IDC_E_COMMISSION, e->commission_bp);
            for (int d = 0; d < 7; d++)
                ui_set_check(dlg, IDC_E_OFF0 + d, (e->off_days >> d) & 1);
        } else {
            ui_set_check(dlg, IDC_E_OFF0 + 6, true); /* Sundays off to start with */
        }
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        } else if (LOWORD(wp) == IDOK) {
            wt_employee e = {0};
            if (!ui_get_text(dlg, IDC_E_NAME, e.name, sizeof e.name, "Name") ||
                !ui_get_money(dlg, IDC_E_COMMISSION, 0, &e.commission_bp, "Commission"))
                return TRUE;
            wt_trim(e.name);
            for (int d = 0; d < 7; d++)
                if (ui_get_check(dlg, IDC_E_OFF0 + d))
                    e.off_days |= 1u << d;
            if (!e.name[0]) {
                ui_msg(dlg, MB_ICONWARNING, TR("Enter the employee's name."));
                SetFocus(GetDlgItem(dlg, IDC_E_NAME));
                return TRUE;
            }
            if (e.off_days == 0x7F) {
                ui_msg(dlg, MB_ICONWARNING, TR("An employee needs at least one working day."));
                return TRUE;
            }
            if (e.commission_bp > 10000) {
                ui_msg(dlg, MB_ICONWARNING, TR("Commission is a percentage, up to 100."));
                SetFocus(GetDlgItem(dlg, IDC_E_COMMISSION));
                return TRUE;
            }
            wt_db db;
            if (!app_begin(&db))
                return TRUE;
            wt_status st;
            if (f->number) {
                e.number = f->number;
                st = wt_db_update_employee(&db, &e);
            } else {
                st = wt_db_add_employee(&db, &e);
            }
            if (st != WT_OK) {
                app_abort(&db);
                if (st == WT_ERR_DUPLICATE)
                    ui_msg(dlg, MB_ICONWARNING, TR("There is already an employee called %s."),
                           e.name);
                else
                    ui_error(dlg, TR("Saving the employee failed"), st);
                return TRUE;
            }
            if (app_commit(&db)) {
                f->changed = true;
                EndDialog(dlg, IDOK);
            }
        }
        return TRUE;
    }
    return FALSE;
}

static void fill_staff(HWND dlg)
{
    HWND lv = GetDlgItem(dlg, IDC_E_LIST);
    ListView_DeleteAllItems(lv);
    for (size_t i = 0; i < g_app.snap.nemployees; i++) {
        const wt_employee *e = &g_app.snap.employees[i];
        char com[24], days[28];
        wt_format_fixed2(e->commission_bp, com);
        strcat(com, "%");
        wt_days_format(e->off_days, days);
        const char *cells[] = {e->name, com, days[0] ? days : "-"};
        ui_lv_add(lv, e->number, cells, 3);
    }
}

static uint32_t selected_tag(HWND dlg, int id)
{
    HWND lv = GetDlgItem(dlg, id);
    int i = ui_lv_selected(lv);
    return i < 0 ? 0 : (uint32_t)ui_lv_tag(lv, i);
}

typedef struct {
    bool changed;
} list_ctx;

static bool edit_employee(HWND owner, uint32_t number)
{
    emp_form f = {number, false};
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_EMPLOYEE), owner, employee_proc,
                    (LPARAM)&f);
    return f.changed;
}

/* Save the day's hours if they were changed. */
static void save_hours(HWND dlg, list_ctx *cx)
{
    const wt_settings *s = &g_app.snap.settings;
    int start = ui_get_time(dlg, IDC_E_DAY_START);
    int end = ui_get_time(dlg, IDC_E_DAY_END);
    if (end == 0)
        end = WT_DAY_MINUTES;
    static const int slots[] = {15, 30, 60};
    LRESULT si = SendDlgItemMessageW(dlg, IDC_E_SLOT, CB_GETCURSEL, 0, 0);
    int slot = si >= 0 && si < 3 ? slots[si] : 30;
    if (start == s->day_start && end == s->day_end && slot == s->slot_minutes)
        return;
    if (end <= start) {
        ui_msg(dlg, MB_ICONWARNING, TR("The day must close after it opens; the hours were not "
                                    "changed."));
        return;
    }
    wt_db db;
    if (!app_begin(&db))
        return;
    db.settings.day_start = start;
    db.settings.day_end = end;
    db.settings.slot_minutes = slot;
    if (app_commit(&db))
        cx->changed = true;
}

static INT_PTR CALLBACK staff_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    list_ctx *cx = (list_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        static const wchar_t *const cols[] = {L"Name", L"Commission", L"Days off"};
        static const int widths[] = {250, 110, 160};
        ui_lv_setup(GetDlgItem(dlg, IDC_E_LIST), cols, widths, 3);
        fill_staff(dlg);
        const wt_settings *s = &g_app.snap.settings;
        ui_set_time(dlg, IDC_E_DAY_START, s->day_start);
        ui_set_time(dlg, IDC_E_DAY_END, s->day_end % WT_DAY_MINUTES);
        static const int times[] = {IDC_E_DAY_START, IDC_E_DAY_END};
        hm_format(dlg, times, 2);
        ui_combo_add(dlg, IDC_E_SLOT, TR("15 minutes"));
        ui_combo_add(dlg, IDC_E_SLOT, TR("30 minutes"));
        ui_combo_add(dlg, IDC_E_SLOT, TR("1 hour"));
        SendDlgItemMessageW(dlg, IDC_E_SLOT, CB_SETCURSEL,
                            s->slot_minutes == 15 ? 0 : s->slot_minutes == 60 ? 2 : 1, 0);
        return TRUE;
    }
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom == IDC_E_LIST && nm->code == NM_DBLCLK)
            PostMessageW(dlg, WM_COMMAND, IDC_E_EDIT, 0);
        return FALSE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_E_ADD:
            if (edit_employee(dlg, 0)) {
                cx->changed = true;
                fill_staff(dlg);
            }
            break;
        case IDC_E_EDIT: {
            uint32_t n = selected_tag(dlg, IDC_E_LIST);
            if (n && edit_employee(dlg, n)) {
                cx->changed = true;
                fill_staff(dlg);
            }
            break;
        }
        case IDC_E_REMOVE: {
            uint32_t n = selected_tag(dlg, IDC_E_LIST);
            if (!n || ui_msg(dlg, MB_YESNO | MB_ICONQUESTION,
                             TR("Remove %s, with their own holidays and breaks?"),
                             emp_name(n)) != IDYES)
                break;
            wt_db db;
            if (!app_begin(&db))
                break;
            wt_status st = wt_db_remove_employee(&db, n);
            if (st != WT_OK) {
                bool clocked = wt_db_employee_has_clocks(&db, n);
                app_abort(&db);
                if (st == WT_ERR_CONFLICT && clocked)
                    ui_msg(dlg, MB_ICONWARNING,
                           TR("%s has time clock entries, so they can't be removed. Their "
                           "entries are kept for the time clock reports."),
                           emp_name(n));
                else if (st == WT_ERR_CONFLICT)
                    ui_msg(dlg, MB_ICONWARNING,
                           TR("Work is booked for %s. Remove or move it in the scheduler first."),
                           emp_name(n));
                else
                    ui_error(dlg, TR("Removing the employee failed"), st);
                break;
            }
            if (app_commit(&db)) {
                cx->changed = true;
                fill_staff(dlg);
            }
            break;
        }
        case IDCANCEL:
            save_hours(dlg, cx);
            EndDialog(dlg, IDCANCEL);
            break;
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_employees(HWND owner)
{
    list_ctx cx = {false};
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_STAFF), owner, staff_proc, (LPARAM)&cx);
    return cx.changed;
}

/* ===================================================== holidays and breaks */

typedef struct {
    bool is_break;
    uint32_t number; /* 0 = new */
    bool changed;
} off_form;

static INT_PTR CALLBACK off_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    off_form *f = (off_form *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        f = (off_form *)lp;
        SendDlgItemMessageW(dlg, IDC_H_NOTE, EM_SETLIMITTEXT, 40, 0);
        wt_date today = wt_date_today();
        if (f->is_break) {
            const wt_break *b = f->number ? wt_db_break(&g_app.snap, f->number) : NULL;
            fill_employees(dlg, IDC_H_WHO, true, b ? b->employee : 0);
            ui_set_date(dlg, IDC_B_DATE, b ? b->date : (wt_date){0, 0, 0});
            ui_set_time(dlg, IDC_B_START, b ? b->start : 13 * 60);
            ui_set_time(dlg, IDC_B_END, b ? b->end % WT_DAY_MINUTES : 14 * 60);
            static const int times[] = {IDC_B_START, IDC_B_END};
            hm_format(dlg, times, 2);
            ui_set_text(dlg, IDC_H_NOTE, b ? b->description : TR("Lunch"));
        } else {
            const wt_holiday *h = f->number ? wt_db_holiday(&g_app.snap, f->number) : NULL;
            fill_employees(dlg, IDC_H_WHO, true, h ? h->employee : 0);
            ui_set_date(dlg, IDC_H_FROM, h ? h->from : today);
            ui_set_date(dlg, IDC_H_TO, h ? h->to : today);
            ui_set_text(dlg, IDC_H_NOTE, h ? h->note : "");
        }
        return TRUE;
    }
    case WM_NOTIFY: {
        /* moving "from" past "to" moves "to" along */
        NMHDR *nm = (NMHDR *)lp;
        if (!f->is_break && nm->idFrom == IDC_H_FROM && nm->code == DTN_DATETIMECHANGE) {
            wt_date from = ui_get_date(dlg, IDC_H_FROM), to = ui_get_date(dlg, IDC_H_TO);
            if (wt_date_compare(to, from) < 0)
                ui_set_date(dlg, IDC_H_TO, from);
        }
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        } else if (LOWORD(wp) == IDOK) {
            char note[41];
            if (!ui_get_text(dlg, IDC_H_NOTE, note, sizeof note, "Note"))
                return TRUE;
            uint32_t who = combo_data(dlg, IDC_H_WHO);
            wt_db db;
            wt_status st;
            if (f->is_break) {
                wt_break b = {0};
                b.number = f->number;
                b.employee = who;
                b.date = ui_get_date(dlg, IDC_B_DATE);
                b.start = ui_get_time(dlg, IDC_B_START);
                b.end = ui_get_time(dlg, IDC_B_END);
                if (b.end == 0)
                    b.end = WT_DAY_MINUTES;
                WT_SET(b.description, note);
                if (b.end <= b.start) {
                    ui_msg(dlg, MB_ICONWARNING, TR("The break must end after it starts."));
                    return TRUE;
                }
                if (!app_begin(&db))
                    return TRUE;
                st = f->number ? wt_db_update_break(&db, &b) : wt_db_add_break(&db, &b);
            } else {
                wt_holiday h = {0};
                h.number = f->number;
                h.employee = who;
                h.from = ui_get_date(dlg, IDC_H_FROM);
                h.to = ui_get_date(dlg, IDC_H_TO);
                WT_SET(h.note, note);
                if (wt_date_compare(h.to, h.from) < 0) {
                    ui_msg(dlg, MB_ICONWARNING, TR("The holiday must end on or after its first day."));
                    return TRUE;
                }
                if (!app_begin(&db))
                    return TRUE;
                st = f->number ? wt_db_update_holiday(&db, &h) : wt_db_add_holiday(&db, &h);
            }
            if (st != WT_OK) {
                app_abort(&db);
                ui_error(dlg, TR("Saving failed"), st);
                return TRUE;
            }
            if (app_commit(&db)) {
                f->changed = true;
                EndDialog(dlg, IDOK);
            }
        }
        return TRUE;
    }
    return FALSE;
}

static void fill_timeoff(HWND dlg)
{
    HWND lv = GetDlgItem(dlg, IDC_H_LIST);
    ListView_DeleteAllItems(lv);
    for (size_t i = 0; i < g_app.snap.nholidays; i++) {
        const wt_holiday *h = &g_app.snap.holidays[i];
        char from[11], to[11];
        wt_date_format(h->from, from);
        wt_date_format(h->to, to);
        const char *cells[] = {emp_name(h->employee), from, to, h->note};
        ui_lv_add(lv, h->number, cells, 4);
    }
    lv = GetDlgItem(dlg, IDC_B_LIST);
    ListView_DeleteAllItems(lv);
    for (size_t i = 0; i < g_app.snap.nbreaks; i++) {
        const wt_break *b = &g_app.snap.breaks[i];
        char day[32], s[6], e[6], times[16];
        if (wt_date_is_set(b->date))
            wt_date_format(b->date, day);
        else
            WT_SET(day, TR("Every day"));
        hhmm(b->start, s);
        hhmm(b->end, e);
        snprintf(times, sizeof times, "%s-%s", s, e);
        const char *cells[] = {emp_name(b->employee), day, times, b->description};
        ui_lv_add(lv, b->number, cells, 4);
    }
}

static bool edit_off(HWND owner, bool is_break, uint32_t number)
{
    off_form f = {is_break, number, false};
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(is_break ? IDD_BREAK : IDD_HOLIDAY), owner,
                    off_proc, (LPARAM)&f);
    return f.changed;
}

static INT_PTR CALLBACK timeoff_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    list_ctx *cx = (list_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        static const wchar_t *const hcols[] = {L"Who", L"From", L"To", L"Note"};
        static const int hw[] = {160, 100, 100, 220};
        static const wchar_t *const bcols[] = {L"Who", L"Day", L"Time", L"Description"};
        static const int bw[] = {160, 100, 100, 220};
        ui_lv_setup(GetDlgItem(dlg, IDC_H_LIST), hcols, hw, 4);
        ui_lv_setup(GetDlgItem(dlg, IDC_B_LIST), bcols, bw, 4);
        fill_timeoff(dlg);
        return TRUE;
    }
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->code == NM_DBLCLK && nm->idFrom == IDC_H_LIST)
            PostMessageW(dlg, WM_COMMAND, IDC_H_EDIT, 0);
        else if (nm->code == NM_DBLCLK && nm->idFrom == IDC_B_LIST)
            PostMessageW(dlg, WM_COMMAND, IDC_B_EDIT, 0);
        return FALSE;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        bool is_break = id == IDC_B_ADD || id == IDC_B_EDIT || id == IDC_B_REMOVE;
        uint32_t sel = selected_tag(dlg, is_break ? IDC_B_LIST : IDC_H_LIST);
        bool changed = false;
        switch (id) {
        case IDC_H_ADD:
        case IDC_B_ADD: changed = edit_off(dlg, is_break, 0); break;
        case IDC_H_EDIT:
        case IDC_B_EDIT: changed = sel && edit_off(dlg, is_break, sel); break;
        case IDC_H_REMOVE:
        case IDC_B_REMOVE: {
            if (!sel || ui_msg(dlg, MB_YESNO | MB_ICONQUESTION, TR("Remove this %s?"),
                               is_break ? "break" : "holiday") != IDYES)
                break;
            wt_db db;
            if (!app_begin(&db))
                break;
            if (is_break)
                wt_db_remove_break(&db, sel);
            else
                wt_db_remove_holiday(&db, sel);
            changed = app_commit(&db);
            break;
        }
        case IDCANCEL: EndDialog(dlg, IDCANCEL); break;
        }
        if (changed) {
            cx->changed = true;
            fill_timeoff(dlg);
        }
        return TRUE;
    }
    }
    return FALSE;
}

bool dlg_timeoff(HWND owner)
{
    list_ctx cx = {false};
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_TIMEOFF), owner, timeoff_proc,
                    (LPARAM)&cx);
    return cx.changed;
}

/* ================================================================== grid */

static struct {
    HWND dlg, grid;
    wt_date date;
    int top;       /* first employee row shown (scrolling) */
    bool changed;
} S;

static COLORREF mix(COLORREF a, COLORREF b, int pct_b)
{
    return RGB((GetRValue(a) * (100 - pct_b) + GetRValue(b) * pct_b) / 100,
               (GetGValue(a) * (100 - pct_b) + GetGValue(b) * pct_b) / 100,
               (GetBValue(a) * (100 - pct_b) + GetBValue(b) * pct_b) / 100);
}

typedef enum { G_FREE, G_OFF, G_ONGOING, G_COMPLETE, G_CLOSED, G_OTHER } grid_colour;

static COLORREF gcol(grid_colour c)
{
    bool dark = theme_dark();
    switch (c) {
    case G_FREE: return dark ? RGB(36, 52, 82) : RGB(206, 224, 250);
    case G_OFF: return dark ? RGB(52, 52, 52) : RGB(214, 214, 214);
    case G_ONGOING: return dark ? RGB(170, 58, 58) : RGB(236, 116, 112);
    case G_COMPLETE: return dark ? RGB(46, 130, 70) : RGB(124, 204, 136);
    case G_CLOSED: return dark ? RGB(105, 105, 105) : RGB(168, 168, 168);
    case G_OTHER: return dark ? RGB(176, 148, 36) : RGB(244, 214, 100);
    }
    return 0;
}

typedef struct {
    int names, header, row, slot_w;
    int nslots;
    RECT rc;
} geometry;

static void measure(geometry *g)
{
    const wt_settings *s = &g_app.snap.settings;
    GetClientRect(S.grid, &g->rc);
    g->names = ui_scale(S.grid, 120);
    g->header = ui_scale(S.grid, 22);
    g->row = ui_scale(S.grid, 38);
    int span = s->day_end - s->day_start;
    int slot = s->slot_minutes > 0 ? s->slot_minutes : 30;
    g->nslots = span > 0 ? (span + slot - 1) / slot : 1;
    g->slot_w = (g->rc.right - g->names) / g->nslots;
    if (g->slot_w < 4)
        g->slot_w = 4;
}

static int x_of(const geometry *g, int minute)
{
    const wt_settings *s = &g_app.snap.settings;
    int slot = s->slot_minutes > 0 ? s->slot_minutes : 30;
    return g->names + MulDiv(minute - s->day_start, g->slot_w, slot);
}

static int visible_rows(const geometry *g)
{
    int n = (g->rc.bottom - g->header) / g->row;
    return n < 1 ? 1 : n;
}

static void update_scroll(void)
{
    geometry g;
    measure(&g);
    int rows = (int)g_app.snap.nemployees, page = visible_rows(&g);
    if (S.top > rows - page)
        S.top = rows - page;
    if (S.top < 0)
        S.top = 0;
    SCROLLINFO si = {0};
    si.cbSize = sizeof si;
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = rows > 0 ? rows - 1 : 0;
    si.nPage = (UINT)page;
    si.nPos = S.top;
    SetScrollInfo(S.grid, SB_VERT, &si, TRUE);
}

/* Why the whole day is off for this employee ("" if it is not). */
static bool day_off(const wt_employee *e, wt_date date, char why[64])
{
    int wd = wt_date_weekday(date);
    if (e->off_days & (1u << wd)) {
        snprintf(why, 64, "%s", TR("Day off"));
        return true;
    }
    for (size_t i = 0; i < g_app.snap.nholidays; i++) {
        const wt_holiday *h = &g_app.snap.holidays[i];
        if ((h->employee == 0 || h->employee == e->number) &&
            wt_date_compare(date, h->from) >= 0 && wt_date_compare(date, h->to) <= 0) {
            snprintf(why, 64, "%s%s%s", h->employee ? TR("Holiday") : TR("Shop closed"),
                     h->note[0] ? ": " : "", h->note);
            return true;
        }
    }
    return false;
}

static void draw_text_in(HDC dc, const char *s, RECT r, UINT flags)
{
    wchar_t *w = ui_wide(s);
    DrawTextW(dc, w, -1, &r, flags | DT_NOPREFIX | DT_END_ELLIPSIS);
    free(w);
}

static void fill(HDC dc, const RECT *r, COLORREF c)
{
    SetBkColor(dc, c);
    ExtTextOutW(dc, 0, 0, ETO_OPAQUE, r, NULL, 0, NULL);
}

static void paint_grid(HDC dc)
{
    const wt_settings *s = &g_app.snap.settings;
    geometry g;
    measure(&g);
    fill(dc, &g.rc, theme_colour(TC_FIELD));
    HFONT font = (HFONT)SendMessageW(S.dlg, WM_GETFONT, 0, 0);
    HFONT old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    COLORREF text = theme_colour(TC_TEXT), line = theme_colour(TC_BORDER);
    HPEN pen = CreatePen(PS_SOLID, 1, line), oldpen = SelectObject(dc, pen);
    int right = x_of(&g, s->day_end);
    if (right > g.rc.right)
        right = g.rc.right;

    /* header: a label at each hour */
    SetTextColor(dc, text);
    for (int m = s->day_start; m <= s->day_end; m += s->slot_minutes) {
        int x = x_of(&g, m);
        if (m % 60 == 0 && m < s->day_end) {
            char t[6];
            hhmm(m, t);
            RECT r = {x + 3, 0, x + 60, g.header};
            draw_text_in(dc, t, r, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        MoveToEx(dc, x, m % 60 == 0 ? 0 : g.header / 2, NULL);
        LineTo(dc, x, g.header);
    }
    MoveToEx(dc, 0, g.header - 1, NULL);
    LineTo(dc, right, g.header - 1);

    int page = visible_rows(&g);
    for (int row = 0; row < page + 1 && S.top + row < (int)g_app.snap.nemployees; row++) {
        const wt_employee *e = &g_app.snap.employees[S.top + row];
        int y = g.header + row * g.row;
        RECT name = {4, y, g.names - 4, y + g.row};
        SetTextColor(dc, text);
        draw_text_in(dc, e->name, name, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        char why[64];
        RECT band = {g.names, y + 1, right, y + g.row - 1};
        if (day_off(e, S.date, why)) {
            fill(dc, &band, gcol(G_OFF));
            SetTextColor(dc, theme_colour(TC_DIM));
            draw_text_in(dc, why, band, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else {
            /* free slots, then breaks over them */
            fill(dc, &band, gcol(G_FREE));
            for (int m = s->day_start + s->slot_minutes; m < s->day_end; m += s->slot_minutes) {
                RECT tick = {x_of(&g, m), y + 1, x_of(&g, m) + 1, y + g.row - 1};
                fill(dc, &tick, mix(gcol(G_FREE), theme_colour(TC_FIELD), 40));
            }
            for (size_t i = 0; i < g_app.snap.nbreaks; i++) {
                const wt_break *b = &g_app.snap.breaks[i];
                if ((b->employee && b->employee != e->number) ||
                    (wt_date_is_set(b->date) && wt_date_compare(b->date, S.date) != 0))
                    continue;
                RECT r = {x_of(&g, b->start), y + 1, x_of(&g, b->end), y + g.row - 1};
                if (r.left < g.names)
                    r.left = g.names;
                if (r.right > right)
                    r.right = right;
                if (r.right <= r.left)
                    continue;
                fill(dc, &r, gcol(G_OFF));
                SetTextColor(dc, theme_colour(TC_DIM));
                draw_text_in(dc, b->description[0] ? b->description : TR("Break"), r,
                             DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
        }
        /* booked work (shown even on a day that became a holiday later) */
        for (size_t i = 0; i < g_app.snap.nperiods; i++) {
            const wt_period *p = &g_app.snap.periods[i];
            if (p->employee != e->number || wt_date_compare(p->date, S.date) != 0)
                continue;
            RECT r = {x_of(&g, p->start) + 1, y + 3, x_of(&g, p->end) - 1, y + g.row - 3};
            if (r.left < g.names)
                r.left = g.names;
            if (r.right > right)
                r.right = right;
            if (r.right <= r.left)
                continue;
            const wt_ticket *t = p->ticket_no[0] ? wt_db_ticket(&g_app.snap, p->ticket_no) : NULL;
            grid_colour c = G_OTHER;
            if (t)
                c = t->closed ? G_CLOSED : t->completed ? G_COMPLETE : G_ONGOING;
            COLORREF bg = gcol(c);
            HBRUSH br = CreateSolidBrush(bg);
            HPEN edge = CreatePen(PS_SOLID, 1, mix(bg, RGB(0, 0, 0), 35));
            HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, edge);
            int round = ui_scale(S.grid, 6);
            RoundRect(dc, r.left, r.top, r.right, r.bottom, round, round);
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(br);
            DeleteObject(edge);
            char label[200];
            const wt_customer *cu = t ? wt_db_customer(&g_app.snap, t->customer_no) : NULL;
            if (t)
                snprintf(label, sizeof label, "%s %s\n%s", t->number, cu ? cu->name : "",
                         p->notes[0] ? p->notes : t->description);
            else
                snprintf(label, sizeof label, "%s", p->notes[0] ? p->notes : TR("Work"));
            bool later = t && wt_db_ticket_has_later_work(&g_app.snap, t->number, S.date);
            RECT tr = r;
            InflateRect(&tr, -4, -2);
            if (later)
                tr.right -= ui_scale(S.grid, 12);
            SetTextColor(dc, theme_text_on(bg));
            {
                /* number and customer, then the notes or fault: one line each */
                TEXTMETRICW tm;
                GetTextMetricsW(dc, &tm);
                char *second = strchr(label, '\n');
                if (second)
                    *second++ = '\0';
                RECT l1 = tr;
                l1.bottom = l1.top + tm.tmHeight;
                draw_text_in(dc, label, l1, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
                if (second && tr.bottom - l1.bottom >= tm.tmAscent) {
                    RECT l2 = tr;
                    l2.top = l1.bottom;
                    l2.bottom = l2.top + tm.tmHeight;
                    draw_text_in(dc, second, l2, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
                }
            }
            if (later) {
                RECT ar = {r.right - ui_scale(S.grid, 14), r.top, r.right - 2, r.bottom};
                DrawTextW(dc, L"\x25B6", 1, &ar, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
        }
        MoveToEx(dc, 0, y + g.row - 1, NULL);
        LineTo(dc, right, y + g.row - 1);
    }
    if (!g_app.snap.nemployees) {
        RECT r = g.rc;
        r.top = g.header;
        SetTextColor(dc, theme_colour(TC_DIM));
        DrawTextW(dc, trw(L"No employees yet: press Employees... to add them."), -1, &r,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    /* now, on today's page */
    wt_date today = wt_date_today();
    if (wt_date_compare(today, S.date) == 0) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        int now = st.wHour * 60 + st.wMinute;
        if (now >= s->day_start && now <= s->day_end) {
            RECT nr = {x_of(&g, now), 0, x_of(&g, now) + ui_scale(S.grid, 2), g.rc.bottom};
            fill(dc, &nr, RGB(230, 60, 60));
        }
    }
    SelectObject(dc, oldpen);
    DeleteObject(pen);
    SelectObject(dc, old);
}

/* What is under a point: an employee (index) and either booked work or a
 * time. Returns false off the employee rows. */
static bool hit(int x, int y, size_t *emp, uint32_t *period, int *minute)
{
    const wt_settings *s = &g_app.snap.settings;
    geometry g;
    measure(&g);
    if (y < g.header)
        return false;
    int row = S.top + (y - g.header) / g.row;
    if (row < 0 || row >= (int)g_app.snap.nemployees)
        return false;
    *emp = (size_t)row;
    *period = 0;
    *minute = -1;
    if (x < g.names)
        return true;
    int m = s->day_start + MulDiv(x - g.names, s->slot_minutes, g.slot_w);
    if (m >= s->day_end)
        return true;
    uint32_t en = g_app.snap.employees[row].number;
    for (size_t i = 0; i < g_app.snap.nperiods; i++) {
        const wt_period *p = &g_app.snap.periods[i];
        if (p->employee == en && wt_date_compare(p->date, S.date) == 0 && m >= p->start &&
            m < p->end)
            *period = p->number;
    }
    *minute = m - (m - s->day_start) % s->slot_minutes;
    return true;
}

static void show_week(HWND owner, uint32_t employee);
static void set_day(wt_date d);
static void refresh(void);

static LRESULT CALLBACK grid_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        RECT rc;
        GetClientRect(w, &rc);
        /* paint off screen, then copy: no flicker */
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ ob = SelectObject(mem, bmp);
        if (S.grid)
            paint_grid(mem);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_SIZE:
        if (S.grid)
            update_scroll();
        return 0;
    case WM_VSCROLL: {
        geometry g;
        measure(&g);
        int page = visible_rows(&g), top = S.top;
        switch (LOWORD(wp)) {
        case SB_LINEUP: top--; break;
        case SB_LINEDOWN: top++; break;
        case SB_PAGEUP: top -= page; break;
        case SB_PAGEDOWN: top += page; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: top = HIWORD(wp); break;
        }
        S.top = top;
        update_scroll();
        InvalidateRect(w, NULL, FALSE);
        return 0;
    }
    case WM_MOUSEWHEEL:
        S.top -= GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA;
        update_scroll();
        InvalidateRect(w, NULL, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        SetFocus(w);
        size_t emp;
        uint32_t period;
        int minute;
        if (!hit((short)LOWORD(lp), (short)HIWORD(lp), &emp, &period, &minute))
            return 0;
        uint32_t en = g_app.snap.employees[emp].number;
        bool changed = false;
        if (period)
            changed = book(S.dlg, period, 0, S.date, -1);
        else if (minute >= 0)
            changed = book(S.dlg, 0, en, S.date, minute);
        else
            show_week(S.dlg, en);
        if (changed) {
            S.changed = true;
            refresh();
        }
        return 0;
    }
    case WM_SETCURSOR: {
        POINT pt;
        GetCursorPos(&pt);
        ScreenToClient(w, &pt);
        size_t emp;
        uint32_t period;
        int minute;
        if (LOWORD(lp) == HTCLIENT && hit(pt.x, pt.y, &emp, &period, &minute)) {
            SetCursor(LoadCursorW(NULL, IDC_HAND));
            return TRUE;
        }
        break;
    }
    case WM_GETDLGCODE: return DLGC_WANTARROWS;
    case WM_KEYDOWN:
        if (wp == VK_LEFT || wp == VK_RIGHT) {
            set_day(wt_date_add_days(S.date, wp == VK_LEFT ? -1 : 1));
            return 0;
        }
        if (wp == VK_UP || wp == VK_DOWN) {
            S.top += wp == VK_UP ? -1 : 1;
            update_scroll();
            InvalidateRect(w, NULL, FALSE);
            return 0;
        }
        break;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

static void register_grid(void)
{
    static bool done;
    if (done)
        return;
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = grid_proc;
    wc.hInstance = g_app.inst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"WTSchedGrid";
    wc.style = CS_HREDRAW | CS_VREDRAW;
    done = RegisterClassW(&wc) != 0;
}

/* =============================================================== the week */

typedef struct {
    uint32_t employee;
    wt_date picked; /* the day double-clicked */
} week_ctx;

static INT_PTR CALLBACK week_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    week_ctx *cx = (week_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        cx = (week_ctx *)lp;
        HWND lv = GetDlgItem(dlg, IDC_SC_LIST);
        static const wchar_t *const cols[] = {L"Day", L"Time", L"Ticket", L"Customer", L"Work"};
        static const int widths[] = {130, 90, 80, 130, 230};
        ui_lv_setup(lv, cols, widths, 5);
        wt_date mon = wt_date_add_days(S.date, -wt_date_weekday(S.date));
        char title[120], from[11];
        wt_date_format(mon, from);
        snprintf(title, sizeof title, TR("%s: the week of %s"), emp_name(cx->employee), from);
        ui_set_window_text(dlg, title);
        const wt_employee *e = wt_db_employee(&g_app.snap, cx->employee);
        for (int d = 0; d < 7; d++) {
            wt_date day = wt_date_add_days(mon, d);
            char ds[11], label[40];
            wt_date_format(day, ds);
            snprintf(label, sizeof label, "%s %s", wt_weekday_name(d), ds);
            LPARAM tag = (LPARAM)(day.year * 10000 + day.month * 100 + day.day);
            char why[64] = "";
            bool any = false;
            if (e)
                day_off(e, day, why);
            /* the day's work, in time order */
            int last = -1;
            for (;;) {
                const wt_period *best = NULL;
                for (size_t i = 0; i < g_app.snap.nperiods; i++) {
                    const wt_period *p = &g_app.snap.periods[i];
                    if (p->employee == cx->employee && wt_date_compare(p->date, day) == 0 &&
                        p->start > last && (!best || p->start < best->start))
                        best = p;
                }
                if (!best)
                    break;
                last = best->start;
                char s[6], en[6], times[16];
                hhmm(best->start, s);
                hhmm(best->end, en);
                snprintf(times, sizeof times, "%s-%s", s, en);
                const wt_ticket *t =
                    best->ticket_no[0] ? wt_db_ticket(&g_app.snap, best->ticket_no) : NULL;
                const wt_customer *cu = t ? wt_db_customer(&g_app.snap, t->customer_no) : NULL;
                const char *cells[] = {any ? "" : label, times, best->ticket_no,
                                       cu ? cu->name : "",
                                       best->notes[0] ? best->notes : t ? t->description : ""};
                ui_lv_add(lv, tag, cells, 5);
                any = true;
            }
            if (!any) {
                const char *cells[] = {label, "", "", "", why[0] ? why : "-"};
                ui_lv_add(lv, tag, cells, 5);
            }
        }
        return TRUE;
    }
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom == IDC_SC_LIST && nm->code == NM_DBLCLK) {
            HWND lv = GetDlgItem(dlg, IDC_SC_LIST);
            int i = ui_lv_selected(lv);
            if (i >= 0) {
                long v = (long)ui_lv_tag(lv, i);
                cx->picked = (wt_date){(int)(v / 10000), (int)(v / 100 % 100), (int)(v % 100)};
                EndDialog(dlg, IDOK);
            }
        }
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDCANCEL)
            EndDialog(dlg, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

static void show_week(HWND owner, uint32_t employee)
{
    week_ctx cx = {employee, {0, 0, 0}};
    if (DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_SC_WEEK), owner, week_proc,
                        (LPARAM)&cx) == IDOK &&
        wt_date_is_set(cx.picked))
        set_day(cx.picked);
}

/* ========================================================= the scheduler */

static void set_day(wt_date d)
{
    S.date = d;
    ui_set_date(S.dlg, IDC_SC_DATE, d);
    char line[200];
    size_t booked = 0;
    for (size_t i = 0; i < g_app.snap.nperiods; i++)
        if (wt_date_compare(g_app.snap.periods[i].date, d) == 0)
            booked++;
    wt_date today = wt_date_today();
    if (wt_date_compare(d, today) == 0)
        snprintf(line, sizeof line, TR("Today, %s.  %zu booked."), wt_weekday_long(wt_date_weekday(d)),
                 booked);
    else
        snprintf(line, sizeof line, TR("%s.  %zu booked."), wt_weekday_long(wt_date_weekday(d)),
                 booked);
    ui_set_text(S.dlg, IDC_SC_DAYNAME, line);
    InvalidateRect(S.grid, NULL, FALSE);
}

static void refresh(void)
{
    update_scroll();
    set_day(S.date);
}

/* F10 and F12 while the scheduler is open (dialogs have no accelerators;
 * F10 would otherwise go to the menu). */
static HHOOK g_keyhook;

static LRESULT CALLBACK key_hook(int code, WPARAM wp, LPARAM lp)
{
    MSG *m = (MSG *)lp;
    if (code == HC_ACTION && wp == PM_REMOVE && S.dlg &&
        (m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN) &&
        (m->wParam == VK_F10 || m->wParam == VK_F12) &&
        (m->hwnd == S.dlg || IsChild(S.dlg, m->hwnd))) {
        PostMessageW(S.dlg, WM_COMMAND, m->wParam == VK_F10 ? IDC_SC_PREV : IDC_SC_NEXT, 0);
        m->message = WM_NULL;
    }
    return CallNextHookEx(g_keyhook, code, wp, lp);
}

static INT_PTR CALLBACK sched_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    switch (msg) {
    case WM_INITDIALOG:
        S.dlg = dlg;
        S.grid = GetDlgItem(dlg, IDC_SC_GRID);
        ui_set_text(dlg, IDC_SC_KEY,
                    TR("Click a free time to book work, booked work to change it, a name for "
                    "their week.   F10 / F12: previous / next day.   Red: in progress   "
                    "Green: done   Grey: closed   Yellow: no ticket   \xE2\x96\xB6 more later"));
        refresh();
        g_keyhook = SetWindowsHookExW(WH_GETMESSAGE, key_hook, NULL, GetCurrentThreadId());
        SetFocus(S.grid);
        return FALSE;
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom == IDC_SC_DATE && nm->code == DTN_DATETIMECHANGE) {
            wt_date d = ui_get_date(dlg, IDC_SC_DATE);
            if (wt_date_is_set(d) && wt_date_compare(d, S.date) != 0)
                set_day(d);
        }
        return FALSE;
    }
    case WM_COMMAND: {
        bool changed = false;
        switch (LOWORD(wp)) {
        case IDC_SC_PREV: set_day(wt_date_add_days(S.date, -1)); break;
        case IDC_SC_NEXT: set_day(wt_date_add_days(S.date, 1)); break;
        case IDC_SC_TODAY: set_day(wt_date_today()); break;
        case IDC_SC_BOOK:
            changed = book(dlg, 0, g_app.snap.nemployees ? g_app.snap.employees[S.top].number : 0,
                           S.date, -1);
            break;
        case IDC_SC_PRINT:
            dlg_worksheet(dlg, g_app.snap.nemployees ? g_app.snap.employees[S.top].number : 0,
                          S.date);
            break;
        case IDC_SC_STAFF: changed = dlg_employees(dlg); break;
        case IDC_SC_TIMEOFF: changed = dlg_timeoff(dlg); break;
        case IDCANCEL:
            if (g_keyhook)
                UnhookWindowsHookEx(g_keyhook);
            g_keyhook = NULL;
            S.dlg = NULL;
            S.grid = NULL;
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        if (changed) {
            S.changed = true;
            refresh();
        }
        return TRUE;
    }
    }
    return FALSE;
}

bool dlg_scheduler(HWND owner)
{
    register_grid();
    if (!wt_date_is_set(S.date))
        S.date = wt_date_today();
    S.top = 0;
    S.changed = false;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_SCHEDULE), owner, sched_proc, 0);
    return S.changed;
}
