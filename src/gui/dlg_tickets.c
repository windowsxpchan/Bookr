/* Bookr GUI - the "Open tickets" popup: every ticket, filtered to all,
 * completed or pending ones, with rows coloured by state (pending blue,
 * completed green, closed white). */
#include "gui.h"

#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SHOW_ALL, SHOW_COMPLETED, SHOW_PENDING };

typedef struct {
    HWND list;
    int sort_col;
    bool sort_desc;
    bool changed; /* something was saved: the main window refreshes */
    HBRUSH key_brush[3];
    bool focus_search; /* opened as "Edit ticket": start in the search box */
    bool notify;       /* opened as "Notify a customer": completed tickets first */
} list_ctx;

static bool wanted(const wt_ticket *t, int show)
{
    switch (show) {
    case SHOW_COMPLETED: return ui_ticket_state_of(t) == UI_TICKET_COMPLETED;
    case SHOW_PENDING: return ui_ticket_state_of(t) == UI_TICKET_PENDING;
    default: return true;
    }
}

static bool matches(const wt_db *db, const wt_ticket *t, const char *q)
{
    if (!*q || wt_ticket_matches(t, q))
        return true;
    for (size_t k = 0; k < db->ncustomers; k++)
        if (db->customers[k].number == t->customer_no)
            return wt_icontains(db->customers[k].name, q);
    return false;
}

static void fill(HWND dlg, list_ctx *cx)
{
    /* keep the selected ticket selected */
    wchar_t key[64] = L"";
    int sel = ui_lv_selected(cx->list);
    if (sel >= 0)
        ListView_GetItemText(cx->list, sel, 0, key, 64);

    int show = (int)SendDlgItemMessageW(dlg, IDC_TL_FILTER, CB_GETCURSEL, 0, 0);
    char q[128];
    if (!ui_get_text(dlg, IDC_TL_SEARCH, q, sizeof q, "Search"))
        q[0] = 0;
    wt_trim(q);

    SendMessageW(cx->list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(cx->list);
    const wt_db *db = &g_app.snap;
    int n = 0;
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (wanted(t, show) && matches(db, t, q)) {
            ui_lv_add_ticket(cx->list, i);
            n++;
        }
    }
    if (cx->sort_col >= 0)
        ui_lv_sort(cx->list, cx->sort_col, cx->sort_desc);
    int pick = 0;
    for (int i = 0; key[0] && i < n; i++) {
        wchar_t k[64];
        ListView_GetItemText(cx->list, i, 0, k, 64);
        if (wcscmp(k, key) == 0) {
            pick = i;
            break;
        }
    }
    ui_lv_select(cx->list, pick);
    SendMessageW(cx->list, WM_SETREDRAW, TRUE, 0);

    static const char *const what[3][2] = {
        {TR_NOOP("%d tickets"), TR_NOOP("%d ticket")},
        {TR_NOOP("%d completed tickets"), TR_NOOP("%d completed ticket")},
        {TR_NOOP("%d pending tickets"), TR_NOOP("%d pending ticket")}};
    char text[64];
    snprintf(text, sizeof text, TR(what[show < 0 ? 0 : show][n == 1]), n);
    ui_set_text(dlg, IDC_TL_COUNT, text);
    ui_enable(dlg, IDOK, n > 0);
}

