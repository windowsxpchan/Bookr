/* Bookr GUI - a stock order to a supplier: its lines, receiving the
 * delivery into stock, and the printed order. Every change is saved at once
 * through its own transaction, so the window only has a Close button (the
 * notes are saved when it closes). */
#include "gui.h"

#include "invoice.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char number[WT_ORDER_NO_LEN + 1];
    HWND list;
    bool changed;
} order_ctx;

static const wt_order *current(const order_ctx *cx)
{
    return wt_db_order(&g_app.snap, cx->number);
}

/* ------------------------------------------------------------ line form */

typedef struct {
    const char *title;
    char item[160];       /* shown at the top */
    int64_t qty;
    wt_cents cost;
    char code[21];
    bool ok;
} line_form;

static INT_PTR CALLBACK line_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    line_form *f = (line_form *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        f = (line_form *)lp;
        ui_set_window_text(dlg, f->title);
        ui_set_text(dlg, IDC_OL_ITEM, f->item);
        ui_set_int(dlg, IDC_OL_QTY, f->qty);
        ui_set_money(dlg, IDC_OL_COST, f->cost);
        ui_set_text(dlg, IDC_OL_CODE, f->code);
        SendDlgItemMessageW(dlg, IDC_OL_CODE, EM_SETLIMITTEXT, sizeof f->code - 1, 0);
        SendDlgItemMessageW(dlg, IDC_OL_QTY, EM_SETSEL, 0, -1);
        SetFocus(GetDlgItem(dlg, IDC_OL_QTY));
        return FALSE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        } else if (LOWORD(wp) == IDOK) {
            if (!ui_get_int(dlg, IDC_OL_QTY, 0, 1, &f->qty, "Quantity") ||
                !ui_get_money(dlg, IDC_OL_COST, 0, &f->cost, "Unit cost") ||
                !ui_get_text(dlg, IDC_OL_CODE, f->code, sizeof f->code, "Supplier's code"))
                return TRUE;
            if (f->qty < 1) {
                ui_msg(dlg, MB_ICONWARNING, TR("Enter how many to order."));
                SetFocus(GetDlgItem(dlg, IDC_OL_QTY));
                return TRUE;
            }
            f->ok = true;
            EndDialog(dlg, IDOK);
        }
        return TRUE;
    }
    return FALSE;
}

/* ---------------------------------------------------------- receive form */

typedef struct {
    bool all;             /* receive everything outstanding: no qty or cost */
    char item[200];
    int64_t qty;          /* in: outstanding */
    wt_cents cost;
    wt_price_rule price;
    bool ok;
} receive_form;

static void price_fields(HWND dlg)
{
    ui_enable(dlg, IDC_OL_PRICE, ui_get_check(dlg, IDC_OL_SET));
    ui_enable(dlg, IDC_OL_MARKUP_PCT, ui_get_check(dlg, IDC_OL_MARKUP));
}

