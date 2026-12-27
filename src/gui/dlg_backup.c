/* Bookr GUI - File > Back up data, File > Restore backup, and the
 * offer to back up when the program closes (see backup.h). */
#include "gui.h"

#include "backup.h"
#include "date.h"
#include "strutil.h"

#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Windows' folder picker; false if cancelled. */
bool ui_pick_folder(HWND owner, const wchar_t *title, char *out, size_t size)
{
    BROWSEINFOW bi = {0};
    bi.hwndOwner = owner;
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX;
    theme_suspend(true); /* Windows' own folder picker keeps its look */
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    theme_suspend(false);
    if (!pidl)
        return false;
    wchar_t path[MAX_PATH];
    bool ok = SHGetPathFromIDListW(pidl, path) != 0;
    CoTaskMemFree(pidl);
    if (ok) {
        char *s = ui_utf8(path);
        ok = wt_strcpy(out, size, s);
        free(s);
    }
    return ok;
}

/* Back up to dest now; tells the user how it went. */
static bool backup_now(HWND owner, const char *dest)
{
    char folder[1024];
    HCURSOR old = SetCursor(LoadCursorW(NULL, IDC_WAIT));
    wt_status st = wt_backup_make(g_app.dir, dest, WT_GUI_VERSION, folder, sizeof folder);
    SetCursor(old);
    if (st == WT_ERR_INVALID) {
        ui_msg(owner, MB_ICONWARNING,
               TR("Choose a folder other than the data folder itself, such as a flash drive."));
        return false;
    }
    if (st != WT_OK) {
        ui_msg(owner, MB_ICONERROR, TR("Backing up to %s failed: %s."), dest, wt_status_str(st));
        return false;
    }
    wt_backup_info info;
    wt_backup_check(folder, &info);
    ui_msg(owner, MB_ICONINFORMATION,
           TR("Backed up %zu data files (%zu tickets, %zu customers, %zu stock items) to:\n\n%s"),
           info.files, info.tickets, info.customers, info.stock, folder);
    return true;
}

/* ---- the daily automatic backup ----
 * Made on a thread of its own, so a slow flash drive never holds Bookr up. */

typedef struct {
    char dir[sizeof g_app.dir];
    char dest[241];
    HWND wnd;
} auto_job;

static HANDLE s_auto;     /* the thread, while one runs */
static ULONGLONG s_next;  /* when to look again */
static char s_told[11];   /* the day a problem was last reported */
static bool s_problem;    /* one is waiting to be reported */
static wt_status s_why;

static void tell_problem(HWND owner);

static DWORD WINAPI auto_backup(LPVOID arg)
{
    auto_job *j = arg;
    bool made, instead;
    wt_status st = wt_backup_auto(j->dir, j->dest, WT_GUI_VERSION, &made, &instead);
    if (st != WT_ERR_BUSY && (st != WT_OK || instead))
        PostMessageW(j->wnd, WM_APP_BACKUP, (WPARAM)st, 0);
    free(j);
    return 0;
}

void backup_tick(HWND wnd)
{
    if (s_auto && WaitForSingleObject(s_auto, 0) == WAIT_OBJECT_0) {
        CloseHandle(s_auto);
        s_auto = NULL;
    }
    if (s_problem && IsWindowEnabled(wnd) && GetLastActivePopup(wnd) == wnd)
        tell_problem(wnd);
    ULONGLONG now = GetTickCount64();
    const wt_settings *s = &g_app.snap.settings;
    if (s_auto || now < s_next || !g_app.loaded || !s->backup_auto)
        return;
    s_next = now + 10 * 60000; /* it does nothing once today's is made */
    auto_job *j = calloc(1, sizeof *j);
    if (!j)
        return;
    WT_SET(j->dir, g_app.dir);
    WT_SET(j->dest, s->backup_folder);
    j->wnd = wnd;
    s_auto = CreateThread(NULL, 0, auto_backup, j, 0, NULL);
    if (!s_auto)
        free(j);
}

void backup_look_again(void)
{
    s_next = 0;
}

void backup_wait(void)
{
    if (s_auto) {
        WaitForSingleObject(s_auto, 30000);
        CloseHandle(s_auto);
        s_auto = NULL;
    }
}

/* WM_APP_BACKUP: today's backup failed, or went in the data folder instead.
 * Said once a day. */
void backup_report(wt_status st)
{
    char day[11];
    wt_date_format(wt_date_today(), day);
    if (strcmp(day, s_told) == 0)
        return;
    WT_SET(s_told, day);
    s_why = st;
    s_problem = true;
}

static void tell_problem(HWND owner)
{
    s_problem = false;
    if (s_why != WT_OK)
        ui_msg(owner, MB_ICONWARNING,
               TR("Today's automatic backup failed: %s.\n\nMake one yourself with File > Back up "
               "data, and check the folder there."),
               wt_status_str(s_why));
    else
        ui_msg(owner, MB_ICONWARNING,
               TR("Today's automatic backup couldn't be made in %s, so it is in the data folder's "
               "backups folder instead. That won't help if this disk fails.\n\nIs the flash drive "
               "plugged in? File > Back up data shows the folder."),
               g_app.snap.settings.backup_folder);
}

