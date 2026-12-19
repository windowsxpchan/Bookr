/* Bookr GUI - the employee time clock: clock an employee on to a work
 * ticket for a type of labour, clock them off when the job is done and put
 * the time on the ticket as labour; and the list of time clock entries, to
 * correct, add to a ticket or remove. */
#include "gui.h"

#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SHOW_ON, SHOW_TODAY, SHOW_WEEK, SHOW_ALL };
#define TIMER_ID 1

typedef struct {
    bool changed;
    bool showing_entry; /* the job fields show a clocked-on entry, not typing */
} clock_ctx;

static const char *emp_name(uint32_t n)
{
    const wt_employee *e = wt_db_employee(&g_app.snap, n);
    return e ? e->name : "?";
}

static uint32_t combo_data(HWND dlg, int id)
{
    LRESULT i = SendDlgItemMessageW(dlg, id, CB_GETCURSEL, 0, 0);
    if (i == CB_ERR)
        return 0;
    return (uint32_t)SendDlgItemMessageW(dlg, id, CB_GETITEMDATA, (WPARAM)i, 0);
}

/* Employees in a combo (item data = number); selects sel or the first. */
static void fill_employees(HWND dlg, int id, uint32_t sel)
{
    HWND c = GetDlgItem(dlg, id);
    SendMessageW(c, CB_RESETCONTENT, 0, 0);
    int pick = 0;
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

/* Open tickets, newest first; item data = the ticket's index + 1. */
static void fill_tickets(HWND dlg, const char *sel)
{
    HWND c = GetDlgItem(dlg, IDC_TC_TICKET);
    SendMessageW(c, CB_RESETCONTENT, 0, 0);
    int pick = -1;
    for (size_t k = g_app.snap.ntickets; k-- > 0;) {
        const wt_ticket *t = &g_app.snap.tickets[k];
        if (t->closed)
            continue;
        const wt_customer *cu = wt_db_customer(&g_app.snap, t->customer_no);
        char line[200];
        snprintf(line, sizeof line, "%s  %s - %s", t->number, cu ? cu->name : TR("Walk-in"),
                 t->description);
        wchar_t *w = ui_wide(line);
        int i = (int)SendMessageW(c, CB_INSERTSTRING, (WPARAM)-1, (LPARAM)w);
        free(w);
        SendMessageW(c, CB_SETITEMDATA, (WPARAM)i, (LPARAM)(k + 1));
        if (sel && strcmp(t->number, sel) == 0)
            pick = i;
    }
    SendMessageW(c, CB_SETCURSEL, (WPARAM)pick, 0);
}

static const char *chosen_ticket(HWND dlg)
{
    uint32_t k = combo_data(dlg, IDC_TC_TICKET);
    return k && k <= g_app.snap.ntickets ? g_app.snap.tickets[k - 1].number : "";
}

/* The status line and which buttons work, for the chosen employee. */
static void show_status(HWND dlg)
{
    uint32_t emp = combo_data(dlg, IDC_TC_EMPLOYEE);
    const wt_clock *k = emp ? wt_db_clocked_on(&g_app.snap, emp) : NULL;
    bool on = k != NULL;
    char text[300];
    if (!emp) {
        WT_SET(text, "Add your employees first: Scheduler > Employees.");
    } else if (on) {
        char t[6], dur[24], when[40];
        wt_time_format(k->on_time, t);
        wt_date today = wt_date_today();
        wt_minutes_format(wt_clock_minutes(k, today, wt_time_now()), dur);
        if (wt_date_compare(k->on_date, today) == 0) {
            snprintf(when, sizeof when, TR("%s today"), t);
        } else {
            char d[11];
            wt_date_format(k->on_date, d);
            snprintf(when, sizeof when, TR("%s on %s"), t, d);
        }
        const wt_ticket *tk = wt_db_ticket(&g_app.snap, k->ticket_no);
        snprintf(text, sizeof text, TR("%s is clocked on to ticket %s (%s) since %s: %s so far."),
                 emp_name(emp), k->ticket_no, tk ? tk->description : "?", when, dur);
    } else {
        snprintf(text, sizeof text, TR("%s is not clocked on."), emp_name(emp));
    }
    ui_set_text(dlg, IDC_TC_STATUS, text);
    /* the job fields: the one they are on, or ready for a new one */
    clock_ctx *cx = (clock_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    if (on) {
        fill_tickets(dlg, k->ticket_no);
        if (SendDlgItemMessageW(dlg, IDC_TC_TICKET, CB_GETCURSEL, 0, 0) == CB_ERR) {
            /* a ticket closed while they were on it */
            wchar_t *w = ui_wide(k->ticket_no);
            LRESULT i = SendDlgItemMessageW(dlg, IDC_TC_TICKET, CB_INSERTSTRING, 0, (LPARAM)w);
            free(w);
            SendDlgItemMessageW(dlg, IDC_TC_TICKET, CB_SETITEMDATA, (WPARAM)i, 0);
            SendDlgItemMessageW(dlg, IDC_TC_TICKET, CB_SETCURSEL, (WPARAM)i, 0);
        }
        ui_set_text(dlg, IDC_TC_LABOUR, k->labour);
        ui_set_money(dlg, IDC_TC_RATE, k->rate);
        cx->showing_entry = true;
    } else if (cx->showing_entry) {
        fill_tickets(dlg, NULL);
        ui_set_text(dlg, IDC_TC_LABOUR, TR("Labour"));
        ui_set_money(dlg, IDC_TC_RATE, g_app.snap.settings.labour_rate);
        cx->showing_entry = false;
    }
    ui_enable(dlg, IDC_TC_ON, emp && !on);
    ui_enable(dlg, IDC_TC_OFF, on);
    ui_enable(dlg, IDC_TC_TICKET, emp && !on);
    ui_enable(dlg, IDC_TC_NEW_TICKET, emp && !on);
    ui_enable(dlg, IDC_TC_LABOUR, emp && !on);
    ui_enable(dlg, IDC_TC_RATE, emp && !on);
}

static bool shown(const wt_clock *k, int show)
{
    wt_date today = wt_date_today();
    switch (show) {
    case SHOW_ON: return wt_clock_is_on(k);
    case SHOW_TODAY:
        return wt_clock_is_on(k) || wt_date_compare(k->on_date, today) == 0 ||
               wt_date_compare(k->off_date, today) == 0;
    case SHOW_WEEK:
        return wt_clock_is_on(k) ||
               wt_date_compare(k->on_date, wt_date_add_days(today, -wt_date_weekday(today))) >= 0;
    default: return true;
    }
}

static uint32_t selected_entry(HWND dlg)
{
    HWND lv = GetDlgItem(dlg, IDC_TC_LIST);
    int i = ui_lv_selected(lv);
    return i < 0 ? 0 : (uint32_t)ui_lv_tag(lv, i);
}

static void entry_buttons(HWND dlg)
{
    const wt_clock *k = wt_db_clock(&g_app.snap, selected_entry(dlg));
    ui_enable(dlg, IDC_TC_EDIT, k && !k->labour_added);
    ui_enable(dlg, IDC_TC_ADD_LABOUR, k && !k->labour_added && !wt_clock_is_on(k));
    ui_enable(dlg, IDC_TC_OPEN, k != NULL);
    ui_enable(dlg, IDC_TC_REMOVE, k != NULL);
}

/* The entries, newest first. Keeps the selection on number keep. */
static void fill_list(HWND dlg, uint32_t keep)
{
    HWND lv = GetDlgItem(dlg, IDC_TC_LIST);
    int show = (int)SendDlgItemMessageW(dlg, IDC_TC_SHOW, CB_GETCURSEL, 0, 0);
    SendMessageW(lv, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(lv);
    wt_date today = wt_date_today();
    int now = wt_time_now(), sel = -1;
    for (size_t i = g_app.snap.nclocks; i-- > 0;) {
        const wt_clock *k = &g_app.snap.clocks[i];
        if (!shown(k, show))
            continue;
        char date[11], on[6], off[20] = "", dur[24], rate[24];
        wt_date_format(k->on_date, date);
        wt_time_format(k->on_time, on);
        if (wt_clock_is_on(k)) {
            WT_SET(off, "(clocked on)");
        } else {
            wt_time_format(k->off_time, off);
            long days = wt_date_diff_days(k->on_date, k->off_date);
            if (days > 0)
                snprintf(off + 5, sizeof off - 5, " +%ldd", days);
        }
        wt_minutes_format(wt_clock_minutes(k, today, now), dur);
        wt_format_fixed2(k->rate, rate);
        const char *cells[] = {date,      on,       off,  emp_name(k->employee), k->ticket_no,
                               k->labour, dur,      rate, k->labour_added ? TR("Yes") : ""};
        int row = ui_lv_add(lv, (LPARAM)k->number, cells, 9);
        if (k->number == keep)
            sel = row;
    }
    if (sel >= 0)
        ui_lv_select(lv, sel);
    SendMessageW(lv, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(lv, NULL, TRUE);
    entry_buttons(dlg);
}

static void refresh(HWND dlg, uint32_t keep)
{
    show_status(dlg);
    fill_list(dlg, keep);
}

/* Put an entry's time on its ticket, asking first; tells the user why not
 * when it can't be. */
static void offer_labour(HWND dlg, clock_ctx *cx, uint32_t number, bool just_off)
{
    const wt_clock *k = wt_db_clock(&g_app.snap, number);
    if (!k)
        return;
    char dur[24], rate[24], who[31], tno[WT_TICKET_NO_LEN + 1];
    long minutes = wt_clock_minutes(k, k->off_date, k->off_time);
    wt_minutes_format(minutes, dur);
    wt_format_fixed2(k->rate, rate);
    WT_SET(who, emp_name(k->employee));
    WT_SET(tno, k->ticket_no);
    const wt_ticket *t = wt_db_ticket(&g_app.snap, tno);
    const char *head = just_off ? TR("clocked off after") : "worked";
    if (!t || t->closed) {
        ui_msg(dlg, MB_ICONINFORMATION,
               TR("%s %s %s on ticket %s.\n\nThe ticket is %s, so the time can't be added to it."),
               who, head, dur, tno, t ? "closed" : "gone");
        return;
    }
    if (minutes <= 0) {
        ui_msg(dlg, MB_ICONINFORMATION,
               TR("%s %s less than a minute on ticket %s, so there is no labour to add."), who,
               head, tno);
        return;
    }
    if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION,
               TR("%s %s %s on ticket %s.\n\nAdd it to the ticket as labour: %s of %s at %s an "
               "hour?"),
               who, head, dur, tno, dur, k->labour, rate) != IDYES)
        return;
    wt_db db;
    if (!app_begin(&db))
        return;
    wt_status st = wt_db_clock_to_labour(&db, number);
    if (st != WT_OK) {
        app_abort(&db);
        if (st == WT_ERR_CONFLICT)
            ui_msg(dlg, MB_ICONWARNING, TR("The ticket has been closed, so the time can't be added."));
        else if (st == WT_ERR_DUPLICATE)
            ui_msg(dlg, MB_ICONINFORMATION, TR("That time is already on the ticket."));
        else
            ui_error(dlg, TR("Adding the labour failed"), st);
        return;
    }
    if (app_commit(&db))
        cx->changed = true;
}

static void clock_on(HWND dlg, clock_ctx *cx)
{
    wt_clock k = {0};
    k.employee = combo_data(dlg, IDC_TC_EMPLOYEE);
    WT_SET(k.ticket_no, chosen_ticket(dlg));
    if (!k.ticket_no[0]) {
        ui_msg(dlg, MB_ICONINFORMATION, TR("Choose the ticket to clock on to, or make a new one."));
        SetFocus(GetDlgItem(dlg, IDC_TC_TICKET));
        return;
    }
    if (!ui_get_text(dlg, IDC_TC_LABOUR, k.labour, sizeof k.labour, "Type of labour"))
        return;
    wt_trim(k.labour);
    if (!k.labour[0]) {
        ui_msg(dlg, MB_ICONINFORMATION, TR("Type the type of labour, for example Repair."));
        SetFocus(GetDlgItem(dlg, IDC_TC_LABOUR));
        return;
    }
    if (!ui_get_money(dlg, IDC_TC_RATE, g_app.snap.settings.labour_rate, &k.rate,
                      "Rate per hour"))
        return;
    k.on_date = wt_date_today();
    k.on_time = wt_time_now();
    wt_db db;
    if (!app_begin(&db))
        return;
    wt_status st = wt_db_clock_on(&db, &k);
    if (st != WT_OK) {
        app_abort(&db); /* release the folder before any message */
        if (st == WT_ERR_DUPLICATE)
            ui_msg(dlg, MB_ICONWARNING,
                   TR("%s is already clocked on to another job (on another computer, perhaps)."),
                   emp_name(k.employee));
        else if (st == WT_ERR_CONFLICT)
            ui_msg(dlg, MB_ICONWARNING, TR("That ticket has been closed."));
        else if (st == WT_ERR_NOT_FOUND)
            ui_msg(dlg, MB_ICONWARNING, TR("That employee or ticket no longer exists."));
        else
            ui_error(dlg, TR("Clocking on failed"), st);
        refresh(dlg, 0);
        return;
    }
    if (app_commit(&db))
        cx->changed = true;
    refresh(dlg, k.number);
}

static void clock_off(HWND dlg, clock_ctx *cx)
{
    uint32_t emp = combo_data(dlg, IDC_TC_EMPLOYEE), number = 0;
    wt_db db;
    if (!app_begin(&db))
        return;
    wt_status st = wt_db_clock_off(&db, emp, wt_date_today(), wt_time_now(), &number);
    if (st != WT_OK) {
        app_abort(&db);
        if (st == WT_ERR_NOT_FOUND)
            ui_msg(dlg, MB_ICONINFORMATION,
                   TR("%s is no longer clocked on (on another computer, perhaps)."), emp_name(emp));
        else if (st == WT_ERR_INVALID)
            ui_msg(dlg, MB_ICONWARNING,
                   TR("The clock-on time is later than now. Check this computer's clock, or "
                   "correct the entry with Change."));
        else
            ui_error(dlg, TR("Clocking off failed"), st);
        refresh(dlg, 0);
        return;
    }
    if (!app_commit(&db))
        return;
    cx->changed = true;
    refresh(dlg, number);
    offer_labour(dlg, cx, number, true);
    refresh(dlg, number);
}

/* ------------------------------------------------------- correct an entry */

typedef struct {
    uint32_t number;
    bool changed;
} edit_form;

static INT_PTR CALLBACK edit_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    edit_form *f = (edit_form *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        f = (edit_form *)lp;
        const wt_clock *k = wt_db_clock(&g_app.snap, f->number);
        if (!k) {
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        char title[48];
        snprintf(title, sizeof title, TR("Time clock entry %u"), (unsigned)k->number);
        ui_set_window_text(dlg, title);
        fill_employees(dlg, IDC_CE_EMPLOYEE, k->employee);
        ui_set_text(dlg, IDC_CE_TICKET, k->ticket_no);
        ui_set_text(dlg, IDC_CE_LABOUR, k->labour);
        ui_set_money(dlg, IDC_CE_RATE, k->rate);
        SendDlgItemMessageW(dlg, IDC_CE_TICKET, EM_SETLIMITTEXT, WT_TICKET_NO_LEN, 0);
        SendDlgItemMessageW(dlg, IDC_CE_LABOUR, EM_SETLIMITTEXT, 40, 0);
        static const int times[] = {IDC_CE_ON_TIME, IDC_CE_OFF_TIME};
        for (int i = 0; i < 2; i++)
            SendDlgItemMessageW(dlg, times[i], DTM_SETFORMATW, 0, (LPARAM)L"HH:mm");
        ui_set_date(dlg, IDC_CE_ON_DATE, k->on_date);
        ui_set_time(dlg, IDC_CE_ON_TIME, k->on_time);
        bool off = !wt_clock_is_on(k);
        ui_set_check(dlg, IDC_CE_IS_OFF, off);
        ui_set_date(dlg, IDC_CE_OFF_DATE, off ? k->off_date : wt_date_today());
        ui_set_time(dlg, IDC_CE_OFF_TIME, off ? k->off_time : wt_time_now());
        ui_enable(dlg, IDC_CE_OFF_DATE, off);
        ui_enable(dlg, IDC_CE_OFF_TIME, off);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_CE_IS_OFF: {
            bool off = ui_get_check(dlg, IDC_CE_IS_OFF);
            ui_enable(dlg, IDC_CE_OFF_DATE, off);
            ui_enable(dlg, IDC_CE_OFF_TIME, off);
            break;
        }
        case IDOK: {
            const wt_clock *old = wt_db_clock(&g_app.snap, f->number);
            if (!old) {
                EndDialog(dlg, IDCANCEL);
                break;
            }
            wt_clock k = *old;
            k.employee = combo_data(dlg, IDC_CE_EMPLOYEE);
            if (!ui_get_text(dlg, IDC_CE_TICKET, k.ticket_no, sizeof k.ticket_no,
                             "Ticket number") ||
                !ui_get_text(dlg, IDC_CE_LABOUR, k.labour, sizeof k.labour, "Type of labour") ||
                !ui_get_money(dlg, IDC_CE_RATE, 0, &k.rate, "Rate per hour"))
                break;
            wt_trim(k.ticket_no);
            wt_trim(k.labour);
            k.on_date = ui_get_date(dlg, IDC_CE_ON_DATE);
            k.on_time = ui_get_time(dlg, IDC_CE_ON_TIME);
            if (ui_get_check(dlg, IDC_CE_IS_OFF)) {
                k.off_date = ui_get_date(dlg, IDC_CE_OFF_DATE);
                k.off_time = ui_get_time(dlg, IDC_CE_OFF_TIME);
            } else {
                k.off_date = (wt_date){0, 0, 0};
                k.off_time = -1;
            }
            if (!k.labour[0]) {
                ui_msg(dlg, MB_ICONINFORMATION, TR("Type the type of labour, for example Repair."));
                SetFocus(GetDlgItem(dlg, IDC_CE_LABOUR));
                break;
            }
            wt_db db;
            if (!app_begin(&db))
                break;
            wt_status st = wt_db_update_clock(&db, &k);
            if (st != WT_OK) {
                app_abort(&db);
                if (st == WT_ERR_INVALID)
                    ui_msg(dlg, MB_ICONWARNING, TR("It must be clocked off after it was clocked on."));
                else if (st == WT_ERR_NOT_FOUND)
                    ui_msg(dlg, MB_ICONWARNING, TR("There is no ticket %s, or that employee has gone."),
                           k.ticket_no);
                else if (st == WT_ERR_DUPLICATE)
                    ui_msg(dlg, MB_ICONWARNING,
                           TR("%s is clocked on to another job, so this one must be clocked off."),
                           emp_name(k.employee));
                else if (st == WT_ERR_CONFLICT)
                    ui_msg(dlg, MB_ICONWARNING,
                           TR("This time is already on the ticket, so it can't be changed."));
                else
                    ui_error(dlg, TR("Saving the entry failed"), st);
                break;
            }
            if (app_commit(&db)) {
                f->changed = true;
                EndDialog(dlg, IDOK);
            }
            break;
        }
        case IDCANCEL: EndDialog(dlg, IDCANCEL); break;
        }
        return TRUE;
    }
    return FALSE;
}

static void edit_entry(HWND dlg, clock_ctx *cx, uint32_t number)
{
    if (!ui_unlock(dlg, WT_AREA_TIMECLOCK))
        return;
    const wt_clock *k = wt_db_clock(&g_app.snap, number);
    if (!k)
        return;
    if (k->labour_added) {
        ui_msg(dlg, MB_ICONINFORMATION,
               TR("This time is already on ticket %s as labour, so the entry can't be changed. "
               "Change the labour line on the ticket instead."),
               k->ticket_no);
        return;
    }
    edit_form f = {number, false};
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_CLOCK_EDIT), dlg, edit_proc, (LPARAM)&f);
    if (f.changed)
        cx->changed = true;
    refresh(dlg, number);
}