static INT_PTR CALLBACK receive_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    receive_form *f = (receive_form *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        f = (receive_form *)lp;
        ui_set_window_text(dlg, f->all ? TR("Receive the whole order") : TR("Receive"));
        ui_set_text(dlg, IDC_OL_ITEM, f->item);
        if (f->all) {
            int ids[] = {IDC_OL_QTY, IDC_OL_QTY_LBL, IDC_OL_COST, IDC_OL_COST_LBL};
            for (size_t i = 0; i < WT_ARRAY_LEN(ids); i++)
                ui_show(dlg, ids[i], false);
            ui_enable(dlg, IDC_OL_SET, false); /* one price for every item makes no sense */
        } else {
            ui_set_int(dlg, IDC_OL_QTY, f->qty);
            ui_set_money(dlg, IDC_OL_COST, f->cost);
        }
        int64_t markup = g_app.snap.settings.markup_bp;
        if (markup > 0)
            ui_set_money(dlg, IDC_OL_MARKUP_PCT, markup);
        ui_set_check(dlg, markup > 0 ? IDC_OL_MARKUP : IDC_OL_KEEP, true);
        price_fields(dlg);
        SetFocus(GetDlgItem(dlg, f->all ? IDOK : IDC_OL_QTY));
        if (!f->all)
            SendDlgItemMessageW(dlg, IDC_OL_QTY, EM_SETSEL, 0, -1);
        return FALSE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_OL_KEEP:
        case IDC_OL_SET:
        case IDC_OL_MARKUP: price_fields(dlg); break;
        case IDCANCEL: EndDialog(dlg, IDCANCEL); break;
        case IDOK:
            if (!f->all) {
                int64_t outstanding = f->qty;
                if (!ui_get_int(dlg, IDC_OL_QTY, 0, 1, &f->qty, "Quantity received") ||
                    !ui_get_money(dlg, IDC_OL_COST, f->cost, &f->cost, "Unit cost"))
                    break;
                if (f->qty < 1 || f->qty > outstanding) {
                    ui_msg(dlg, MB_ICONWARNING, TR("Enter a quantity from 1 to %lld."),
                           (long long)outstanding);
                    SetFocus(GetDlgItem(dlg, IDC_OL_QTY));
                    break;
                }
            }
            f->price.kind = WT_PRICE_KEEP;
            f->price.value = 0;
            if (ui_get_check(dlg, IDC_OL_SET)) {
                wt_cents p;
                if (!ui_get_money(dlg, IDC_OL_PRICE, -1, &p, "Sales price"))
                    break;
                if (p < 0) {
                    ui_msg(dlg, MB_ICONWARNING, TR("Enter the new sales price."));
                    SetFocus(GetDlgItem(dlg, IDC_OL_PRICE));
                    break;
                }
                f->price.kind = WT_PRICE_SET;
                f->price.value = p;
            } else if (ui_get_check(dlg, IDC_OL_MARKUP)) {
                int64_t bp;
                if (!ui_get_money(dlg, IDC_OL_MARKUP_PCT, -1, &bp, "Markup"))
                    break;
                if (bp < 0) {
                    ui_msg(dlg, MB_ICONWARNING, TR("Enter the markup, e.g. 40 for 40%%."));
                    SetFocus(GetDlgItem(dlg, IDC_OL_MARKUP_PCT));
                    break;
                }
                f->price.kind = WT_PRICE_MARKUP;
                f->price.value = bp; /* "40.00" parses as 4000 = 40% */
            }
            f->ok = true;
            EndDialog(dlg, IDOK);
            break;
        }
        return TRUE;
    }
    return FALSE;
}

/* ---------------------------------------------------------- the window */

