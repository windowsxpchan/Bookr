/* Bookr - File > Import old WorkTracer data, and File > Reset database. */
#include "gui.h"
#include "backup.h"
#include "import_old.h"
#include "strutil.h"
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Choose a .dat file into the edit box id. */
static void browse(HWND dlg, int id, const wchar_t *title)
{
    wchar_t path[MAX_PATH] = L"";
    GetDlgItemTextW(dlg, id, path, MAX_PATH);
    OPENFILENAMEW of;
    memset(&of, 0, sizeof of);
    of.lStructSize = sizeof of;
    of.hwndOwner = dlg;
    wchar_t filter[200];
    int n = _snwprintf(filter, 190, L"%ls (*.dat)%lc*.dat%lc%ls%lc*.*%lc", trw(L"Old WorkTracer data"), 0, 0,
                       trw(L"All files"), 0, 0);
    if (n < 0)
        n = 0;
    filter[n] = filter[n + 1 < 200 ? n + 1 : 199] = 0;
    of.lpstrFilter = filter;
    of.lpstrFile = path;
    of.nMaxFile = MAX_PATH;
    of.lpstrTitle = title;
    of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&of))
        SetDlgItemTextW(dlg, id, path);
}

typedef struct {
    char cust[1024], tick[1024];
} import_ctx;

static INT_PTR CALLBACK import_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    import_ctx *cx = (import_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)lp);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_IM_CUST_BROWSE: browse(dlg, IDC_IM_CUST, trw(L"Old customers file (customers.dat)")); break;
        case IDC_IM_TICK_BROWSE: browse(dlg, IDC_IM_TICK, trw(L"Old tickets file (ticket.dat)")); break;
        case IDCANCEL: EndDialog(dlg, IDCANCEL); break;
        case IDOK:
            if (!ui_get_text(dlg, IDC_IM_CUST, cx->cust, sizeof cx->cust, "Customers file") ||
                !ui_get_text(dlg, IDC_IM_TICK, cx->tick, sizeof cx->tick, "Tickets file"))
                break;
            wt_trim(cx->cust);
            wt_trim(cx->tick);
            if (!cx->cust[0] && !cx->tick[0]) {
                ui_msg(dlg, MB_ICONWARNING, "Choose the old customers.dat, ticket.dat, or both.");
                break;
            }
            EndDialog(dlg, IDOK);
            break;
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_import_old(HWND owner)
{
    import_ctx cx;
    memset(&cx, 0, sizeof cx);
    if (DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_IMPORT), owner, import_proc,
                        (LPARAM)&cx) != IDOK)
        return false;
    if (ui_msg(owner, MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2,
               TR("Importing first deletes every customer and ticket here, with their "
               "quotations, contracts, lay-bys and account payments, then adds the ones in "
               "the old files.\n\nStock, suppliers, employees and settings stay. A copy of "
               "the data as it is now is kept first.\n\nGo ahead?")) != IDYES)
        return false;
    wt_db db;
    if (!app_begin(&db))
        return false;
    HCURSOR old = SetCursor(LoadCursorW(NULL, IDC_WAIT));
    wt_import_result r;
    wt_status st = wt_import_old(&db, cx.cust[0] ? cx.cust : NULL, cx.tick[0] ? cx.tick : NULL, &r);
    char kept[1024] = "";
    if (st == WT_OK)
        st = wt_backup_keep(g_app.dir, TR("Before import"), WT_GUI_VERSION, kept, sizeof kept);
    SetCursor(old);
    if (st != WT_OK) {
        app_abort(&db);
        if (r.problem[0] && r.bad_record)
            ui_msg(owner, MB_ICONERROR, TR("%s, record %zu:\n\n%s\n\nNothing was changed."),
                   r.bad_file, r.bad_record, r.problem);
        else if (r.problem[0])
            ui_msg(owner, MB_ICONERROR, TR("%s\n\n%s\n\nNothing was changed."),
                   r.bad_file ? r.bad_file : "", r.problem);
        else
            ui_msg(owner, MB_ICONERROR, TR("Importing failed: %s. Nothing was changed."),
                   wt_status_str(st));
        return false;
    }
    if (!app_commit(&db))
        return true;
    char skipped[200] = "";
    if (r.skipped_customers || r.skipped_tickets || r.bad_records)
        snprintf(skipped, sizeof skipped,
                 TR("\n\nLeft out: %zu repeated customer numbers, %zu repeated ticket numbers, "
                 "%zu records that couldn't be read."),
                 r.skipped_customers, r.skipped_tickets, r.bad_records);
    ui_msg(owner, MB_ICONINFORMATION,
           TR("Imported %zu customers and %zu tickets (%zu of them closed).%s\n\n"
           "The data as it was before is kept in:\n%s"),
           r.customers, r.tickets, r.closed, skipped, kept);
    return true;
}

