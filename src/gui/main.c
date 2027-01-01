/* Bookr GUI - main window: the menu, the toolbar, the home screen's big
 * buttons and the status bar. Lists of tickets, customers, stock and
 * quotations open in their own windows. */
#include "publish.h"
#include "gui.h"
#include "lan.h"

#include "strutil.h"
#include "weblink.h"

#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static struct {
    HWND toolbar, status, home;
    HFONT font;
} W;

static char g_lan_err[300]; /* why the network ticket view didn't start */
static bool g_restart;    /* start the updated Bookr once this one closes */
static bool g_ask_update; /* an update is in, and the user hasn't been asked yet */

/* Start, restart or stop the network ticket view to match the settings. */
static void apply_lan(bool loud)
{
    const wt_settings *s = &g_app.snap.settings;
    char err[300];
    if (lan_apply(g_app.loaded && s->lan_on, g_app.dir, s->lan_port, err, sizeof err)) {
        g_lan_err[0] = 0;
        return;
    }
    bool fresh = strcmp(err, g_lan_err) != 0;
    WT_SET(g_lan_err, err);
    if (loud && fresh)
        ui_msg(g_app.main, MB_ICONWARNING, TR("The network ticket view couldn't start.\n\n%s\n\n"
               "Change the port in Setup > Network ticket view."), err);
}

static void update_status(void)
{
    const wt_db *db = &g_app.snap;
    size_t open = 0, low = 0, quotes = 0, orders = 0;
    wt_date today = wt_date_today();
    for (size_t i = 0; i < db->ntickets; i++)
        open += !db->tickets[i].closed;
    for (size_t i = 0; i < db->nstock; i++)
        low += db->stock[i].quantity <= db->stock[i].reorder_level;
    for (size_t i = 0; i < db->nquotes; i++)
        quotes += wt_quote_state_of(&db->quotes[i], today) == WT_QUOTE_OPEN;
    for (size_t i = 0; i < db->norders; i++)
        orders += wt_order_state_of(&db->orders[i]) != WT_ORDER_COMPLETE;
    char buf[MAX_PATH * 3 + 200];
    snprintf(buf, sizeof buf, TR("%s%s   |   %zu open tickets   |   %zu open quotations   |   "
             "%zu customers   |   %zu stock items (%zu low)   |   %zu stock orders due"),
             g_app.setup_ok && wt_db_has_setup_password(db) ? TR("Setup: logged on   |   ") : "",
             g_app.dir, open, quotes, db->ncustomers, db->nstock, low, orders);
    char up[400];
    wt_weblink_publish_status(up, sizeof up);
    if (up[0]) {
        size_t n = strlen(buf);
        snprintf(buf + n, sizeof buf - n, "   |   %s", up);
    }
    if (update_installed()[0]) {
        size_t n = strlen(buf);
        snprintf(buf + n, sizeof buf - n, TR("   |   Bookr %s installed: restart Bookr to use it"),
                 update_installed());
    }
    int port;
    if (lan_running(&port)) {
        char addr[600];
        lan_addresses(port, addr, sizeof addr);
        addr[strcspn(addr, "\r")] = 0;
        size_t n = strlen(buf);
        snprintf(buf + n, sizeof buf - n, TR("   |   Network view: %s"),
                 addr[0] ? addr : "on");
    } else if (g_lan_err[0]) {
        size_t n = strlen(buf);
        snprintf(buf + n, sizeof buf - n, TR("   |   Network view is off: port %d is in use"),
                 db->settings.lan_port);
    }
    ui_set_window_text(W.status, buf);
    toolbar_logged_on(g_app.setup_ok && wt_db_has_setup_password(db));
    if (db->settings.shop_name[0])
        snprintf(buf, sizeof buf, "%s - Bookr", db->settings.shop_name);
    else
        snprintf(buf, sizeof buf, "Bookr");
    ui_set_window_text(g_app.main, buf);
}

/* After an update is installed: ask once whether to restart now, when no
 * other window of Bookr's is open (else the timer asks later). */
static void offer_restart(HWND hwnd)
{
    if (!g_ask_update || !IsWindowEnabled(hwnd) || GetLastActivePopup(hwnd) != hwnd)
        return;
    g_ask_update = false;
    if (ui_msg(hwnd, MB_ICONINFORMATION | MB_YESNO,
               TR("Bookr %s has been downloaded and installed.\n\nRestart Bookr now to start using "
               "it? If not, it starts the next time Bookr opens."),
               update_installed()) != IDYES)
        return;
    g_restart = true;
    SendMessageW(hwnd, WM_CLOSE, 0, 0);
    if (IsWindow(hwnd))
        g_restart = false; /* closing was cancelled */
}