static void fill(HWND dlg, order_ctx *cx)
{
    const wt_db *db = &g_app.snap;
    const wt_order *o = current(cx);
    int sel = ui_lv_selected(cx->list);
    SendMessageW(cx->list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(cx->list);
    if (!o) {
        SendMessageW(cx->list, WM_SETREDRAW, TRUE, 0);
        return;
    }
    const wt_supplier *s = wt_db_supplier((wt_db *)db, o->supplier_no);
    char date[11], text[400];
    wt_date_format(o->created, date);
    snprintf(text, sizeof text, TR("Order %s to %s (supplier %u)\nCreated %s"), o->number,
             s ? s->name : "?", (unsigned)o->supplier_no, date);
    ui_set_text(dlg, IDC_O_INFO, text);
    char title[64];
    snprintf(title, sizeof title, TR("Stock order %s"), o->number);
    ui_set_window_text(dlg, title);
    wt_order_state st = wt_order_state_of(o);
    snprintf(text, sizeof text, TR("State: %s"), wt_order_state_name(st));
    ui_set_text(dlg, IDC_O_STATE, text);

    for (size_t i = 0; i < o->nlines; i++) {
        const wt_order_line *l = &o->lines[i];
        char qty[24], rec[24], cost[24], amount[24];
        snprintf(qty, sizeof qty, "%lld", (long long)l->qty);
        snprintf(rec, sizeof rec, "%lld", (long long)l->received);
        wt_format_fixed2(l->cost, cost);
        wt_format_fixed2(l->cost * l->qty, amount);
        const char *cells[] = {l->stock_no, l->supplier_code, l->description, qty, rec,
                               cost, amount};
        ui_lv_add(cx->list, (LPARAM)i, cells, 7);
    }
    if (o->nlines)
        ui_lv_select(cx->list, sel < 0 ? 0 : sel >= (int)o->nlines ? (int)o->nlines - 1 : sel);
    SendMessageW(cx->list, WM_SETREDRAW, TRUE, 0);

    char total[24];
    wt_format_fixed2(wt_order_total(o), total);
    snprintf(text, sizeof text, TR("Total: %s%s"), db->settings.currency, total);
    ui_set_text(dlg, IDC_O_TOTAL, text);

    bool any_received = false, outstanding = false;
    for (size_t i = 0; i < o->nlines; i++) {
        any_received |= o->lines[i].received > 0;
        outstanding |= o->lines[i].received < o->lines[i].qty;
    }
    bool has = o->nlines > 0;
    ui_enable(dlg, IDC_O_CHANGE, has);
    ui_enable(dlg, IDC_O_REMOVE, has);
    ui_enable(dlg, IDC_O_RECEIVE, outstanding);
    ui_enable(dlg, IDC_O_RECEIVE_ALL, outstanding);
    ui_enable(dlg, IDC_O_PRINT, has);
    ui_enable(dlg, IDC_O_DELETE, !any_received);
}

static int selected_line(HWND dlg, order_ctx *cx)
{
    int i = ui_lv_selected(cx->list);
    if (i < 0) {
        ui_msg(dlg, MB_ICONINFORMATION, TR("Select a line first."));
        return -1;
    }
    return (int)ui_lv_tag(cx->list, i);
}

/* Open the folder, find the order again, and hand it to the caller. */
static bool begin(HWND dlg, order_ctx *cx, wt_db *db, wt_order **o)
{
    if (!app_begin(db))
        return false;
    *o = wt_db_order(db, cx->number);
    if (!*o) {
        app_abort(db);
        ui_msg(dlg, MB_ICONWARNING, TR("Order %s has been deleted on another computer."),
               cx->number);
        return false;
    }
    return true;
}

static void finish(HWND dlg, order_ctx *cx, wt_db *db, wt_status st, const char *what)
{
    if (st != WT_OK) {
        app_abort(db);
        if (st == WT_ERR_DUPLICATE)
            ui_msg(dlg, MB_ICONINFORMATION, TR("That item is already on this order: change its "
                                            "line instead."));
        else if (st == WT_ERR_CONFLICT)
            ui_msg(dlg, MB_ICONWARNING, TR("Some of that line has already been received, so it "
                                        "stays on the order."));
        else if (st == WT_ERR_NOT_FOUND)
            ui_msg(dlg, MB_ICONWARNING, TR("That stock item has been removed from stock."));
        else
            ui_error(dlg, what, st);
        return;
    }
    if (app_commit(db))
        cx->changed = true;
}

static void add_item(HWND dlg, order_ctx *cx)
{
    char stock_no[WT_STOCK_NO_LEN + 1];
    if (!dlg_pick_stock_item(dlg, stock_no))
        return;
    const wt_order *o = current(cx);
    const wt_stock_item *s = wt_db_stock(&g_app.snap, stock_no);
    if (!o || !s)
        return;
    for (size_t i = 0; i < o->nlines; i++) {
        if (strcmp(o->lines[i].stock_no, stock_no) == 0) {
            ui_msg(dlg, MB_ICONINFORMATION, TR("%s is already on this order: change its line "
                                            "instead."), s->description);
            return;
        }
    }
    line_form f = {0};
    f.title = TR("Add to the order");
    snprintf(f.item, sizeof f.item, TR("%s  %s\nIn stock: %lld"), s->number, s->description,
             (long long)s->quantity);
    f.qty = s->order_qty > 0 ? s->order_qty : 1;
    f.cost = s->cost;
    const char *code = wt_db_last_supplier_code(&g_app.snap, o->supplier_no, stock_no);
    WT_SET(f.code, code ? code : stock_no);
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_ORDER_LINE), dlg, line_proc, (LPARAM)&f);
    if (!f.ok)
        return;
    wt_db db;
    wt_order *w;
    if (!begin(dlg, cx, &db, &w))
        return;
    finish(dlg, cx, &db, wt_db_order_add_item(&db, w, stock_no, f.qty, f.cost, f.code),
           TR("Adding the item failed"));
}

