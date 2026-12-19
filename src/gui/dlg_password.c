/* Bookr GUI - the setup password, as in the original: asked for when
 * the program starts (Continue goes on without the setup commands), again
 * from the toolbar's Log on button, and before any protected area; and
 * Setup > Passwords to set it and choose what it protects. */
#include "gui.h"

#include "strutil.h"

#include <stdio.h>
#include <string.h>

static const int k_area_ids[] = {IDC_PW_AREA1, IDC_PW_AREA1 + 1, IDC_PW_AREA1 + 2,
                                 IDC_PW_AREA1 + 3, IDC_PW_AREA1 + 4, IDC_PW_AREA1 + 5,
                                 IDC_PW_AREA1 + 6, IDC_PW_AREA1 + 7};

typedef struct {
    bool startup;   /* Continue instead of Cancel */
    const char *why; /* what it is needed for, or NULL */
} ask_ctx;

static void wipe(HWND dlg, int id)
{
    SetDlgItemTextW(dlg, id, L"");
}

static INT_PTR CALLBACK ask_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_INITDIALOG: {
        ask_ctx *a = (ask_ctx *)lp;
        SendDlgItemMessageW(dlg, IDC_SP_PW, EM_SETLIMITTEXT, WT_PASSWORD_MAX, 0);
        SendDlgItemMessageW(dlg, IDC_SP_ICON, STM_SETICON,
                            (WPARAM)LoadIconW(NULL, IDI_INFORMATION), 0);
        if (a->startup) {
            ui_set_text(dlg, IDCANCEL, TR("&Continue"));
            ui_set_text(dlg, IDC_SP_INFO,
                        TR("To use Bookr without the setup commands (tickets, customers, "
                        "sales and the rest of the everyday work), click Continue."));
        } else {
            char info[200];
            snprintf(info, sizeof info, TR("%s needs the setup password."),
                     a->why ? a->why : TR("This"));
            ui_set_text(dlg, IDC_SP_INFO, info);
        }
        SetFocus(GetDlgItem(dlg, IDC_SP_PW));
        return FALSE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDOK: {
            char pw[WT_PASSWORD_MAX + 1] = "";
            wchar_t w[WT_PASSWORD_MAX + 1];
            GetDlgItemTextW(dlg, IDC_SP_PW, w, WT_PASSWORD_MAX + 1);
            if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, pw, sizeof pw, NULL, NULL))
                pw[0] = '\0';
            SecureZeroMemory(w, sizeof w);
            bool ok = wt_db_check_setup_password(&g_app.snap, pw);
            SecureZeroMemory(pw, sizeof pw);
            wipe(dlg, IDC_SP_PW);
            if (!ok) {
                Sleep(800); /* slows down guessing */
                ui_msg(dlg, MB_ICONWARNING, TR("That is not the setup password."));
                SetFocus(GetDlgItem(dlg, IDC_SP_PW));
                break;
            }
            EndDialog(dlg, IDOK);
            break;
        }
        case IDCANCEL: EndDialog(dlg, IDCANCEL); break;
        }
        return TRUE;
    }
    return FALSE;
}

static bool ask(HWND owner, bool startup, const char *why)
{
    ask_ctx a = {startup, why};
    bool ok = DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_SETUP_PW), owner, ask_proc,
                              (LPARAM)&a) == IDOK;
    if (ok)
        g_app.setup_ok = true;
    return ok;
}

bool ui_unlock(HWND owner, wt_area area)
{
    if (g_app.setup_ok || !wt_db_needs_setup(&g_app.snap, area))
        return true;
    char why[120];
    snprintf(why, sizeof why, "%s", area == WT_AREA_SETUP ? TR("The Setup menu") : wt_area_label(area));
    char *colon = strchr(why, ':'); /* "Accounts: payments..." -> "Accounts" */
    if (colon)
        *colon = '\0';
    bool ok = ask(owner, false, why);
    if (ok)
        SendMessageW(g_app.main, WM_COMMAND, IDM_REFRESH_STATUS, 0);
    return ok;
}

void ui_startup_password(HWND owner)
{
    if (wt_db_has_setup_password(&g_app.snap) && !g_app.setup_ok)
        ask(owner, true, NULL);
}