/* ------------------------------------------------------------------ reset */

typedef struct {
    bool customers, tickets;
} reset_ctx;

static INT_PTR CALLBACK reset_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    reset_ctx *cx = (reset_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)lp);
        char info[200];
        snprintf(info, sizeof info, TR("There are %zu customers and %zu tickets now."),
                 g_app.snap.ncustomers, g_app.snap.ntickets);
        ui_set_text(dlg, IDC_RS_INFO, info);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_RS_CUSTOMERS: { /* clearing customers clears their tickets too */
            bool c = ui_get_check(dlg, IDC_RS_CUSTOMERS);
            if (c)
                ui_set_check(dlg, IDC_RS_TICKETS, true);
            ui_enable(dlg, IDC_RS_TICKETS, !c);
            break;
        }
        case IDCANCEL: EndDialog(dlg, IDCANCEL); break;
        case IDOK:
            cx->customers = ui_get_check(dlg, IDC_RS_CUSTOMERS);
            cx->tickets = ui_get_check(dlg, IDC_RS_TICKETS);
            if (!cx->customers && !cx->tickets) {
                ui_msg(dlg, MB_ICONWARNING, TR("Tick what to delete: customers, tickets, or both."));
                break;
            }
            EndDialog(dlg, IDOK);
            break;
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_reset(HWND owner)
{
    reset_ctx cx = {0};
    if (DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_RESET), owner, reset_proc,
                        (LPARAM)&cx) != IDOK)
        return false;
    size_t nc = g_app.snap.ncustomers, nt = g_app.snap.ntickets;
    int yes = cx.customers
        ? ui_msg(owner, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2,
                 TR("Delete all %zu customers and all %zu tickets, with their quotations, "
                 "contracts, lay-bys, payments and time clock entries?\n\n"
                 "This applies on every computer that shares the data folder. A copy of the "
                 "data is kept in the data folder's backups folder first."),
                 nc, nt)
        : ui_msg(owner, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2,
                 TR("Delete all %zu tickets, with their payments, notifications, time clock "
                 "entries and scheduled work?\n\nCustomers stay. This applies on every "
                 "computer that shares the data folder. A copy of the data is kept in the "
                 "data folder's backups folder first."),
                 nt);
    if (yes != IDYES)
        return false;
    wt_db db;
    if (!app_begin(&db))
        return false;
    char kept[1024] = "";
    wt_status st = wt_db_reset(&db, cx.customers, cx.tickets);
    if (st == WT_OK)
        st = wt_backup_keep(g_app.dir, TR("Before reset"), WT_GUI_VERSION, kept, sizeof kept);
    if (st != WT_OK) {
        app_abort(&db);
        ui_msg(owner, MB_ICONERROR, TR("Resetting failed: %s. Nothing was deleted."),
               wt_status_str(st));
        return false;
    }
    if (!app_commit(&db))
        return true;
    ui_msg(owner, MB_ICONINFORMATION,
           TR("Done. The data as it was before is kept in:\n%s\n\nTo undo, use File > Restore "
           "backup and choose that folder."),
           kept);
    return true;
}