static void change_line(HWND dlg, order_ctx *cx)
{
    int i = selected_line(dlg, cx);
    const wt_order *o = current(cx);
    if (i < 0 || !o || (size_t)i >= o->nlines)
        return;
    const wt_order_line *l = &o->lines[i];
    line_form f = {0};
    f.title = TR("Change the order line");
    snprintf(f.item, sizeof f.item, "%s  %s%s", l->stock_no, l->description,
             l->received ? TR("\n(some has been received: the quantity cannot go below that)")
                         : "");
    f.qty = l->qty;
    f.cost = l->cost;
    WT_SET(f.code, l->supplier_code);
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_ORDER_LINE), dlg, line_proc, (LPARAM)&f);
    if (!f.ok)
        return;
    wt_db db;
    wt_order *w;
    if (!begin(dlg, cx, &db, &w))
        return;
    wt_status st = (size_t)i < w->nlines
                       ? wt_db_order_set_line(&db, w, (size_t)i, f.qty, f.cost, f.code)
                       : WT_ERR_NOT_FOUND;
    if (st == WT_ERR_INVALID) {
        app_abort(&db);
        ui_msg(dlg, MB_ICONWARNING, TR("The quantity cannot be less than what has already been "
                                    "received."));
        return;
    }
    finish(dlg, cx, &db, st, TR("Changing the line failed"));
}

static void remove_line(HWND dlg, order_ctx *cx)
{
    int i = selected_line(dlg, cx);
    const wt_order *o = current(cx);
    if (i < 0 || !o || (size_t)i >= o->nlines)
        return;
    if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2, TR("Take %s off the order?"),
               o->lines[i].description) != IDYES)
        return;
    wt_db db;
    wt_order *w;
    if (!begin(dlg, cx, &db, &w))
        return;
    finish(dlg, cx, &db,
           (size_t)i < w->nlines ? wt_db_order_remove_line(&db, w, (size_t)i) : WT_ERR_NOT_FOUND,
           TR("Removing the line failed"));
}