/* Closes Bookr and starts the new version. */
static void restart_now(HWND hwnd)
{
    g_restart = true;
    SendMessageW(hwnd, WM_CLOSE, 0, 0);
    if (IsWindow(hwnd))
        g_restart = false; /* closing was cancelled */
}

static void refresh_view(void)
{
    apply_lan(false);
    update_status();
    home_refresh(); /* the shop name may have changed */
}

/* ---------------------------------------------------------------- commands */
static void choose_folder(HWND hwnd)
{
    BROWSEINFOW bi = {0};
    bi.hwndOwner = hwnd;
    bi.lpszTitle = trw(L"Choose the Bookr data folder (a shared network folder works too):");
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    theme_suspend(true); /* Windows' own folder picker keeps its look */
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    theme_suspend(false);
    if (!pidl)
        return;
    wchar_t path[MAX_PATH];
    if (SHGetPathFromIDListW(pidl, path)) {
        char *dir = ui_utf8(path);
        app_set_folder(dir, true);
        free(dir);
        refresh_view();
    }
    CoTaskMemFree(pidl);
}

static void export_weblink(HWND hwnd)
{
    char *out = wt_path_join(g_app.dir, "weblink");
    if (!out)
        return;
    wt_status st = wt_weblink_export(&g_app.snap, out);
    if (st != WT_OK)
        ui_error(hwnd, TR("WebLink export failed"), st);
    else
        ui_msg(hwnd, MB_ICONINFORMATION,
               TR("WebLink files written to:\n%s\n\nUpload the four files there (%s and so on) to the "
               "folder on your website that holds the WebLink pages."),
               out, wt_weblink_names(g_app.snap.settings.weblink_protect)[0]);
    free(out);
}

static void set_dark(HWND hwnd, bool dark)
{
    if (!theme_set_dark(dark)) {
        ui_msg(hwnd, MB_ICONINFORMATION,
               TR("Windows is using a high-contrast theme, so Bookr uses its colours."));
        return;
    }
    CheckMenuItem(GetMenu(hwnd), IDM_DARK_MODE, MF_BYCOMMAND | (dark ? MF_CHECKED : 0));
    theme_titlebar(hwnd);
    theme_refresh_menu(hwnd);
    toolbar_theme_changed();
    home_refresh();
    RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
}

/* Which commands the setup password guards (see security.h). */
static wt_area area_of(int id)
{
    switch (id) {
    case IDM_EMAIL_SETUP: case IDM_WEBLINK_SETUP: case IDM_LAN_SETUP:
    case IDM_RESTORE: case IDM_IMPORT_OLD: case IDM_RESET:
    case IDM_SETTINGS: case IDM_PASSWORDS: case IDM_OPEN_FOLDER: return WT_AREA_SETUP;
    case IDM_REPORTS: return WT_AREA_REPORTS;
    case IDM_ACCEPT_PAYMENT: case IDM_CANCEL_PAYMENT: case IDM_INVOICE: case IDM_STATEMENT:
    case IDM_HOLDERS: return WT_AREA_ACCOUNTS;
    case IDM_ADD_STOCK: case IDM_STOCK_LIST: case IDM_LOW_STOCK: return WT_AREA_STOCK;
    case IDM_NEW_ORDER: case IDM_ORDER_LIST: case IDM_SUPPLIERS: return WT_AREA_ORDERS;
    case IDM_CONTRACT_LIST: case IDM_CONTRACT_PAY: case IDM_NEW_CONTRACT: return WT_AREA_CONTRACTS;
    case IDM_EMPLOYEES: case IDM_TIMEOFF: return WT_AREA_STAFF;
    default: return WT_AREA_COUNT;
    }
}

/* Help > Bookr manual: manual\index.html next to the program, or the
 * docs\manual folder up to three folders above it (a build folder). */
