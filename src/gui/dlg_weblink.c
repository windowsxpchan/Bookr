/* Bookr - Setup > WebLink upload (FTP): the shop website's FTP account, and
 * whether the WebLink files go up after every change. */
#include "gui.h"

#include "date.h"
#include "publish.h"
#include "strutil.h"

#include <stdio.h>
#include <string.h>

#define PW_UNCHANGED "\x01\x01\x01\x01\x01\x01\x01\x01"

/* The account in the dialog into s; the password field into pw. */
static bool read_account(HWND dlg, wt_settings *s, char *pw, size_t pwsize)
{
    int64_t port;
    if (!ui_get_text(dlg, IDC_WL_HOST, s->ftp_host, sizeof s->ftp_host, "Server") ||
        !ui_get_int(dlg, IDC_WL_PORT, 21, 1, &port, "Port") ||
        !ui_get_text(dlg, IDC_WL_USER, s->ftp_user, sizeof s->ftp_user, "User name") ||
        !ui_get_text(dlg, IDC_WL_PASSWORD, pw, pwsize, "Password") ||
        !ui_get_text(dlg, IDC_WL_FOLDER, s->ftp_folder, sizeof s->ftp_folder, "Folder"))
        return false;
    if (port > 65535) {
        ui_msg(dlg, MB_ICONWARNING, TR("The port is a number from 1 to 65535 (usually 21)."));
        return false;
    }
    s->ftp_port = (int)port;
    s->ftp_auto = ui_get_check(dlg, IDC_WL_AUTO);
    s->ftp_tls = ui_get_check(dlg, IDC_WL_TLS);
    s->weblink_protect = ui_get_check(dlg, IDC_WL_PROTECT);
    if (s->ftp_auto && !s->ftp_host[0]) {
        ui_msg(dlg, MB_ICONWARNING, TR("Give the FTP server to upload automatically."));
        return false;
    }
    return true;
}

static void show_status(HWND dlg)
{
    char st[400];
    wt_weblink_publish_status(st, sizeof st);
    ui_set_text(dlg, IDC_WL_STATUS, st);
}

static INT_PTR CALLBACK weblink_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    bool *changed = (bool *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        const wt_settings *s = &g_app.snap.settings;
        char pw[256];
        ui_set_text(dlg, IDC_WL_HOST, s->ftp_host);
        ui_set_int(dlg, IDC_WL_PORT, s->ftp_port);
        ui_set_text(dlg, IDC_WL_USER, s->ftp_user);
        bool have = wt_ftp_password_load(pw, sizeof pw) && pw[0];
        SecureZeroMemory(pw, sizeof pw);
        ui_set_text(dlg, IDC_WL_PASSWORD, have ? PW_UNCHANGED : "");
        ui_set_text(dlg, IDC_WL_FOLDER, s->ftp_folder);
        ui_set_check(dlg, IDC_WL_AUTO, s->ftp_auto);
        ui_set_check(dlg, IDC_WL_TLS, s->ftp_tls);
        ui_set_check(dlg, IDC_WL_PROTECT, s->weblink_protect);
        show_status(dlg);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_WL_UPLOAD: {
            wt_db tmp = g_app.snap; /* read only: the settings below replace the saved ones */
            char pw[256], err[400];
            if (!read_account(dlg, &tmp.settings, pw, sizeof pw))
                break;
            HCURSOR old = SetCursor(LoadCursorW(NULL, IDC_WAIT));
            ui_set_text(dlg, IDC_WL_STATUS, TR("Uploading..."));
            UpdateWindow(dlg);
            wt_status st = wt_weblink_publish(&tmp, strcmp(pw, PW_UNCHANGED) == 0 ? NULL : pw,
                                              err, sizeof err);
            SetCursor(old);
            SecureZeroMemory(pw, sizeof pw);
            if (st == WT_OK) {
                char t[6], line[80];
                wt_time_format(wt_time_now(), t);
                snprintf(line, sizeof line, TR("Uploaded the WebLink files at %s."), t);
                ui_set_text(dlg, IDC_WL_STATUS, line);
            } else {
                ui_set_text(dlg, IDC_WL_STATUS, TR("The upload failed."));
                ui_msg(dlg, MB_ICONERROR, TR("The WebLink files weren't uploaded.\n\n%s"),
                       err[0] ? err : wt_status_str(st));
            }
            break;
        }
        case IDOK: {
            char pw[256];
            wt_db db;
            wt_settings s = g_app.snap.settings;
            if (!read_account(dlg, &s, pw, sizeof pw))
                break;
            if (strcmp(pw, PW_UNCHANGED) != 0 && wt_ftp_password_save(pw) != WT_OK)
                ui_msg(dlg, MB_ICONERROR, TR("The password couldn't be saved on this PC."));
            SecureZeroMemory(pw, sizeof pw);
            if (!app_begin(&db))
                break;
            WT_SET(db.settings.ftp_host, s.ftp_host);
            db.settings.ftp_port = s.ftp_port;
            WT_SET(db.settings.ftp_user, s.ftp_user);
            WT_SET(db.settings.ftp_folder, s.ftp_folder);
            db.settings.ftp_auto = s.ftp_auto;
            db.settings.ftp_tls = s.ftp_tls;
            db.settings.weblink_protect = s.weblink_protect;
            if (app_commit(&db)) {
                *changed = true;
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

bool dlg_weblink_setup(HWND owner)
{
    bool changed = false;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_WEBLINK), owner, weblink_proc,
                    (LPARAM)&changed);
    return changed;
}