static void receive(HWND dlg, order_ctx *cx, bool all)
{
    const wt_order *o = current(cx);
    if (!o)
        return;
    receive_form f = {0};
    f.all = all;
    int i = -1;
    if (all) {
        int64_t units = 0;
        size_t lines = 0;
        for (size_t k = 0; k < o->nlines; k++) {
            if (o->lines[k].received < o->lines[k].qty) {
                units += o->lines[k].qty - o->lines[k].received;
                lines++;
            }
        }
        snprintf(f.item, sizeof f.item,
                 TR("Receive everything still to come: %lld unit%s on %zu line%s, at the costs "
                 "on the order."),
                 (long long)units, units == 1 ? "" : "s", lines, lines == 1 ? "" : "s");
    } else {
        i = selected_line(dlg, cx);
        if (i < 0 || (size_t)i >= o->nlines)
            return;
        const wt_order_line *l = &o->lines[i];
        f.qty = l->qty - l->received;
        if (f.qty <= 0) {
            ui_msg(dlg, MB_ICONINFORMATION, TR("All of %s has been received."), l->description);
            return;
        }
        f.cost = l->cost;
        snprintf(f.item, sizeof f.item, TR("%s  %s\nOrdered %lld, received %lld so far."),
                 l->stock_no, l->description, (long long)l->qty, (long long)l->received);
    }
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_ORDER_RECEIVE), dlg, receive_proc,
                    (LPARAM)&f);
    if (!f.ok)
        return;
    wt_db db;
    wt_order *w;
    if (!begin(dlg, cx, &db, &w))
        return;
    wt_date today = wt_date_today();
    if (all) {
        size_t count = 0;
        wt_status st = wt_db_order_receive_all(&db, w, f.price, today, &count);
        size_t skipped = 0;
        for (size_t k = 0; st == WT_OK && k < w->nlines; k++)
            skipped += w->lines[k].received < w->lines[k].qty;
        finish(dlg, cx, &db, st, TR("Receiving the order failed"));
        if (st == WT_OK && skipped)
            ui_msg(dlg, MB_ICONINFORMATION,
                   TR("%zu line%s could not be received because the stock item has been removed."),
                   skipped, skipped == 1 ? "" : "s");
        return;
    }
    wt_status st = (size_t)i < w->nlines
                       ? wt_db_order_receive(&db, w, (size_t)i, f.qty, f.cost, f.price, today)
                       : WT_ERR_NOT_FOUND;
    if (st == WT_ERR_INVALID) {
        app_abort(&db);
        ui_msg(dlg, MB_ICONWARNING, TR("That is more than is still to come on this line (another "
                                    "computer may have received some)."));
        return;
    }
    finish(dlg, cx, &db, st, TR("Receiving the item failed"));
}

static wt_status write_order_page(const void *arg, const char *path)
{
    const wt_order *o = wt_db_order(&g_app.snap, arg);
    return o ? wt_order_write(&g_app.snap, o, path) : WT_ERR_NOT_FOUND;
}

static bool delete_order(HWND dlg, order_ctx *cx)
{
    if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2, TR("Delete stock order %s?"),
               cx->number) != IDYES)
        return false;
    wt_db db;
    if (!app_begin(&db))
        return false;
    wt_status st = wt_db_remove_order(&db, cx->number);
    if (st != WT_OK) {
        app_abort(&db);
        if (st == WT_ERR_CONFLICT)
            ui_msg(dlg, MB_ICONWARNING, TR("Stock has already been received on this order, so it "
                                        "is kept as a record."));
        else
            ui_error(dlg, TR("Deleting the order failed"), st);
        return false;
    }
    if (app_commit(&db))
        cx->changed = true;
    return true;
}

/* Save the notes if they were changed; false keeps the window open. */
static bool save_notes(HWND dlg, order_ctx *cx)
{
    const wt_order *o = current(cx);
    if (!o)
        return true;
    char notes[sizeof o->notes];
    if (!ui_get_text(dlg, IDC_O_NOTES, notes, sizeof notes, "Notes"))
        return false;
    if (strcmp(notes, o->notes) == 0)
        return true;
    wt_db db;
    wt_order *w;
    if (!begin(dlg, cx, &db, &w))
        return true;
    WT_SET(w->notes, notes);
    wt_status st = wt_order_validate(w);
    if (st != WT_OK) {
        app_abort(&db);
        ui_msg(dlg, MB_ICONWARNING, TR("The notes cannot contain tabs or line breaks."));
        return false;
    }
    if (!app_commit(&db))
        return false;
    cx->changed = true;
    return true;
}