/* Delete the selected ticket, after asking. */
static void delete_selected(HWND dlg, list_ctx *cx)
{
    int i = ui_lv_selected(cx->list);
    size_t idx = i < 0 ? SIZE_MAX : (size_t)ui_lv_tag(cx->list, i);
    if (idx >= g_app.snap.ntickets) {
        ui_msg(dlg, MB_ICONINFORMATION, TR("Choose the ticket to delete first."));
        return;
    }
    if (!ui_unlock(dlg, WT_AREA_REMOVE))
        return;
    char num[WT_TICKET_NO_LEN + 1], desc[48];
    WT_SET(num, g_app.snap.tickets[idx].number);
    WT_SET(desc, g_app.snap.tickets[idx].description);
    if (ui_msg(dlg, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2,
               TR("Delete ticket %s (%s)?\n\nIts charges, notices sent, time clock entries and "
               "scheduled work go with it, and any stock it used goes back into stock. "
               "This can't be undone."),
               num, desc) != IDYES)
        return;
    wt_db db;
    if (!app_begin(&db))
        return;
    size_t back = 0;
    wt_status st = wt_db_remove_ticket(&db, num, &back);
    if (st != WT_OK) {
        app_abort(&db);
        if (st == WT_ERR_CONFLICT)
            ui_msg(dlg, MB_ICONINFORMATION,
                   TR("Ticket %s has an account payment against it. Cancel the payment first "
                   "(Accounts > Cancel payment)."),
                   num);
        else
            ui_msg(dlg, MB_ICONERROR, TR("The ticket could not be deleted: %s."), wt_status_str(st));
        return;
    }
    if (!app_commit(&db))
        return;
    cx->changed = true;
    fill(dlg, cx);
    if (back)
        ui_msg(dlg, MB_ICONINFORMATION, TR("Ticket %s deleted. %zu stock item%s went back into stock."),
               num, back, back == 1 ? "" : "s");
}

static void open_selected(HWND dlg, list_ctx *cx)
{
    int i = ui_lv_selected(cx->list);
    if (i < 0)
        return;
    size_t idx = (size_t)ui_lv_tag(cx->list, i);
    if (idx >= g_app.snap.ntickets)
        return;
    char num[WT_TICKET_NO_LEN + 1];
    WT_SET(num, g_app.snap.tickets[idx].number);
    if (dlg_ticket(dlg, num))
        cx->changed = true;
    fill(dlg, cx); /* the snapshot was reloaded: indexes may have moved */
}

/* Enter in the search box opens the selected (or first) ticket. */
static LRESULT CALLBACK search_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id,
                                    DWORD_PTR ref)
{
    (void)id;
    list_ctx *cx = (list_ctx *)ref;
    if (msg == WM_KEYDOWN && wp == VK_DOWN) {
        SetFocus(cx->list);
        return 0;
    }
    if (msg == WM_GETDLGCODE && wp == VK_RETURN)
        return DLGC_WANTALLKEYS;
    if (msg == WM_KEYDOWN && wp == VK_RETURN) {
        open_selected(GetParent(h), cx);
        return 0;
    }
    if (msg == WM_CHAR && wp == L'\r')
        return 0; /* no beep */
    return DefSubclassProc(h, msg, wp, lp);
}

