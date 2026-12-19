/* Bookr - Setup > Network ticket view: whether other PCs on the shop network
 * can open the tickets in a web browser, on which port, and its password. */
#include "gui.h"
#include "lan.h"

#include "strutil.h"

#include <stdio.h>
#include <string.h>

#define PW_UNCHANGED "\x01\x01\x01\x01\x01\x01\x01\x01"

static void show_addresses(HWND dlg)
{
    int port = 0;
    char addr[600];
    if (lan_running(&port)) {
        lan_addresses(port, addr, sizeof addr);
        if (!addr[0])
            snprintf(addr, sizeof addr, "http://<this PC's address>:%d/", port);
    } else {
        WT_SET(addr, "(turned off)");
    }
    ui_set_text(dlg, IDC_LAN_ADDR, addr);
}

static INT_PTR CALLBACK lan_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    bool *changed = (bool *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        const wt_settings *s = &g_app.snap.settings;
        ui_set_check(dlg, IDC_LAN_ON, s->lan_on);
        ui_set_int(dlg, IDC_LAN_PORT, s->lan_port);
        ui_set_text(dlg, IDC_LAN_PW, s->lan_hash[0] ? PW_UNCHANGED : "");
        show_addresses(dlg);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDOK: {
            int64_t port;
            char pw[256];
            if (!ui_get_int(dlg, IDC_LAN_PORT, 8080, 1, &port, "Port") ||
                !ui_get_text(dlg, IDC_LAN_PW, pw, sizeof pw, "Password"))
                break;
            if (port > 65535) {
                ui_msg(dlg, MB_ICONWARNING, TR("The port is a number from 1 to 65535 (usually 8080)."));
                break;
            }
            bool on = ui_get_check(dlg, IDC_LAN_ON);
            bool keep = strcmp(pw, PW_UNCHANGED) == 0;
            char hash[WT_HASH_TEXT_MAX] = "";
            if (!keep && pw[0]) {
                if (wt_password_validate(pw) != WT_OK ||
                    wt_password_hash(pw, hash) != WT_OK) {
                    SecureZeroMemory(pw, sizeof pw);
                    ui_msg(dlg, MB_ICONWARNING, TR("The password needs 4 to 64 characters."));
                    break;
                }
            }
            SecureZeroMemory(pw, sizeof pw);
            if (on && !keep && !hash[0] &&
                ui_msg(dlg, MB_YESNO | MB_ICONQUESTION,
                       TR("With no password, anyone on the shop network can read and change the "
                       "tickets. Use no password?")) != IDYES)
                break;

            /* open the port first, so a clash is reported before saving */
            char err[300];
            if (!lan_apply(on, g_app.dir, (int)port, err, sizeof err)) {
                ui_msg(dlg, MB_ICONERROR, "%s", err);
                break;
            }
            wt_db db;
            if (!app_begin(&db))
                break;
            db.settings.lan_on = on;
            db.settings.lan_port = (int)port;
            if (!keep)
                WT_SET(db.settings.lan_hash, hash);
            if (app_commit(&db)) {
                *changed = true;
                show_addresses(dlg);
                if (on) {
                    char addr[600];
                    GetDlgItemTextA(dlg, IDC_LAN_ADDR, addr, sizeof addr);
                    ui_msg(dlg, MB_ICONINFORMATION,
                           TR("The network ticket view is on. On the other PCs, open:\n\n%s"), addr);
                }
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

bool dlg_lan_setup(HWND owner)
{
    bool changed = false;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_LAN), owner, lan_proc, (LPARAM)&changed);
    return changed;
}
