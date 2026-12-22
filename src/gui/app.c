/* Bookr GUI - data folder snapshot and write transactions. */
#include "publish.h"
#include "gui.h"
#include "lan.h"

#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

wt_app g_app;
static uint64_t g_stamp; /* the data files when the snapshot was loaded */

static void report_open_error(wt_status st, const wt_db_error *err)
{
    if (err->file && err->line)
        ui_msg(g_app.main, MB_ICONERROR, TR("Cannot read %s, line %zu: %s.\n\nData folder: %s"),
               err->file, err->line, wt_status_str(st), g_app.dir);
    else if (err->file)
        ui_msg(g_app.main, MB_ICONERROR, TR("Cannot read %s: %s.\n\nData folder: %s"), err->file,
               wt_status_str(st), g_app.dir);
    else
        ui_error(g_app.main, TR("Cannot open the data folder"), st);
}

bool app_reload(void)
{
    g_stamp = lan_stamp(g_app.dir);
    if (g_app.loaded) {
        wt_db_close(&g_app.snap);
        g_app.loaded = false;
    }
    wt_db_error err;
    wt_status st = wt_db_open(&g_app.snap, g_app.dir, false, &err);
    if (st != WT_OK) {
        report_open_error(st, &err);
        /* keep a valid, empty snapshot so views can still draw */
        memset(&g_app.snap, 0, sizeof g_app.snap);
        wt_settings_defaults(&g_app.snap.settings);
        return false;
    }
    g_app.loaded = true;
    home_refresh(); /* its counters */
    return true;
}

bool app_begin(wt_db *db)
{
    wt_db_error err;
    HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
    wt_status st = wt_db_open(db, g_app.dir, true, &err);
    SetCursor(old);
    if (st != WT_OK) {
        report_open_error(st, &err);
        return false;
    }
    return true;
}

bool app_commit(wt_db *db)
{
    wt_status st = wt_db_save(db);
    if (st == WT_OK)
        wt_weblink_publish_async(db); /* the shop website, when set up */
    wt_db_close(db);
    if (st != WT_OK)
        ui_error(g_app.main, TR("Saving failed; your change was not saved"), st);
    app_reload();
    return st == WT_OK;
}

bool app_poll_changes(void)
{
    if (!g_app.dir[0] || lan_stamp(g_app.dir) == g_stamp)
        return false;
    app_reload();
    return true;
}

void app_abort(wt_db *db)
{
    wt_db_close(db);
}

bool app_set_folder(const char *dir, bool remember)
{
    wt_status st = wt_db_init_dir(dir);
    if (st != WT_OK) {
        ui_msg(g_app.main, MB_ICONERROR, TR("Cannot use %s as the data folder: %s."), dir,
               wt_status_str(st));
        return false;
    }
    if (strcmp(g_app.dir, dir) != 0)
        g_app.setup_ok = false; /* another folder: its own password */
    wt_strcpy(g_app.dir, sizeof g_app.dir, dir);

    /* remember it for next time (only when the user picked it) */
    HKEY key;
    if (remember && RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Bookr", 0, NULL, 0, KEY_WRITE, NULL,
                        &key, NULL) == ERROR_SUCCESS) {
        wchar_t *w = ui_wide(dir);
        RegSetValueExW(key, trw(L"DataFolder"), 0, REG_SZ, (const BYTE *)w,
                       (DWORD)((wcslen(w) + 1) * sizeof *w));
        free(w);
        RegCloseKey(key);
    }
    return app_reload();
}