static INT_PTR CALLBACK order_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    order_ctx *cx = (order_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        cx = (order_ctx *)lp;
        cx->list = GetDlgItem(dlg, IDC_O_LINES);
        static const wchar_t *const cols[] = {L"Stock no.", L"Their code", L"Description",
                                              L"Ordered",   L"Received",   L"Unit cost",
                                              L"Amount"};
        static const int widths[] = {95, 100, 190, -60, -65, -70, -80};
        ui_lv_setup(cx->list, cols, widths, 7);
        const wt_order *o = current(cx);
        SendDlgItemMessageW(dlg, IDC_O_NOTES, EM_SETLIMITTEXT, sizeof o->notes - 1, 0);
        if (o)
            ui_set_text(dlg, IDC_O_NOTES, o->notes);
        fill(dlg, cx);
        SetFocus(GetDlgItem(dlg, o && o->nlines ? IDC_O_LINES : IDC_O_ADD));
        return FALSE;
    }
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom != IDC_O_LINES)
            break;
        if (nm->code == NM_DBLCLK && ui_lv_selected(cx->list) >= 0) {
            change_line(dlg, cx);
            fill(dlg, cx);
        } else if (nm->code == LVN_KEYDOWN && ((NMLVKEYDOWN *)lp)->wVKey == VK_DELETE) {
            remove_line(dlg, cx);
            fill(dlg, cx);
        }
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_O_ADD: add_item(dlg, cx); break;
        case IDC_O_CHANGE: change_line(dlg, cx); break;
        case IDC_O_REMOVE: remove_line(dlg, cx); break;
        case IDC_O_RECEIVE: receive(dlg, cx, false); break;
        case IDC_O_RECEIVE_ALL: receive(dlg, cx, true); break;
        case IDC_O_PRINT: {
            if (!save_notes(dlg, cx))
                return TRUE;
            char name[48];
            snprintf(name, sizeof name, "order-%s.html", cx->number);
            ui_make_page(dlg, "orders", name, write_order_page, cx->number);
            break;
        }
        case IDC_O_DELETE:
            if (delete_order(dlg, cx)) {
                EndDialog(dlg, IDOK);
                return TRUE;
            }
            break;
        case IDCANCEL:
            if (save_notes(dlg, cx))
                EndDialog(dlg, IDCANCEL);
            return TRUE;
        default: return TRUE;
        }
        fill(dlg, cx);
        return TRUE;
    }
    return FALSE;
}

bool dlg_order(HWND owner, const char *number)
{
    order_ctx cx = {0};
    WT_SET(cx.number, number);
    if (!wt_db_order(&g_app.snap, number)) {
        ui_msg(owner, MB_ICONWARNING, TR("Order %s was not found."), number);
        return false;
    }
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_ORDER), owner, order_proc, (LPARAM)&cx);
    return cx.changed;
}

/* Choose the supplier (unless given), start the order and open it. */
bool dlg_new_order(HWND owner, uint32_t supplier)
{
    bool changed = false;
    if (!supplier) {
        if (g_app.snap.nsuppliers == 0 &&
            ui_msg(owner, MB_ICONINFORMATION | MB_OKCANCEL,
                   TR("There are no suppliers yet: add the supplier on the next screen.")) != IDOK)
            return false;
        if (!dlg_pick_supplier(owner, &supplier))
            return true; /* suppliers may have been changed on the way */
        changed = true;
    }
    wt_db db;
    if (!app_begin(&db))
        return changed;
    wt_order o;
    wt_order_init(&o);
    o.supplier_no = supplier;
    wt_status st = wt_db_add_order(&db, &o);
    if (st != WT_OK) {
        wt_order_free(&o);
        app_abort(&db);
        ui_error(owner, TR("Starting the order failed"), st);
        return changed;
    }
    char number[WT_ORDER_NO_LEN + 1];
    WT_SET(number, o.number);
    wt_order_free(&o);
    if (!app_commit(&db))
        return changed;
    dlg_order(owner, number);

    /* closed without adding anything: the empty order is not kept */
    const wt_order *made = wt_db_order(&g_app.snap, number);
    if (made && made->nlines == 0 && !made->notes[0] && app_begin(&db)) {
        made = wt_db_order(&db, number);
        if (made && made->nlines == 0 && !made->notes[0] &&
            wt_db_remove_order(&db, number) == WT_OK)
            app_commit(&db);
        else
            app_abort(&db);
    }
    return true;
}
