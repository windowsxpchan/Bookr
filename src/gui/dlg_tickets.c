/* Bookr GUI - the "Open tickets" popup: every ticket, filtered to all,
 * completed or pending ones, with rows coloured by state (pending blue,
 * completed green, closed white).
 *
 * The list is a virtual one: it holds no text, only asks for the rows on
 * screen, so it opens and searches at once however many tickets there are. */
#include "gui.h"

#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SHOW_ALL, SHOW_COMPLETED, SHOW_PENDING };

typedef struct {
    size_t index; /* in g_app.snap when the list was filled */
    char number[WT_TICKET_NO_LEN + 1];
    wchar_t *key; /* only while sorting */
} list_row;

typedef struct {
    HWND list;
    list_row *rows;
    size_t nrows;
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

/* The ticket of a row, as an index in g_app.snap; SIZE_MAX if it is gone. The
 * snapshot may have been reloaded since the list was filled. */
static size_t row_ticket(const list_ctx *cx, int row)
{
    const wt_db *db = &g_app.snap;
    if (row < 0 || (size_t)row >= cx->nrows)
        return SIZE_MAX;
    const list_row *r = &cx->rows[row];
    if (r->index < db->ntickets && strcmp(db->tickets[r->index].number, r->number) == 0)
        return r->index;
    for (size_t i = 0; i < db->ntickets; i++)
        if (strcmp(db->tickets[i].number, r->number) == 0)
            return i;
    return SIZE_MAX;
}

static int by_number(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

/* The numbers of the customers whose name has q in it, sorted. */
static uint32_t *find_customers(const wt_db *db, const char *q, size_t *n)
{
    *n = 0;
    uint32_t *found = *q && db->ncustomers ? malloc(db->ncustomers * sizeof *found) : NULL;
    if (!found)
        return NULL;
    for (size_t k = 0; k < db->ncustomers; k++)
        if (wt_icontains(db->customers[k].name, q))
            found[(*n)++] = db->customers[k].number;
    qsort(found, *n, sizeof *found, by_number);
    return found;
}

static int row_order(const list_row *a, const list_row *b)
{
    return a->key && b->key ? ui_compare_cells(a->key, b->key) : 0;
}

static int row_up(const void *a, const void *b)
{
    const list_row *x = a, *y = b;
    int r = row_order(x, y);
    return r ? r : x->index < y->index ? -1 : x->index > y->index;
}

static int row_down(const void *a, const void *b)
{
    const list_row *x = a, *y = b;
    int r = row_order(y, x);
    return r ? r : x->index < y->index ? -1 : x->index > y->index;
}

static void sort_rows(list_ctx *cx)
{
    if (cx->sort_col < 0 || !cx->nrows)
        return;
    for (size_t i = 0; i < cx->nrows; i++) {
        wchar_t cell[256];
        ui_ticket_cell(row_ticket(cx, (int)i), cx->sort_col, cell, 256);
        cx->rows[i].key = _wcsdup(cell);
    }
    qsort(cx->rows, cx->nrows, sizeof *cx->rows, cx->sort_desc ? row_down : row_up);
    for (size_t i = 0; i < cx->nrows; i++) {
        free(cx->rows[i].key);
        cx->rows[i].key = NULL;
    }
}

/* Show the rows as they are now, with this ticket (or else the first) selected. */
static void show_rows(list_ctx *cx, const char *number)
{
    int pick = 0;
    for (size_t i = 0; number[0] && i < cx->nrows; i++)
        if (strcmp(cx->rows[i].number, number) == 0) {
            pick = (int)i;
            break;
        }
    ListView_SetItemState(cx->list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_SetItemCountEx(cx->list, (int)cx->nrows, 0);
    ui_lv_select(cx->list, pick);
    InvalidateRect(cx->list, NULL, FALSE);
}

static void selected_number(const list_ctx *cx, char out[WT_TICKET_NO_LEN + 1])
{
    int sel = ui_lv_selected(cx->list);
    out[0] = 0;
    if (sel >= 0 && (size_t)sel < cx->nrows)
        memcpy(out, cx->rows[sel].number, WT_TICKET_NO_LEN + 1);
}

static void fill(HWND dlg, list_ctx *cx)
{
    /* keep the selected ticket selected */
    char keep[WT_TICKET_NO_LEN + 1];
    selected_number(cx, keep);

    int show = (int)SendDlgItemMessageW(dlg, IDC_TL_FILTER, CB_GETCURSEL, 0, 0);
    char q[128];
    if (!ui_get_text(dlg, IDC_TL_SEARCH, q, sizeof q, "Search"))
        q[0] = 0;
    wt_trim(q);

    const wt_db *db = &g_app.snap;
    list_row *rows = calloc(db->ntickets ? db->ntickets : 1, sizeof *rows);
    if (!rows) {
        ui_error(dlg, TR("Cannot open the data folder"), WT_ERR_NOMEM);
        return;
    }
    size_t nfound, count = 0;
    uint32_t *found = find_customers(db, q, &nfound);
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (!wanted(t, show))
            continue;
        if (q[0] && !wt_ticket_matches(t, q) &&
            !(nfound && bsearch(&t->customer_no, found, nfound, sizeof *found, by_number)))
            continue;
        rows[count].index = i;
        WT_SET(rows[count].number, t->number);
        count++;
    }
    free(found);
    free(cx->rows);
    cx->rows = rows;
    cx->nrows = count;
    sort_rows(cx);
    show_rows(cx, keep);
    int n = (int)count;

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
    size_t idx = i < 0 ? SIZE_MAX : row_ticket(cx, i);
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
    size_t idx = row_ticket(cx, i);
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
        if (nm->code == LVN_GETDISPINFOW) {
            LVITEMW *it = &((NMLVDISPINFOW *)nm)->item;
            if (it->mask & LVIF_TEXT)
                ui_ticket_cell(row_ticket(cx, it->iItem), it->iSubItem, it->pszText, it->cchTextMax);
            return TRUE;
        }
        if (nm->code == LVN_ODFINDITEMW) { /* typing a ticket number in the list */
            const NMLVFINDITEMW *f = (const NMLVFINDITEMW *)nm;
            int hit = -1, n = (int)cx->nrows;
            char *want = (f->lvfi.flags & (LVFI_STRING | LVFI_PARTIAL)) ? ui_utf8(f->lvfi.psz) : NULL;
            for (int k = 0; want && want[0] && k < n && hit < 0; k++) {
                int row = ((f->iStart < 0 ? 0 : f->iStart) + k) % n;
                if (wt_istarts_with(cx->rows[row].number, want))
                    hit = row;
            }
            free(want);
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, hit);
            return TRUE;
        }
        if (nm->code == NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW *cd = (NMLVCUSTOMDRAW *)nm;
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT,
                              ui_ticket_customdraw(cd, row_ticket(cx, (int)cd->nmcd.dwItemSpec)));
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
            char keep[WT_TICKET_NO_LEN + 1];
            selected_number(cx, keep);
            sort_rows(cx);
            show_rows(cx, keep);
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
            size_t idx = i < 0 ? SIZE_MAX : row_ticket(cx, i);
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
        free(cx->rows);
        cx->rows = NULL;
        cx->nrows = 0;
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
