/* Bookr GUI - the update window and the changelog window.
 *
 * The update window shows a check for a new version as it runs: what it is
 * doing, a progress bar while the new program file downloads, and when it is
 * in, a button to restart. "View changelog" shows the notes of the recent
 * releases, as GitHub lists them. */
#include "gui.h"

#include "strutil.h"

#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>

#define TIMER_ID 1

typedef struct {
    bool check;    /* start a check when the window opens */
    bool finished; /* the check has ended: the text shows its result */
} update_ctx;

/* ------------------------------------------------------------ changelog */

static INT_PTR CALLBACK changelog_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_INITDIALOG:
        ui_set_text(dlg, IDC_CL_TEXT, TR("Loading the recent changes from GitHub..."));
        update_changelog_start(dlg);
        return TRUE;
    case WM_BOOKR_CHANGELOG: {
        char *text = (char *)lp;
        if (text) {
            ui_set_text(dlg, IDC_CL_TEXT, text);
            free(text);
        }
        SendDlgItemMessageW(dlg, IDC_CL_TEXT, EM_SETSEL, 0, 0);
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDCANCEL || LOWORD(wp) == IDOK) {
            EndDialog(dlg, 0);
            return TRUE;
        }
        break;
    default: break;
    }
    return FALSE;
}

static void show_changelog(HWND owner)
{
    DialogBoxW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDD_CHANGELOG), owner, changelog_proc);
}

/* --------------------------------------------------------------- update */

static void show_progress(HWND dlg, update_ctx *cx)
{
    if (cx->finished)
        return;
    long done, total;
    char ver[32], text[200];
    int phase = update_progress(&done, &total, ver, sizeof ver);
    HWND bar = GetDlgItem(dlg, IDC_UP_PROGRESS);
    switch (phase) {
    case UPDATE_PHASE_CHECKING:
        ui_set_text(dlg, IDC_UP_TEXT, TR("Checking for updates..."));
        SendMessageW(bar, PBM_SETPOS, 0, 0);
        break;
    case UPDATE_PHASE_DOWNLOADING:
        if (total > 0) {
            snprintf(text, sizeof text, TR("Downloading Bookr %s...  %.1f MB of %.1f MB"), ver,
                     (double)done / 1048576.0, (double)total / 1048576.0);
            SendMessageW(bar, PBM_SETPOS, (WPARAM)(done >= total ? 1000 : done * 1000 / total), 0);
        } else {
            snprintf(text, sizeof text, TR("Downloading Bookr %s...  %.1f MB"), ver,
                     (double)done / 1048576.0);
        }
        ui_set_text(dlg, IDC_UP_TEXT, text);
        break;
    case UPDATE_PHASE_INSTALLING:
        snprintf(text, sizeof text, TR("Installing Bookr %s..."), ver);
        ui_set_text(dlg, IDC_UP_TEXT, text);
        SendMessageW(bar, PBM_SETPOS, 1000, 0);
        break;
    default: break;
    }
}

static void finish(HWND dlg, update_ctx *cx, int result)
{
    cx->finished = true;
    KillTimer(dlg, TIMER_ID);
    HWND bar = GetDlgItem(dlg, IDC_UP_PROGRESS);
    if (result == UPDATE_INSTALLED) {
        char text[300];
        snprintf(text, sizeof text,
                 TR("Bookr %s has been downloaded and installed. Restart Bookr to start using it; "
                    "if not, it starts the next time Bookr opens."),
                 update_installed());
        ui_set_text(dlg, IDC_UP_TEXT, text);
        SendMessageW(bar, PBM_SETPOS, 1000, 0);
        EnableWindow(GetDlgItem(dlg, IDC_UP_RESTART), TRUE);
        SendMessageW(dlg, DM_SETDEFID, IDC_UP_RESTART, 0);
        SetFocus(GetDlgItem(dlg, IDC_UP_RESTART));
    } else {
        ui_set_text(dlg, IDC_UP_TEXT, update_message());
        SendMessageW(bar, PBM_SETPOS, result == UPDATE_LATEST ? 1000 : 0, 0);
    }
    /* the main window's status bar shows an installed version */
    PostMessageW(GetParent(dlg), WM_BOOKR_UPDATE, (WPARAM)result, 2);
}

static INT_PTR CALLBACK update_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    update_ctx *cx = (update_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        cx = (update_ctx *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        SendDlgItemMessageW(dlg, IDC_UP_PROGRESS, PBM_SETRANGE32, 0, 1000);
        update_set_notify(dlg);
        if (update_installed()[0]) { /* already done this session */
            finish(dlg, cx, UPDATE_INSTALLED);
            return TRUE;
        }
        if (cx->check && !update_start(dlg, true)) {
            /* a check is already running (the one at start): follow it */
        }
        show_progress(dlg, cx);
        SetTimer(dlg, TIMER_ID, 150, NULL);
        return TRUE;
    case WM_TIMER:
        if (wp == TIMER_ID) {
            show_progress(dlg, cx);
            return TRUE;
        }
        break;
    case WM_BOOKR_UPDATE:
        finish(dlg, cx, (int)wp);
        return TRUE;
    case WM_BOOKR_UPDATE_FOUND:
        return TRUE; /* already showing it */
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_UP_CHANGELOG: show_changelog(dlg); return TRUE;
        case IDC_UP_RESTART: EndDialog(dlg, 1); return TRUE;
        case IDCANCEL: EndDialog(dlg, 0); return TRUE;
        default: break;
        }
        break;
    case WM_DESTROY:
        KillTimer(dlg, TIMER_ID);
        update_set_notify(GetParent(dlg)); /* a check still running tells the main window */
        break;
    default: break;
    }
    return FALSE;
}

bool update_window(HWND owner, bool check)
{
    update_ctx cx = {check, false};
    return DialogBoxParamW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDD_UPDATE), owner, update_proc,
                           (LPARAM)&cx) == 1;
}
