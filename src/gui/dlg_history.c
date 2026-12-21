/* Bookr GUI - a ticket's history: who changed what on it, and when. See
 * activity.h. */
#include "gui.h"

#include "activity.h"
#include "strutil.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    char number[WT_TICKET_NO_LEN + 1];
} history_ctx;

static void fill(HWND dlg, const history_ctx *cx)
{
    HWND lv = GetDlgItem(dlg, IDC_HI_LIST);
    static const wchar_t *const cols[] = {TRW_NOOP(L"When"), TRW_NOOP(L"Who"),
                                          TRW_NOOP(L"Change")};
    static const int widths[] = {100, 110, 420};
    ui_lv_setup(lv, cols, widths, 3);

    wt_activity *list;
    size_t n;
    wt_status st = wt_activity_load(g_app.dir, cx->number, &list, &n);
    if (st != WT_OK) {
        ui_set_text(dlg, IDC_HI_HEAD, TR("The history couldn't be read."));
        return;
    }
    /* newest at the top */
    for (size_t i = n; i-- > 0;) {
        char d[9], t[6], when[20], text[1200];
        wt_date_format_short(list[i].date, g_app.snap.settings.date_order, d);
        wt_time_format(list[i].time, t);
        snprintf(when, sizeof when, "%s %s", d, t);
        wt_activity_text(&list[i], &g_app.snap.settings, text, sizeof text);
        const char *cells[] = {when, list[i].who, text};
        ui_lv_add(lv, (LPARAM)i, cells, 3);
    }
    /* fit When and Who to their text; the last column, Change, then fills the rest */
    for (int c = 0; c < 2; c++) {
        ListView_SetColumnWidth(lv, c, LVSCW_AUTOSIZE_USEHEADER);
        ListView_SetColumnWidth(lv, c, ListView_GetColumnWidth(lv, c) + ui_scale(lv, 12));
    }
    ListView_SetColumnWidth(lv, 2, LVSCW_AUTOSIZE_USEHEADER);
    char head[200];
    const wt_ticket *tk = wt_db_ticket(&g_app.snap, cx->number);
    if (n == 0)
        snprintf(head, sizeof head, TR("Ticket %s: no changes recorded yet."), cx->number);
    else
        snprintf(head, sizeof head, TR("Ticket %s, %s: every change, newest first."), cx->number,
                 tk ? tk->description : "");
    ui_set_text(dlg, IDC_HI_HEAD, head);
    wt_activity_free(list, n);
}

static INT_PTR CALLBACK history_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    switch (msg) {
    case WM_INITDIALOG:
        fill(dlg, (const history_ctx *)lp);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDCANCEL || LOWORD(wp) == IDOK)
            EndDialog(dlg, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

void dlg_history(HWND owner, const char *ticket_no)
{
    history_ctx cx;
    WT_SET(cx.number, ticket_no);
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_HISTORY), owner, history_proc, (LPARAM)&cx);
}
