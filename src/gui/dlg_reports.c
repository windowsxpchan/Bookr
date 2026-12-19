/* Bookr GUI - the reports window: choose a report on the left, its
 * period and options on the right, then view it in the web browser (to
 * print) or open it as a spreadsheet. */
#include "gui.h"

#include "fsutil.h"
#include "invoice.h"
#include "report.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { P_TODAY, P_WEEK, P_MONTH, P_LAST_MONTH, P_YEAR, P_LAST_YEAR, P_ALL, P_CHOOSE };

typedef struct {
    const wt_report_def *defs;
    size_t ndefs;
    HWND list;
    bool filling; /* setting the pickers from the period list */
} reports_ctx;

static const wt_report_def *current(reports_ctx *cx)
{
    int sel = ui_lv_selected(cx->list);
    if (sel < 0)
        return NULL;
    size_t i = (size_t)ui_lv_tag(cx->list, sel);
    return i < cx->ndefs ? &cx->defs[i] : NULL;
}

static int days_in_month(int y, int m)
{
    static const int d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    return m == 2 && leap ? 29 : d[m - 1];
}

/* Set the from/to pickers for one of the quick periods. */
static void apply_period(HWND dlg, reports_ctx *cx, int p)
{
    wt_date t = wt_date_today(), from = t, to = t;
    switch (p) {
    case P_WEEK: from = wt_date_add_days(t, -wt_date_weekday(t)); to = wt_date_add_days(from, 6); break;
    case P_MONTH:
        from = (wt_date){t.year, t.month, 1};
        to = (wt_date){t.year, t.month, days_in_month(t.year, t.month)};
        break;
    case P_LAST_MONTH: {
        int y = t.month == 1 ? t.year - 1 : t.year, m = t.month == 1 ? 12 : t.month - 1;
        from = (wt_date){y, m, 1};
        to = (wt_date){y, m, days_in_month(y, m)};
        break;
    }
    case P_YEAR: from = (wt_date){t.year, 1, 1}; to = (wt_date){t.year, 12, 31}; break;
    case P_LAST_YEAR: from = (wt_date){t.year - 1, 1, 1}; to = (wt_date){t.year - 1, 12, 31}; break;
    default: break;
    }
    if (p != P_ALL && p != P_CHOOSE) {
        cx->filling = true;
        ui_set_date(dlg, IDC_R_FROM, from);
        ui_set_date(dlg, IDC_R_TO, to);
        cx->filling = false;
    }
}

static void enable_dates(HWND dlg, reports_ctx *cx)
{
    const wt_report_def *d = current(cx);
    bool period = d && (d->params & WT_RP_PERIOD);
    int p = (int)SendDlgItemMessageW(dlg, IDC_R_QUICK, CB_GETCURSEL, 0, 0);
    ui_enable(dlg, IDC_R_QUICK, period);
    ui_enable(dlg, IDC_R_FROM, period && p != P_ALL);
    ui_enable(dlg, IDC_R_TO, period && p != P_ALL);
}

/* Enable the fields the chosen report uses. */
static void show_report(HWND dlg, reports_ctx *cx)
{
    const wt_report_def *d = current(cx);
    ui_set_text(dlg, IDC_R_TITLE, d ? d->name : TR("Choose a report"));
    ui_set_text(dlg, IDC_R_ABOUT, d ? d->about : "");
    enable_dates(dlg, cx);
    ui_enable(dlg, IDC_R_CUSTOMER, d && (d->params & WT_RP_CUSTOMER));
    bool ticket = d && (d->params & WT_RP_TICKET);
    ui_enable(dlg, IDC_R_SEARCH, d && (d->params & (WT_RP_SEARCH | WT_RP_TICKET)));
    ui_set_text(dlg, IDC_R_SEARCH_LBL, ticket ? TR("Tick&et number:") : TR("S&erial number:"));
    ui_enable(dlg, IDC_R_EMPLOYEE, d && (d->params & WT_RP_EMPLOYEE));
    SendDlgItemMessageW(dlg, IDC_R_OPTION, CB_RESETCONTENT, 0, 0);
    char label[64];
    for (int i = 0; d && wt_report_option(d, i, label, sizeof label); i++)
        ui_combo_add(dlg, IDC_R_OPTION, label);
    SendDlgItemMessageW(dlg, IDC_R_OPTION, CB_SETCURSEL, 0, 0);
    ui_enable(dlg, IDC_R_OPTION, d && d->options);
    ui_enable(dlg, IDOK, d != NULL);
    ui_enable(dlg, IDC_R_CSV, d != NULL);
}