static void open_manual(HWND hwnd)
{
    wchar_t dir[MAX_PATH], path[MAX_PATH + 64];
    DWORD n = GetModuleFileNameW(NULL, dir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return;
    wchar_t *slash = wcsrchr(dir, L'\\');
    if (slash)
        *slash = 0;
    const wchar_t *tries[] = {L"manual\\index.html", L"docs\\manual\\index.html",
                              L"..\\docs\\manual\\index.html", L"..\\..\\docs\\manual\\index.html",
                              L"..\\..\\..\\docs\\manual\\index.html"};
    for (size_t i = 0; i < WT_ARRAY_LEN(tries); i++) {
        _snwprintf(path, WT_ARRAY_LEN(path), L"%ls\\%ls", dir, tries[i]);
        path[WT_ARRAY_LEN(path) - 1] = 0;
        if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
            wchar_t skip[4];
            if (GetEnvironmentVariableW(L"BOOKR_NO_OPEN", skip, 4) > 0) { /* tests */
                char *u = ui_utf8(path);
                ui_msg(hwnd, MB_ICONINFORMATION, TR("Manual: %s"), u);
                free(u);
                return;
            }
            ShellExecuteW(hwnd, L"open", path, NULL, NULL, SW_SHOWNORMAL);
            return;
        }
    }
    ui_msg(hwnd, MB_ICONINFORMATION,
           "The manual wasn't found. Put the \"manual\" folder next to Bookr.exe.");
}

static void on_command(HWND hwnd, int id)
{
    bool changed = false;
    wt_area area = area_of(id);
    if (area != WT_AREA_COUNT && !ui_unlock(hwnd, area))
        return;
    switch (id) {
    case IDM_OPEN_FOLDER: choose_folder(hwnd); break;
    case IDM_EXPORT_WEBLINK: export_weblink(hwnd); break;
    case IDM_EXIT: SendMessageW(hwnd, WM_CLOSE, 0, 0); break;
    case IDM_BACKUP: dlg_backup(hwnd); break;
    case IDM_RESTORE:
        if (dlg_restore(hwnd))
            refresh_view();
        break;
    case IDM_IMPORT_OLD:
        if (dlg_import_old(hwnd))
            refresh_view();
        break;
    case IDM_RESET:
        if (dlg_reset(hwnd))
            refresh_view();
        break;
    case IDM_NEW_TICKET: changed = dlg_new_ticket(hwnd); break;
    case IDM_FIND: changed = dlg_ticket_find(hwnd); break;
    case IDM_TICKET_LIST: changed = dlg_ticket_list(hwnd); break;
    case IDM_ADD_CUSTOMER: {
        uint32_t n;
        changed = dlg_customer_new(hwnd, &n);
        break;
    }
    case IDM_CUSTOMER_LIST: changed = dlg_customer_list(hwnd); break;
    case IDM_ADD_STOCK: changed = dlg_stock(hwnd, NULL); break;
    case IDM_STOCK_LIST: changed = dlg_stock_list(hwnd, false); break;
    case IDM_LOW_STOCK: changed = dlg_stock_list(hwnd, true); break;
    case IDM_SELL: changed = dlg_sell(hwnd); break;
    case IDM_NEW_QUOTE: changed = dlg_new_quote(hwnd); break;
    case IDM_QUOTE_LIST:
    case IDM_CONVERT_QUOTE: changed = dlg_quote_list(hwnd); break;
    case IDM_NEW_ORDER: changed = dlg_new_order(hwnd, 0); break;
    case IDM_ORDER_LIST: changed = dlg_order_list(hwnd, 0); break;
    case IDM_SUPPLIERS: changed = dlg_supplier_list(hwnd); break;
    case IDM_SCHEDULER: changed = dlg_scheduler(hwnd); break;
    case IDM_WORKSHEET: dlg_worksheet(hwnd, 0, wt_date_today()); break;
    case IDM_EMPLOYEES: changed = dlg_employees(hwnd); break;
    case IDM_TIMEOFF: changed = dlg_timeoff(hwnd); break;
    case IDM_SETTINGS: changed = dlg_settings(hwnd); break;
    case IDM_ACCEPT_PAYMENT: changed = dlg_accept_payment(hwnd); break;
    case IDM_CANCEL_PAYMENT: changed = dlg_cancel_payment(hwnd); break;
    case IDM_INVOICE: dlg_invoice(hwnd); break;
    case IDM_STATEMENT: dlg_statement(hwnd); break;
    case IDM_HOLDERS: changed = dlg_holders(hwnd); break;
    case IDM_CONTRACT_LIST: changed = dlg_contract_list(hwnd, false); break;
    case IDM_CONTRACT_PAY: changed = dlg_contract_list(hwnd, true); break;
    case IDM_NEW_CONTRACT: changed = dlg_contract(hwnd, NULL, 0); break;
    case IDM_REPORTS: dlg_reports(hwnd); break;
    case IDM_TIMECLOCK: changed = dlg_timeclock(hwnd); break;
    case IDM_PASSWORDS: changed = dlg_passwords(hwnd); break;
    case IDM_EMAIL_SETUP: changed = dlg_email_setup(hwnd); break;
    case IDM_WEBLINK_SETUP: changed = dlg_weblink_setup(hwnd); break;
    case IDM_LAN_SETUP: changed = dlg_lan_setup(hwnd); break;
    case IDM_NOTIFY: changed = dlg_ticket_notify_list(hwnd); break;
    case IDM_NEW_LAYBY: changed = dlg_new_layby(hwnd); break;
    case IDM_LAYBY_LIST: changed = dlg_layby_list(hwnd); break;
    case IDM_LOGON: ui_logon(hwnd); update_status(); break;
    case IDM_REFRESH_STATUS: update_status(); break;
    case IDM_HOME_CUSTOMISE: home_customise(); break;
    case IDM_DARK_MODE: set_dark(hwnd, !theme_dark()); break;
    case IDM_REFRESH:
        app_reload();
        refresh_view();
        break;
    case IDM_MANUAL: open_manual(hwnd); break;
    case IDM_UPDATE_NOW:
        if (update_window(hwnd, true))
            restart_now(hwnd);
        break;
    case IDM_UPDATE_AUTO:
        update_set_auto(!update_auto());
        CheckMenuItem(GetMenu(hwnd), IDM_UPDATE_AUTO,
                      MF_BYCOMMAND | (update_auto() ? MF_CHECKED : 0));
        break;
    case IDM_ABOUT:
        ui_msg(hwnd, MB_ICONINFORMATION,
               "%s\n\n%s", "Bookr " WT_GUI_VERSION, TR("Work tickets, quotations, customers, stock, stock "
               "orders, accounts, service contracts, reports, the work scheduler and the "
               "employee time clock.\n\n"
               "F2 new ticket   F3 edit ticket   Ctrl+T ticket list\n"
               "F4 add stock   F5 stock list   F6 sell\n"
               "F7 accept account payment   F8 print invoice\n"
               "F9 new quotation   Ctrl+Q quotations   Ctrl+K customers\n"
               "F11 scheduler (in it, F10 / F12: previous / next day)\n"
               "Ctrl+O stock orders   Ctrl+Shift+O new stock order\n"
               "Ctrl+L employee time clock\n"
               "Ctrl+J service contracts   F12 reports\n"
               "Ctrl+R refresh   Ctrl+U WebLink files"));
        break;
    default:
        if (id >= IDM_LANG_FIRST && id < IDM_LANG_FIRST + 20)
            lang_choose(hwnd, (UINT)id);
        break;
    }
    if (changed)
        refresh_view();
    else
        update_status(); /* the setup password may have been given */
}