static INT_PTR CALLBACK list_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    list_ctx *cx = (list_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        cx = (list_ctx *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)cx);
        cx->list = GetDlgItem(dlg, IDC_TL_LIST);
        cx->sort_col = -1;
        for (int s = 0; s < 3; s++)
            cx->key_brush[s] = CreateSolidBrush(ui_ticket_colour((ui_ticket_state)s));
        ui_combo_add(dlg, IDC_TL_FILTER, TR("All tickets"));
        ui_combo_add(dlg, IDC_TL_FILTER, TR("Completed"));
        ui_combo_add(dlg, IDC_TL_FILTER, TR("Pending"));
        SendDlgItemMessageW(dlg, IDC_TL_FILTER, CB_SETCURSEL, cx->notify ? SHOW_COMPLETED : SHOW_ALL, 0);
        if (cx->notify)
            SetWindowTextW(dlg, trw(L"Notify a customer: choose the ticket"));
        SendDlgItemMessageW(dlg, IDC_TL_SEARCH, EM_LIMITTEXT, 100, 0);
        SendDlgItemMessageW(dlg, IDC_TL_SEARCH, EM_SETCUEBANNER, TRUE,
                            (LPARAM)trw(L"Number, description, make or customer"));
        SetWindowSubclass(GetDlgItem(dlg, IDC_TL_SEARCH), search_proc, 1, (DWORD_PTR)cx);
        ui_lv_setup_tickets(cx->list);
        fill(dlg, cx);
        SetTimer(dlg, 1, 3000, NULL); /* live: tickets changed elsewhere */
        SetFocus(cx->focus_search ? GetDlgItem(dlg, IDC_TL_SEARCH) : cx->list);
        return FALSE; /* focus set */
    }
    case WM_CTLCOLORSTATIC: {
        int id = GetDlgCtrlID((HWND)lp);
        if (id == IDC_TL_KEY_STOPPED) {
            SetBkColor((HDC)wp, theme_colour(TC_STOPPED));
            SetTextColor((HDC)wp, theme_text_on(theme_colour(TC_STOPPED)));
            return (INT_PTR)theme_brush(TC_STOPPED);
        }
        int s = id == IDC_TL_KEY_PENDING     ? UI_TICKET_PENDING
                : id == IDC_TL_KEY_COMPLETED ? UI_TICKET_COMPLETED
                : id == IDC_TL_KEY_CLOSED    ? UI_TICKET_CLOSED
                                             : -1;
        if (s < 0)
            break;
        SetBkColor((HDC)wp, ui_ticket_colour((ui_ticket_state)s));
        SetTextColor((HDC)wp, theme_text_on(ui_ticket_colour((ui_ticket_state)s)));
        return (INT_PTR)cx->key_brush[s];
    }
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom != IDC_TL_LIST)
            break;
        if (nm->code == NM_CUSTOMDRAW) {
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT,
                              ui_ticket_customdraw((NMLVCUSTOMDRAW *)nm));
            return TRUE;
        }
        if (nm->code == NM_DBLCLK) {
            open_selected(dlg, cx);
            return TRUE;
        }
        if (nm->code == LVN_COLUMNCLICK) {
            int col = ((NMLISTVIEW *)nm)->iSubItem;
            cx->sort_desc = cx->sort_col == col ? !cx->sort_desc : false;
            cx->sort_col = col;
            ui_lv_sort(cx->list, cx->sort_col, cx->sort_desc);
            return TRUE;
        }
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id == IDC_TL_FILTER && code == CBN_SELCHANGE)
            fill(dlg, cx);
        else if (id == IDC_TL_SEARCH && code == EN_CHANGE)
            fill(dlg, cx);
        else if (id == IDOK)
            open_selected(dlg, cx);
        else if (id == IDC_TL_NOTIFY) {
            int i = ui_lv_selected(cx->list);
            size_t idx = i < 0 ? SIZE_MAX : (size_t)ui_lv_tag(cx->list, i);
            if (idx >= g_app.snap.ntickets) {
                ui_msg(dlg, MB_ICONINFORMATION, TR("Choose the ticket first."));
            } else {
                char num[WT_TICKET_NO_LEN + 1];
                WT_SET(num, g_app.snap.tickets[idx].number);
                if (dlg_notify(dlg, num))
                    cx->changed = true;
                fill(dlg, cx);
            }
        }
        else if (id == IDC_TL_DELETE)
            delete_selected(dlg, cx);
        else if (id == IDC_TL_NEW) {
            if (dlg_new_ticket(dlg))
                cx->changed = true;
            fill(dlg, cx);
        } else if (id == IDCANCEL)
            EndDialog(dlg, IDCANCEL);
        return TRUE;
    }
    case WM_TIMER:
        if (wp == 1 && IsWindowEnabled(dlg) && app_poll_changes()) {
            cx->changed = true;
            fill(dlg, cx);
        }
        return TRUE;
    case WM_DESTROY:
        RemoveWindowSubclass(GetDlgItem(dlg, IDC_TL_SEARCH), search_proc, 1);
        KillTimer(dlg, 1);
        for (int s = 0; s < 3; s++)
            DeleteObject(cx->key_brush[s]);
        break;
    }
    return FALSE;
}

bool dlg_ticket_list(HWND owner)
{
    list_ctx cx = {0};
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_TICKET_LIST), owner, list_proc,
                    (LPARAM)&cx);
    return cx.changed;
}

bool dlg_ticket_find(HWND owner)
{
    list_ctx cx = {0};
    cx.focus_search = true;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_TICKET_LIST), owner, list_proc,
                    (LPARAM)&cx);
    return cx.changed;
}

bool dlg_ticket_notify_list(HWND owner)
{
    list_ctx cx = {0};
    cx.notify = true;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_TICKET_LIST), owner, list_proc,
                    (LPARAM)&cx);
    return cx.changed;
}