/* ------------------------------------------------------------ the window */

static INT_PTR CALLBACK clock_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    clock_ctx *cx = (clock_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        cx = (clock_ctx *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)cx);
        fill_employees(dlg, IDC_TC_EMPLOYEE, 0);
        fill_tickets(dlg, NULL);
        ui_set_text(dlg, IDC_TC_LABOUR, TR("Labour"));
        ui_set_money(dlg, IDC_TC_RATE, g_app.snap.settings.labour_rate);
        SendDlgItemMessageW(dlg, IDC_TC_LABOUR, EM_SETLIMITTEXT, 40, 0);
        static const char *const shows[] = {TR_NOOP("Clocked on now"), TR_NOOP("Today"), TR_NOOP("This week"),
                                            TR_NOOP("All entries")};
        for (size_t i = 0; i < WT_ARRAY_LEN(shows); i++)
            ui_combo_add(dlg, IDC_TC_SHOW, shows[i]);
        SendDlgItemMessageW(dlg, IDC_TC_SHOW, CB_SETCURSEL, SHOW_TODAY, 0);
        static const wchar_t *const cols[] = {L"Date",   L"On",    L"Off",   L"Employee",
                                              L"Ticket", L"Labour", L"Hours", L"Rate",
                                              L"On ticket"};
        static const int widths[] = {78, 44, 80, 90, 70, 110, 62, 54, 62};
        ui_lv_setup(GetDlgItem(dlg, IDC_TC_LIST), cols, widths, 9);
        refresh(dlg, 0);
        SetTimer(dlg, TIMER_ID, 30000, NULL); /* keep "so far" up to date */
        SetFocus(GetDlgItem(dlg, IDC_TC_EMPLOYEE));
        return FALSE;
    }
    case WM_TIMER:
        if (wp == TIMER_ID)
            show_status(dlg);
        return TRUE;
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom == IDC_TC_LIST) {
            if (nm->code == LVN_ITEMCHANGED)
                entry_buttons(dlg);
            else if (nm->code == NM_DBLCLK && selected_entry(dlg))
                edit_entry(dlg, cx, selected_entry(dlg));
            return TRUE;
        }
        break;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_TC_EMPLOYEE:
            if (HIWORD(wp) == CBN_SELCHANGE)
                show_status(dlg);
            break;
        case IDC_TC_SHOW:
            if (HIWORD(wp) == CBN_SELCHANGE)
                fill_list(dlg, selected_entry(dlg));
            break;
        case IDC_TC_NEW_TICKET: {
            size_t before = g_app.snap.ntickets;
            if (dlg_new_ticket(dlg))
                cx->changed = true;
            char newest[WT_TICKET_NO_LEN + 1] = "";
            if (g_app.snap.ntickets > before)
                WT_SET(newest, g_app.snap.tickets[g_app.snap.ntickets - 1].number);
            else
                WT_SET(newest, chosen_ticket(dlg));
            fill_tickets(dlg, newest);
            break;
        }
        case IDC_TC_ON: clock_on(dlg, cx); break;
        case IDC_TC_OFF: clock_off(dlg, cx); break;
        case IDC_TC_EDIT:
            if (selected_entry(dlg))
                edit_entry(dlg, cx, selected_entry(dlg));
            break;
        case IDC_TC_ADD_LABOUR: {
            uint32_t n = selected_entry(dlg);
            if (n) {
                offer_labour(dlg, cx, n, false);
                refresh(dlg, n);
            }
            break;
        }
        case IDC_TC_OPEN: {
            const wt_clock *k = wt_db_clock(&g_app.snap, selected_entry(dlg));
            if (!k)
                break;
            char no[WT_TICKET_NO_LEN + 1];
            uint32_t n = k->number;
            WT_SET(no, k->ticket_no);
            if (dlg_ticket(dlg, no))
                cx->changed = true;
            fill_tickets(dlg, chosen_ticket(dlg));
            refresh(dlg, n);
            break;
        }
        case IDC_TC_REMOVE: {
            const wt_clock *k = wt_db_clock(&g_app.snap, selected_entry(dlg));
            if (!k || !ui_unlock(dlg, WT_AREA_TIMECLOCK))
                break;
            uint32_t n = k->number;
            if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION, TR("Remove this time clock entry?%s"),
                       k->labour_added ? TR("\n\nThe labour already added to the ticket stays there.")
                                       : "") != IDYES)
                break;
            wt_db db;
            if (!app_begin(&db))
                break;
            wt_db_remove_clock(&db, n);
            if (app_commit(&db))
                cx->changed = true;
            refresh(dlg, 0);
            break;
        }
        case IDCANCEL:
            KillTimer(dlg, TIMER_ID);
            EndDialog(dlg, IDCANCEL);
            break;
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_timeclock(HWND owner)
{
    if (!g_app.snap.nemployees) {
        ui_msg(owner, MB_ICONINFORMATION,
               TR("Add your employees first: Scheduler > Employees."));
        return false;
    }
    app_reload(); /* who is clocked on may have changed on another computer */
    clock_ctx cx = {0};
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_TIMECLOCK), owner, clock_proc,
                    (LPARAM)&cx);
    return cx.changed;
}