/* ------------------------------------------------------------------ layout */

static void make_font(HWND hwnd)
{
    if (W.font)
        DeleteObject(W.font);
    W.font = ui_message_font(hwnd);
    SendMessageW(W.status, WM_SETFONT, (WPARAM)W.font, TRUE);
}

static void layout(HWND hwnd)
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    SendMessageW(W.status, WM_SIZE, 0, 0);
    SendMessageW(W.toolbar, TB_AUTOSIZE, 0, 0);
    RECT sr;
    GetWindowRect(W.status, &sr);
    int status_h = sr.bottom - sr.top, top = toolbar_height();
    /* a thin line under the toolbar */
    MoveWindow(W.home, 0, top + 1, rc.right, rc.bottom - top - 1 - status_h, TRUE);
}

/* The status bar in dark mode: Windows draws it light whatever its colours. */
static LRESULT CALLBACK status_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id,
                                    DWORD_PTR ref)
{
    (void)ref;
    if (msg == WM_PAINT && theme_dark()) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, theme_brush(TC_BG));
        RECT line = {0, 0, rc.right, 1};
        FillRect(dc, &line, theme_brush(TC_BORDER));
        wchar_t text[MAX_PATH * 3 + 200];
        GetWindowTextW(h, text, (int)WT_ARRAY_LEN(text));
        HFONT old = SelectObject(dc, W.font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, theme_colour(TC_TEXT));
        RECT t = rc;
        t.left += ui_scale(h, 6);
        t.right -= ui_scale(h, 20);
        DrawTextW(dc, text, -1, &t, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(dc, old);
        EndPaint(h, &ps);
        return 0;
    }
    if (msg == WM_ERASEBKGND && theme_dark())
        return 1;
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(h, status_proc, id);
    return DefSubclassProc(h, msg, wp, lp);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    LRESULT themed;
    if (theme_main_message(hwnd, msg, wp, lp, &themed))
        return themed;
    switch (msg) {
    case WM_CREATE:
        W.toolbar = toolbar_create(hwnd);
        SetTimer(hwnd, 77, 3000, NULL); /* shows when a WebLink upload ends */
        W.status = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                                   0, 0, 0, 0, hwnd, (HMENU)IDC_STATUS, g_app.inst, NULL);
        SetWindowSubclass(W.status, status_proc, 1, 0);
        W.home = home_create(hwnd);
        ShowWindow(W.home, SW_SHOW);
        make_font(hwnd);
        return 0;
    case WM_SIZE:
        layout(hwnd);
        return 0;
    case WM_ERASEBKGND: {
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect((HDC)wp, &rc, theme_brush(TC_BG));
        return 1;
    }
    case WM_DPICHANGED: {
        RECT *r = (RECT *)lp;
        SetWindowPos(hwnd, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        make_font(hwnd);
        toolbar_dpi_changed();
        home_dpi_changed();
        layout(hwnd);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        mm->ptMinTrackSize.x = ui_scale(hwnd, 720);
        mm->ptMinTrackSize.y = ui_scale(hwnd, 480);
        return 0;
    }
    case WM_SETFOCUS:
        SetFocus(W.home);
        return 0;
    case WM_ACTIVATEAPP:
        /* coming back from another program: pick up changes made by other
         * workstations. (Not on activation from our own dialogs and message
         * boxes, whose callers may still hold snapshot pointers.) */
        if (wp && g_app.loaded && W.home && IsWindowEnabled(hwnd)) {
            app_reload();
            refresh_view();
        }
        return 0;
    case WM_COMMAND:
        on_command(hwnd, LOWORD(wp));
        return 0;
    case WM_NOTIFY:
        if (toolbar_tooltip((NMHDR *)lp))
            return 0;
        if (toolbar_customdraw((NMHDR *)lp, &themed))
            return themed;
        break;
    case WM_BOOKR_UPDATE_FOUND:
        /* the check at start found a new version: show it downloading, when
           nothing else is open */
        if (IsWindowEnabled(hwnd) && GetLastActivePopup(hwnd) == hwnd && update_window(hwnd, false))
            restart_now(hwnd);
        return 0;
    case WM_BOOKR_UPDATE:
        if (lp == 2) { /* the update window showed it */
            update_status();
        } else if (wp == UPDATE_INSTALLED) {
            update_status();
            g_ask_update = true;
            offer_restart(hwnd);
        } else if (lp) {
            ui_msg(hwnd, wp == UPDATE_LATEST ? MB_ICONINFORMATION : MB_ICONWARNING, "%s",
                   update_message());
        }
        return 0;
    case WM_TIMER:
        if (wp == 77) {
            offer_restart(hwnd);
            backup_tick(hwnd);
            static char last[400];
            char now[400];
            wt_weblink_publish_status(now, sizeof now);
            if (strcmp(now, last) != 0) {
                strcpy(last, now);
                update_status();
            }
            /* tickets changed on another PC or in the network view */
            if (IsWindowEnabled(hwnd) && app_poll_changes())
                refresh_view();
        }
        return 0;
    case WM_APP_BACKUP:
        backup_report((wt_status)wp);
        return 0;
    case WM_CLOSE:
        if (!wt_weblink_publish_wait(0)) { /* let a WebLink upload finish */
            HCURSOR old = SetCursor(LoadCursorW(NULL, IDC_WAIT));
            wt_weblink_publish_wait(20000);
            SetCursor(old);
        }
        if (ui_backup_on_close(hwnd))
            DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        lan_stop();
        backup_wait();
        if (W.font)
            DeleteObject(W.font);
        toolbar_destroy();
        home_destroy();
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* -------------------------------------------------------------- start up */

static void initial_folder(void)
{
    /* 1. a folder on the command line */
    int argc;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc > 1) {
        char *dir = ui_utf8(argv[1]);
        wt_strcpy(g_app.dir, sizeof g_app.dir, dir);
        free(dir);
    }
    if (argv)
        LocalFree(argv);

    /* 2. the folder used last time */
    if (!g_app.dir[0]) {
        wchar_t buf[MAX_PATH * 2];
        DWORD sz = sizeof buf;
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Bookr", trw(L"DataFolder"),
                         RRF_RT_REG_SZ, NULL, buf, &sz) == ERROR_SUCCESS) {
            char *dir = ui_utf8(buf);
            wt_strcpy(g_app.dir, sizeof g_app.dir, dir);
            free(dir);
        }
    }

    /* 3. "data" next to the program, as the original kept its data */
    if (!g_app.dir[0]) {
        wchar_t exe[MAX_PATH];
        DWORD n = GetModuleFileNameW(NULL, exe, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            wchar_t *slash = wcsrchr(exe, L'\\');
            if (slash)
                *slash = 0;
            char *dir = ui_utf8(exe);
            char *data = wt_path_join(dir, "data");
            if (data)
                wt_strcpy(g_app.dir, sizeof g_app.dir, data);
            free(data);
            free(dir);
        }
    }
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmdline, int show)
{
    (void)prev;
    (void)cmdline; /* read via GetCommandLineW for proper quoting */
    g_app.inst = inst;
    wt_registry_migrate();
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_LISTVIEW_CLASSES | ICC_TAB_CLASSES |
                                                ICC_BAR_CLASSES | ICC_DATE_CLASSES |
                                                ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    lang_init();
    theme_init();

    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                 GetSystemMetrics(SM_CYICON), 0);
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                                   GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszMenuName = MAKEINTRESOURCEW(IDR_MENU);
    wc.lpszClassName = trw(L"BookrMain");
    RegisterClassExW(&wc);

    g_app.main = CreateWindowExW(0, wc.lpszClassName, trw(L"Bookr"), WS_OVERLAPPEDWINDOW,
                                 CW_USEDEFAULT, CW_USEDEFAULT, 1040, 660, NULL, NULL, inst, NULL);
    if (!g_app.main)
        return 1;
    /* the size above is in 96-DPI pixels; scale it for this monitor */
    SetWindowPos(g_app.main, NULL, 0, 0, ui_scale(g_app.main, 1040), ui_scale(g_app.main, 660),
                 SWP_NOMOVE | SWP_NOZORDER);
    theme_titlebar(g_app.main);
    lang_add_menu(GetMenu(g_app.main));
    lang_menu(GetMenu(g_app.main));
    theme_menu(g_app.main);
    CheckMenuItem(GetMenu(g_app.main), IDM_DARK_MODE, MF_BYCOMMAND | (theme_dark() ? MF_CHECKED : 0));

    CheckMenuItem(GetMenu(g_app.main), IDM_UPDATE_AUTO,
                  MF_BYCOMMAND | (update_auto() ? MF_CHECKED : 0));
    update_cleanup();

    initial_folder();
    if (!app_set_folder(g_app.dir, false)) /* a command-line folder is a one-off */
        app_reload();
    refresh_view();

    ShowWindow(g_app.main, show == SW_SHOWMINNOACTIVE || show == SW_MINIMIZE || show == SW_SHOWMINIMIZED ? show : SW_SHOWMAXIMIZED); /* opens maximised */
    UpdateWindow(g_app.main);
    ui_startup_password(g_app.main);
    apply_lan(true);
    update_status();
    if (update_auto())
        update_start(g_app.main, false);

    HACCEL accel = LoadAcceleratorsW(inst, MAKEINTRESOURCEW(IDR_ACCEL));
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (TranslateAcceleratorW(g_app.main, accel, &msg))
            continue;
        /* Tab, arrow keys and Enter move between and press the home tiles */
        if (W.home && IsWindowVisible(W.home) && (msg.hwnd == W.home || IsChild(W.home, msg.hwnd)) &&
            IsDialogMessageW(W.home, &msg))
            continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_app.loaded)
        wt_db_close(&g_app.snap);
    CoUninitialize();
    theme_shutdown();
    lang_shutdown();
    if (g_restart)
        update_relaunch();
    return (int)msg.wParam;
}