void ui_logon(HWND owner)
{
    if (g_app.setup_ok) {
        g_app.setup_ok = false;
        ui_msg(owner, MB_ICONINFORMATION,
               TR("Logged off: the setup commands need the password again."));
    } else if (!wt_db_has_setup_password(&g_app.snap)) {
        ui_msg(owner, MB_ICONINFORMATION,
               TR("There is no setup password yet, so nothing is locked. Setup > Passwords sets "
               "one."));
    } else {
        ask(owner, false, TR("Logging on"));
    }
}

/* ------------------------------------------------------ Setup > Passwords */

static void read_pw(HWND dlg, int id, char *out, size_t size)
{
    wchar_t w[WT_PASSWORD_MAX + 2];
    GetDlgItemTextW(dlg, id, w, WT_PASSWORD_MAX + 2);
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)size, NULL, NULL))
        out[0] = '\0';
    SecureZeroMemory(w, sizeof w);
}

static void show_state(HWND dlg)
{
    bool has = wt_db_has_setup_password(&g_app.snap);
    ui_set_text(dlg, IDC_PW_STATE,
                has ? TR("A setup password is set. Type a new one only to change it.")
                    : TR("There is no setup password: nothing is protected. Type one to set it."));
    ui_enable(dlg, IDC_PW_REMOVE, has);
}

static INT_PTR CALLBACK pw_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    bool *changed = (bool *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        SendDlgItemMessageW(dlg, IDC_PW_NEW, EM_SETLIMITTEXT, WT_PASSWORD_MAX, 0);
        SendDlgItemMessageW(dlg, IDC_PW_AGAIN, EM_SETLIMITTEXT, WT_PASSWORD_MAX, 0);
        for (int i = 0; i < (int)WT_ARRAY_LEN(k_area_ids); i++) {
            ui_set_text(dlg, k_area_ids[i], wt_area_label((wt_area)(i + 1)));
            ui_set_check(dlg, k_area_ids[i], (g_app.snap.protect >> (i + 1)) & 1u);
        }
        show_state(dlg);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDOK: {
            char p1[WT_PASSWORD_MAX + 2], p2[WT_PASSWORD_MAX + 2];
            read_pw(dlg, IDC_PW_NEW, p1, sizeof p1);
            read_pw(dlg, IDC_PW_AGAIN, p2, sizeof p2);
            bool newpw = p1[0] || p2[0];
            const char *problem = NULL;
            if (newpw && strcmp(p1, p2) != 0)
                problem = TR("The two passwords are different. Type the same one in both boxes.");
            else if (newpw && wt_password_validate(p1) != WT_OK)
                problem = TR("A password is 4 to 64 characters.");
            else if (!newpw && !wt_db_has_setup_password(&g_app.snap))
                problem = TR("Type the new setup password in both boxes.");
            if (problem) {
                SecureZeroMemory(p1, sizeof p1);
                SecureZeroMemory(p2, sizeof p2);
                ui_msg(dlg, MB_ICONWARNING, "%s", problem);
                SetFocus(GetDlgItem(dlg, IDC_PW_NEW));
                break;
            }
            unsigned bits = 0;
            for (int i = 0; i < (int)WT_ARRAY_LEN(k_area_ids); i++)
                if (ui_get_check(dlg, k_area_ids[i]))
                    bits |= 1u << (i + 1);
            wt_db db;
            wt_status st = WT_OK;
            if (app_begin(&db)) {
                if (newpw)
                    st = wt_db_set_setup_password(&db, p1);
                db.protect = bits;
                if (st != WT_OK) {
                    app_abort(&db);
                    ui_error(dlg, TR("Setting the password failed"), st);
                } else if (app_commit(&db)) {
                    *changed = true;
                    g_app.setup_ok = true; /* whoever set it knows it */
                    EndDialog(dlg, IDOK);
                }
            }
            SecureZeroMemory(p1, sizeof p1);
            SecureZeroMemory(p2, sizeof p2);
            break;
        }
        case IDC_PW_REMOVE: {
            if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2,
                       TR("Remove the setup password? Everyone will be able to use every part of "
                       "Bookr.")) != IDYES)
                break;
            wt_db db;
            if (!app_begin(&db))
                break;
            wt_db_set_setup_password(&db, NULL);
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

bool dlg_passwords(HWND owner)
{
    bool changed = false;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_PASSWORDS), owner, pw_proc,
                    (LPARAM)&changed);
    return changed;
}