static void fill_employees(HWND dlg)
{
    const wt_db *db = &g_app.snap;
    ui_combo_add(dlg, IDC_R_EMPLOYEE, TR("All employees"));
    for (size_t i = 0; i < db->nemployees; i++) {
        wchar_t *w = ui_wide(db->employees[i].name);
        LRESULT at = SendDlgItemMessageW(dlg, IDC_R_EMPLOYEE, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
        if (at >= 0)
            SendDlgItemMessageW(dlg, IDC_R_EMPLOYEE, CB_SETITEMDATA, (WPARAM)at,
                                (LPARAM)db->employees[i].number);
    }
    SendDlgItemMessageW(dlg, IDC_R_EMPLOYEE, CB_SETCURSEL, 0, 0);
}

static void fill_customers(HWND dlg)
{
    const wt_db *db = &g_app.snap;
    for (size_t i = 0; i < db->ncustomers; i++) {
        char t[100];
        snprintf(t, sizeof t, "%s (%u)", db->customers[i].name, (unsigned)db->customers[i].number);
        wchar_t *w = ui_wide(t);
        LRESULT at = SendDlgItemMessageW(dlg, IDC_R_CUSTOMER, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
        if (at >= 0)
            SendDlgItemMessageW(dlg, IDC_R_CUSTOMER, CB_SETITEMDATA, (WPARAM)at,
                                (LPARAM)db->customers[i].number);
    }
}

typedef struct {
    const wt_report *r;
} page_job;

static wt_status write_html(const void *arg, const char *path)
{
    return wt_report_write_html(&g_app.snap, ((const page_job *)arg)->r, path);
}

static wt_status write_csv(const void *arg, const char *path)
{
    return wt_report_write_csv(((const page_job *)arg)->r, path);
}

/* Build the chosen report from the latest data and show it. */
static void run(HWND dlg, reports_ctx *cx, bool spreadsheet)
{
    const wt_report_def *d = current(cx);
    if (!d)
        return;
    wt_report_args a = {0};
    if (d->params & WT_RP_PERIOD) {
        int p = (int)SendDlgItemMessageW(dlg, IDC_R_QUICK, CB_GETCURSEL, 0, 0);
        if (p != P_ALL) {
            a.from = ui_get_date(dlg, IDC_R_FROM);
            a.to = ui_get_date(dlg, IDC_R_TO);
        }
    }
    if (d->params & WT_RP_CUSTOMER) {
        LRESULT c = SendDlgItemMessageW(dlg, IDC_R_CUSTOMER, CB_GETCURSEL, 0, 0);
        if (c < 0) {
            ui_msg(dlg, MB_ICONINFORMATION, TR("Choose the customer for this report."));
            SetFocus(GetDlgItem(dlg, IDC_R_CUSTOMER));
            return;
        }
        a.customer = (uint32_t)SendDlgItemMessageW(dlg, IDC_R_CUSTOMER, CB_GETITEMDATA,
                                                   (WPARAM)c, 0);
    }
    if (d->options)
        a.option = (int)SendDlgItemMessageW(dlg, IDC_R_OPTION, CB_GETCURSEL, 0, 0);
    if (d->params & WT_RP_EMPLOYEE) {
        LRESULT e = SendDlgItemMessageW(dlg, IDC_R_EMPLOYEE, CB_GETCURSEL, 0, 0);
        if (e > 0)
            a.employee = (uint32_t)SendDlgItemMessageW(dlg, IDC_R_EMPLOYEE, CB_GETITEMDATA,
                                                       (WPARAM)e, 0);
    }
    bool ticket = d->params & WT_RP_TICKET;
    if (d->params & (WT_RP_SEARCH | WT_RP_TICKET)) {
        if (!ui_get_text(dlg, IDC_R_SEARCH, a.search, sizeof a.search,
                         ticket ? TR("Ticket number") : TR("Serial number")))
            return;
        wt_trim(a.search);
        char no[WT_TICKET_NO_LEN + 1];
        if (!a.search[0] || (ticket && wt_ticket_normalize_no(a.search, no) != WT_OK)) {
            ui_msg(dlg, MB_ICONINFORMATION,
                   ticket ? TR("Type the ticket number, for example 12 or 00000012.")
                          : TR("Type all or part of the serial number to look for."));
            SetFocus(GetDlgItem(dlg, IDC_R_SEARCH));
            return;
        }
    }
    if (!app_reload()) /* other computers may have changed the data */
        return;
    wt_report r;
    HCURSOR old = SetCursor(LoadCursorW(NULL, IDC_WAIT));
    wt_status st = wt_report_run(&g_app.snap, d, &a, &r);
    SetCursor(old);
    if (st != WT_OK) {
        wt_report_free(&r);
        if (st == WT_ERR_INVALID)
            ui_msg(dlg, MB_ICONWARNING, TR("The period must start on or before the day it ends."));
        else if (st == WT_ERR_NOT_FOUND)
            ui_msg(dlg, MB_ICONWARNING, TR("That customer or employee no longer exists."));
        else
            ui_error(dlg, TR("Making the report failed"), st);
        return;
    }
    page_job job = {&r};
    char name[64];
    snprintf(name, sizeof name, "%s.%s", d->id, spreadsheet ? "csv" : "html");
    if (spreadsheet) {
        ui_make_page(dlg, "reports", name, write_csv, &job);
    } else {
        if (g_app.snap.settings.report_csv) { /* "also save each report as a .csv file" */
            char *dir = wt_path_join(g_app.dir, "reports"), csv[64];
            snprintf(csv, sizeof csv, "%s.csv", d->id);
            char *path = dir ? wt_path_join(dir, csv) : NULL;
            wt_status cs = !path ? WT_ERR_NOMEM : wt_mkdir(dir);
            if (cs == WT_OK)
                cs = wt_report_write_csv(&r, path);
            free(path);
            free(dir);
            if (cs != WT_OK)
                ui_error(dlg, TR("Saving the spreadsheet copy failed"), cs);
        }
        ui_make_page(dlg, "reports", name, write_html, &job);
    }
    wt_report_free(&r);
}

static INT_PTR CALLBACK reports_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    reports_ctx *cx = (reports_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        cx = (reports_ctx *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)cx);
        cx->list = GetDlgItem(dlg, IDC_R_LIST);
        static const wchar_t *const cols[] = {L"Group", L"Report"};
        static const int widths[] = {80, 260};
        ui_lv_setup(cx->list, cols, widths, 2);
        for (size_t i = 0; i < cx->ndefs; i++) {
            const char *cells[] = {cx->defs[i].group, cx->defs[i].name};
            ui_lv_add(cx->list, (LPARAM)i, cells, 2);
        }
        static const char *const periods[] = {TR_NOOP("Today"),     TR_NOOP("This week"), TR_NOOP("This month"),
                                              TR_NOOP("Last month"), TR_NOOP("This year"), TR_NOOP("Last year"),
                                              TR_NOOP("All dates"), TR_NOOP("Choose dates")};
        for (size_t i = 0; i < WT_ARRAY_LEN(periods); i++)
            ui_combo_add(dlg, IDC_R_QUICK, periods[i]);
        SendDlgItemMessageW(dlg, IDC_R_QUICK, CB_SETCURSEL, P_MONTH, 0);
        apply_period(dlg, cx, P_MONTH);
        fill_customers(dlg);
        fill_employees(dlg);
        SendDlgItemMessageW(dlg, IDC_R_SEARCH, EM_LIMITTEXT, 40, 0);
        ui_lv_select(cx->list, 0);
        show_report(dlg, cx);
        SetFocus(cx->list);
        return FALSE;
    }
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom == IDC_R_LIST) {
            if (nm->code == LVN_ITEMCHANGED && (((NMLISTVIEW *)lp)->uNewState & LVIS_SELECTED))
                show_report(dlg, cx);
            else if (nm->code == NM_DBLCLK && current(cx))
                run(dlg, cx, false);
            return TRUE;
        }
        if ((nm->idFrom == IDC_R_FROM || nm->idFrom == IDC_R_TO) &&
            nm->code == DTN_DATETIMECHANGE && !cx->filling)
            SendDlgItemMessageW(dlg, IDC_R_QUICK, CB_SETCURSEL, P_CHOOSE, 0);
        break;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_R_QUICK:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                apply_period(dlg, cx,
                             (int)SendDlgItemMessageW(dlg, IDC_R_QUICK, CB_GETCURSEL, 0, 0));
                enable_dates(dlg, cx);
            }
            break;
        case IDOK: run(dlg, cx, false); break;
        case IDC_R_CSV: run(dlg, cx, true); break;
        case IDCANCEL: EndDialog(dlg, IDCANCEL); break;
        }
        return TRUE;
    }
    return FALSE;
}

void dlg_reports(HWND owner)
{
    reports_ctx cx = {0};
    cx.defs = wt_reports(&cx.ndefs);
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_REPORTS), owner, reports_proc,
                    (LPARAM)&cx);
}