/* Save the backup folder and reminder setting if they changed. */
static bool save_choice(const char *folder, bool prompt, bool daily)
{
    const wt_settings *s = &g_app.snap.settings;
    if (strcmp(s->backup_folder, folder) == 0 && s->backup_prompt == prompt &&
        s->backup_auto == daily)
        return true;
    wt_db db;
    if (!app_begin(&db))
        return false;
    WT_SET(db.settings.backup_folder, folder);
    db.settings.backup_prompt = prompt;
    db.settings.backup_auto = daily;
    backup_look_again();
    return app_commit(&db);
}

static INT_PTR CALLBACK backup_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    switch (msg) {
    case WM_INITDIALOG:
        ui_set_text(dlg, IDC_BK_FOLDER, g_app.snap.settings.backup_folder);
        ui_set_check(dlg, IDC_BK_PROMPT, g_app.snap.settings.backup_prompt);
        ui_set_check(dlg, IDC_BK_AUTO, g_app.snap.settings.backup_auto);
        SendDlgItemMessageW(dlg, IDC_BK_FOLDER, EM_SETLIMITTEXT, 240, 0);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_BK_BROWSE: {
            char folder[241];
            if (ui_pick_folder(dlg, trw(L"Choose where to keep backups (a flash drive is best):"),
                               folder, sizeof folder))
                ui_set_text(dlg, IDC_BK_FOLDER, folder);
            break;
        }
        case IDOK:
        case IDCANCEL: {
            char folder[241];
            if (!ui_get_text(dlg, IDC_BK_FOLDER, folder, sizeof folder, "The backup folder"))
                break;
            bool prompt = ui_get_check(dlg, IDC_BK_PROMPT);
            if (LOWORD(wp) == IDOK && !folder[0]) {
                ui_msg(dlg, MB_ICONWARNING, TR("Choose the folder to back up to."));
                SetFocus(GetDlgItem(dlg, IDC_BK_FOLDER));
                break;
            }
            if (prompt && !folder[0]) {
                ui_msg(dlg, MB_ICONWARNING,
                       TR("Choose the folder to back up to, so Bookr knows where to put the "
                       "backup when it closes."));
                break;
            }
            if (!save_choice(folder, prompt, ui_get_check(dlg, IDC_BK_AUTO)))
                break;
            if (LOWORD(wp) == IDOK && !backup_now(dlg, folder))
                break;
            EndDialog(dlg, LOWORD(wp));
            break;
        }
        }
        return TRUE;
    }
    return FALSE;
}

void dlg_backup(HWND owner)
{
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_BACKUP), owner, backup_proc, 0);
}

bool dlg_restore(HWND owner)
{
    char folder[1024];
    if (!ui_pick_folder(owner,
                        trw(L"Choose the backup to restore: a \"Bookr backup\" folder (or the "
                        L"\"Before restore\" folder in the data folder's backups folder, to undo "
                        L"a restore)."),
                        folder, sizeof folder))
        return false;
    wt_backup_info info;
    wt_status st = wt_backup_check(folder, &info);
    if (st == WT_ERR_NOT_FOUND) {
        ui_msg(owner, MB_ICONWARNING,
               TR("There is no Bookr data in %s. Choose the \"Bookr backup\" folder "
               "itself."),
               folder);
        return false;
    }
    if (st != WT_OK) {
        ui_msg(owner, MB_ICONERROR,
               TR("That backup can't be read (%s), so it was not restored. Your data is "
               "unchanged."),
               wt_status_str(st));
        return false;
    }
    char made[80] = "";
    if (info.made[0])
        snprintf(made, sizeof made, TR(", made %s"), info.made);
    if (ui_msg(owner, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2,
               TR("Restore this backup%s?\n\n%s\n%zu tickets, %zu customers, %zu stock items.\n\n"
               "It replaces all the current data, on every computer that shares the data folder. "
               "The data as it is now is kept in the data folder's backups folder first."),
               made, folder, info.tickets, info.customers, info.stock) != IDYES)
        return false;
    char undo[1024];
    HCURSOR old = SetCursor(LoadCursorW(NULL, IDC_WAIT));
    st = wt_backup_restore(g_app.dir, folder, WT_GUI_VERSION, undo, sizeof undo);
    SetCursor(old);
    app_reload();
    if (st == WT_ERR_INVALID) {
        ui_msg(owner, MB_ICONWARNING, TR("That is the data folder itself: choose a backup."));
        return false;
    }
    if (st != WT_OK) {
        ui_msg(owner, MB_ICONERROR, TR("Restoring failed: %s.%s"), wt_status_str(st),
               undo[0] ? "" : TR(" Your data is unchanged."));
        return true;
    }
    ui_msg(owner, MB_ICONINFORMATION,
           TR("Restored. The data as it was before is kept in:\n\n%s\n\nTo undo, restore that "
           "folder."),
           undo);
    return true;
}

bool ui_backup_on_close(HWND owner)
{
    const wt_settings *s = &g_app.snap.settings;
    if (!g_app.loaded || !s->backup_prompt || !s->backup_folder[0])
        return true;
    int r = ui_msg(owner, MB_YESNOCANCEL | MB_ICONQUESTION,
                   TR("Back up the data to %s before closing?"), s->backup_folder);
    if (r == IDCANCEL)
        return false;
    if (r == IDNO)
        return true;
    char dest[241];
    wt_strcpy(dest, sizeof dest, s->backup_folder);
    if (backup_now(owner, dest))
        return true;
    return ui_msg(owner, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2,
                  TR("Close Bookr without a backup?")) == IDYES;
}
