/* Bookr GUI - customer, stock and settings dialogs. */
#include "gui.h"

#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================ customer */

typedef struct {
    uint32_t number;  /* 0 = new */
    uint32_t created; /* set when a new customer is saved */
    bool changed;
    bool holder;   /* an account holder rather than a customer */
    bool supplier; /* a supplier of stock (with holder: the full form) */
} customer_ctx;

static const wt_customer *existing(const customer_ctx *cx)
{
    if (!cx->number)
        return NULL;
    if (cx->supplier)
        return wt_db_supplier(&g_app.snap, cx->number);
    return cx->holder ? wt_db_holder(&g_app.snap, cx->number)
                      : wt_db_customer(&g_app.snap, cx->number);
}

static const struct {
    int id;
    size_t offset;
    size_t size;
    const char *what;
} CUST_FIELDS[] = {
#define F(id, field, what) {id, offsetof(wt_customer, field), sizeof(((wt_customer *)0)->field), what}
    F(IDC_C_NAME, name, TR_NOOP("Name")),          F(IDC_C_CONTACT, contact, TR_NOOP("Contact")),
    F(IDC_C_ADDR1, address1, TR_NOOP("Address")),  F(IDC_C_ADDR2, address2, TR_NOOP("Address")),
    F(IDC_C_ADDR3, address3, TR_NOOP("Address")),  F(IDC_C_POSTCODE, postcode, TR_NOOP("Postcode")),
    F(IDC_C_PHONE, phone, TR_NOOP("Phone")),       F(IDC_C_MOBILE, mobile, TR_NOOP("Mobile")),
    F(IDC_C_EMAIL, email, TR_NOOP("Email")),
#undef F
};

static INT_PTR CALLBACK customer_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    customer_ctx *cx = (customer_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        cx = (customer_ctx *)lp;
        /* customers have the short form (name, contact number, email); a
           field without a control on the form is left as it is */
        for (size_t i = 0; i < WT_ARRAY_LEN(CUST_FIELDS); i++)
            SendDlgItemMessageW(dlg, CUST_FIELDS[i].id, EM_SETLIMITTEXT,
                                CUST_FIELDS[i].size - 1, 0);
        const wt_customer *c = existing(cx);
        if (cx->holder) {
            /* holders are numbered automatically */
            ui_set_text(dlg, IDC_C_NUMBER_LBL, cx->supplier ? TR("Supplier no.:") : TR("Holder no.:"));
            ui_set_text(dlg, IDC_C_NUMBER_HINT, c ? "" : TR("(given when saved)"));
            SendDlgItemMessageW(dlg, IDC_C_NUMBER, EM_SETREADONLY, TRUE, 0);
        }
        if (c) {
            ui_set_int(dlg, IDC_C_NUMBER, c->number);
            SendDlgItemMessageW(dlg, IDC_C_NUMBER, EM_SETREADONLY, TRUE, 0);
            for (size_t i = 0; i < WT_ARRAY_LEN(CUST_FIELDS); i++)
                ui_set_text(dlg, CUST_FIELDS[i].id, (const char *)c + CUST_FIELDS[i].offset);
            if (!cx->holder && !c->phone[0]) /* older records: the mobile is the number */
                ui_set_text(dlg, IDC_C_PHONE, c->mobile);
            ui_set_window_text(dlg, cx->supplier ? TR("Edit supplier")
                                    : cx->holder ? TR("Edit account holder")
                                                 : TR("Edit customer"));
        } else {
            ui_set_window_text(dlg, cx->supplier ? TR("New supplier")
                                    : cx->holder ? TR("New account holder")
                                                 : TR("New customer"));
        }
        SetFocus(GetDlgItem(dlg, IDC_C_NAME));
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        } else if (LOWORD(wp) == IDOK) {
            wt_customer f = {0};
            const wt_customer *old = existing(cx);
            if (old)
                f = *old; /* keeps any details the form does not show */
            int64_t num;
            if (!ui_get_int(dlg, IDC_C_NUMBER, 0, 1, &num, "Customer number"))
                return TRUE;
            if (num > (int64_t)UINT32_MAX - 1) {
                ui_msg(dlg, MB_ICONWARNING, TR("The customer number is too large."));
                return TRUE;
            }
            for (size_t i = 0; i < WT_ARRAY_LEN(CUST_FIELDS); i++) {
                if (!GetDlgItem(dlg, CUST_FIELDS[i].id))
                    continue;
                if (!ui_get_text(dlg, CUST_FIELDS[i].id, (char *)&f + CUST_FIELDS[i].offset,
                                 CUST_FIELDS[i].size, CUST_FIELDS[i].what))
                    return TRUE;
            }
            /* the contact number was shown from the mobile field: it moves */
            if (!cx->holder && old && !old->phone[0] && strcmp(f.phone, old->mobile) == 0)
                f.mobile[0] = 0;
            if (!f.name[0]) {
                ui_msg(dlg, MB_ICONWARNING, TR("The name is required."));
                SetFocus(GetDlgItem(dlg, IDC_C_NAME));
                return TRUE;
            }
            if (f.email[0] && !strchr(f.email, '@')) {
                ui_msg(dlg, MB_ICONWARNING, TR("That email address does not look right."));
                SetFocus(GetDlgItem(dlg, IDC_C_EMAIL));
                return TRUE;
            }
            f.number = cx->number ? cx->number : cx->holder ? 0 : (uint32_t)num;
            wt_db db;
            if (!app_begin(&db))
                return TRUE;
            wt_status st = cx->supplier ? (cx->number ? wt_db_update_supplier(&db, &f)
                                                      : wt_db_add_supplier(&db, &f))
                           : cx->holder ? (cx->number ? wt_db_update_holder(&db, &f)
                                                    : wt_db_add_holder(&db, &f))
                           : cx->number ? wt_db_update_customer(&db, &f)
                                        : wt_db_add_customer(&db, &f);
            if (st != WT_OK) {
                app_abort(&db);
                ui_error(dlg, st == WT_ERR_DUPLICATE ? TR("That customer number is already in use")
                              : cx->supplier         ? TR("Saving the supplier failed")
                              : cx->holder           ? TR("Saving the account holder failed")
                                                     : TR("Saving the customer failed"),
                         st);
                return TRUE;
            }
            if (app_commit(&db)) {
                cx->created = f.number;
                cx->changed = true;
                EndDialog(dlg, IDOK);
            }
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_customer(HWND owner, uint32_t number)
{
    customer_ctx cx = {number, 0, false, false, false};
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_CUSTOMER), owner, customer_proc,
                    (LPARAM)&cx);
    return cx.changed;
}

bool dlg_customer_new(HWND owner, uint32_t *created)
{
    customer_ctx cx = {0, 0, false, false, false};
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_CUSTOMER), owner, customer_proc,
                    (LPARAM)&cx);
    *created = cx.created;
    return cx.changed;
}

/* ========================================================= customer picker */

typedef struct {
    uint32_t chosen;
} pick_customer_ctx;

static void get_search_text(HWND dlg, char *out, size_t sz)
{
    HWND c = GetDlgItem(dlg, IDC_P_SEARCH);
    wchar_t w[128];
    GetWindowTextW(c, w, 128);
    char *s = ui_utf8(w);
    wt_strcpy(out, sz, wt_trim(s));
    free(s);
}

static void fill_customer_picker(HWND dlg, uint32_t select)
{
    HWND lv = GetDlgItem(dlg, IDC_P_LIST);
    char q[128];
    get_search_text(dlg, q, sizeof q);
    ListView_DeleteAllItems(lv);
    SendMessageW(lv, WM_SETREDRAW, FALSE, 0); /* one redraw at the end, not one per row */
    const wt_db *db = &g_app.snap;
    int pick = 0;
    for (size_t i = 0; i < db->ncustomers; i++) {
        const wt_customer *c = &db->customers[i];
        if (*q && !wt_customer_matches(c, q))
            continue;
        char num[16];
        snprintf(num, sizeof num, "%u", (unsigned)c->number);
        const char *cells[] = {num, c->name, c->phone[0] ? c->phone : c->mobile, c->email};
        int idx = ui_lv_add(lv, (LPARAM)c->number, cells, 4);
        if (c->number == select)
            pick = idx;
    }
    SendMessageW(lv, WM_SETREDRAW, TRUE, 0);
    ui_lv_select(lv, pick);
}

static LRESULT CALLBACK picker_search_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id,
                                           DWORD_PTR ref)
{
    (void)id;
    (void)ref;
    /* arrow keys in the search box move the list selection */
    if (msg == WM_KEYDOWN && (wp == VK_DOWN || wp == VK_UP)) {
        HWND lv = GetDlgItem(GetParent(h), IDC_P_LIST);
        int i = ui_lv_selected(lv) + (wp == VK_DOWN ? 1 : -1);
        if (i >= 0)
            ui_lv_select(lv, i);
        return 0;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

static INT_PTR CALLBACK pick_customer_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    pick_customer_ctx *cx = (pick_customer_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        static const wchar_t *const cols[] = {L"No.", L"Name", L"Contact number", L"Email"};
        static const int widths[] = {-50, 170, 110, 180};
        ui_lv_setup(GetDlgItem(dlg, IDC_P_LIST), cols, widths, 4);
        SetWindowSubclass(GetDlgItem(dlg, IDC_P_SEARCH), picker_search_proc, 1, 0);
        fill_customer_picker(dlg, 0);
        SetFocus(GetDlgItem(dlg, IDC_P_SEARCH));
        return FALSE;
    }
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom == IDC_P_LIST && nm->code == NM_DBLCLK)
            PostMessageW(dlg, WM_COMMAND, IDOK, 0);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_P_SEARCH:
            if (HIWORD(wp) == EN_CHANGE)
                fill_customer_picker(dlg, 0);
            break;
        case IDC_P_NEW: {
            uint32_t n;
            if (dlg_customer_new(dlg, &n) && n) {
                /* new customer: straight on to the ticket, without refilling the
                 * list (with many customers that took seconds) */
                cx->chosen = n;
                EndDialog(dlg, IDOK);
            }
            break;
        }
        case IDOK: {
            HWND lv = GetDlgItem(dlg, IDC_P_LIST);
            int sel = ui_lv_selected(lv);
            if (sel < 0) {
                ui_msg(dlg, MB_ICONINFORMATION,
                       TR("Choose a customer from the list, or click New customer."));
                break;
            }
            cx->chosen = (uint32_t)ui_lv_tag(lv, sel);
            EndDialog(dlg, IDOK);
            break;
        }
        case IDCANCEL: EndDialog(dlg, IDCANCEL); break;
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_pick_customer(HWND owner, uint32_t *out)
{
    pick_customer_ctx cx = {0};
    if (DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_PICK_CUSTOMER), owner,
                        pick_customer_proc, (LPARAM)&cx) != IDOK)
        return false;
    *out = cx.chosen;
    return true;
}

/* ============================================================ stock picker */

static const wt_stock_item *picker_selected_item(HWND dlg)
{
    HWND lv = GetDlgItem(dlg, IDC_P_LIST);
    int sel = ui_lv_selected(lv);
    return sel < 0 ? NULL : &g_app.snap.stock[ui_lv_tag(lv, sel)];
}

static void show_stock_info(HWND dlg)
{
    const wt_stock_item *s = picker_selected_item(dlg);
    char info[160] = "";
    if (s) {
        char p[40];
        WT_SET(p, TR("flexible - enter the price"));
        if (s->price != WT_PRICE_FLEXIBLE)
            wt_format_fixed2(s->price, p);
        snprintf(info, sizeof info, TR("%s: %lld%s%s in stock, price %s%s"), s->description,
                 (long long)s->quantity, s->unit[0] ? " " : "", s->unit, s->price == WT_PRICE_FLEXIBLE ? "" :
                 g_app.snap.settings.currency, p);
    }
    ui_set_text(dlg, IDC_P_INFO, info);
}

static void fill_stock_picker(HWND dlg)
{
    HWND lv = GetDlgItem(dlg, IDC_P_LIST);
    char q[128];
    get_search_text(dlg, q, sizeof q);
    ListView_DeleteAllItems(lv);
    const wt_db *db = &g_app.snap;
    for (size_t i = 0; i < db->nstock; i++) {
        const wt_stock_item *s = &db->stock[i];
        if (*q && !wt_stock_matches(s, q))
            continue;
        char qty[24], price[24] = "flexible";
        snprintf(qty, sizeof qty, "%lld", (long long)s->quantity);
        if (s->price != WT_PRICE_FLEXIBLE)
            wt_format_fixed2(s->price, price);
        const char *cells[] = {s->number, s->description, qty, price};
        ui_lv_add(lv, (LPARAM)i, cells, 4);
    }
    ui_lv_select(lv, 0);
    show_stock_info(dlg);
}

static INT_PTR CALLBACK pick_stock_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    wt_stock_pick *p = (wt_stock_pick *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        p = (wt_stock_pick *)lp;
        if (p->item_only) {
            ui_enable(dlg, IDC_P_QTY, false);
            ui_enable(dlg, IDC_P_PRICE, false);
            ui_enable(dlg, IDC_P_DISCOUNT, false);
        }
        static const wchar_t *const cols[] = {L"Stock no.", L"Description", L"In stock",
                                              L"Price"};
        static const int widths[] = {100, 200, -60, -70};
        ui_lv_setup(GetDlgItem(dlg, IDC_P_LIST), cols, widths, 4);
        SetWindowSubclass(GetDlgItem(dlg, IDC_P_SEARCH), picker_search_proc, 1, 0);
        ui_set_text(dlg, IDC_P_QTY, "1");
        fill_stock_picker(dlg);
        if (g_app.snap.nstock == 0)
            ui_set_text(dlg, IDC_P_INFO, TR("There is no stock yet: add items with Stock > Add "
                                         "stock item (F4)."));
        SetFocus(GetDlgItem(dlg, IDC_P_SEARCH));
        return FALSE;
    }
    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom == IDC_P_LIST && nm->code == LVN_ITEMCHANGED)
            show_stock_info(dlg);
        else if (nm->idFrom == IDC_P_LIST && nm->code == NM_DBLCLK)
            PostMessageW(dlg, WM_COMMAND, IDOK, 0);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_P_SEARCH:
            if (HIWORD(wp) == EN_CHANGE)
                fill_stock_picker(dlg);
            break;
        case IDOK: {
            const wt_stock_item *s = picker_selected_item(dlg);
            if (!s) {
                ui_msg(dlg, MB_ICONINFORMATION, TR("Choose a stock item from the list."));
                break;
            }
            if (p->item_only) {
                WT_SET(p->stock_no, s->number);
                EndDialog(dlg, IDOK);
                break;
            }
            if (!ui_get_int(dlg, IDC_P_QTY, 1, 1, &p->qty, "Quantity") ||
                !ui_get_money(dlg, IDC_P_PRICE, -1, &p->price, "Price") ||
                !ui_get_money(dlg, IDC_P_DISCOUNT, 0, &p->discount_bp, "Discount"))
                break;
            if (p->discount_bp > 10000) {
                ui_msg(dlg, MB_ICONWARNING, TR("The discount can be at most 100%%."));
                break;
            }
            if (s->price == WT_PRICE_FLEXIBLE && p->price < 0 && !p->price_optional) {
                ui_msg(dlg, MB_ICONINFORMATION, TR("%s has a flexible price: enter the price."),
                       s->description);
                SetFocus(GetDlgItem(dlg, IDC_P_PRICE));
                break;
            }
            WT_SET(p->stock_no, s->number);
            EndDialog(dlg, IDOK);
            break;
        }
        case IDCANCEL: EndDialog(dlg, IDCANCEL); break;
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_pick_stock(HWND owner, bool price_optional, wt_stock_pick *out)
{
    memset(out, 0, sizeof *out);
    out->price_optional = price_optional;
    return DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_PICK_STOCK), owner, pick_stock_proc,
                           (LPARAM)out) == IDOK;
}

bool dlg_pick_stock_item(HWND owner, char out[WT_STOCK_NO_LEN + 1])
{
    wt_stock_pick p;
    memset(&p, 0, sizeof p);
    p.item_only = true;
    if (DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_PICK_STOCK), owner, pick_stock_proc,
                        (LPARAM)&p) != IDOK)
        return false;
    wt_strcpy(out, WT_STOCK_NO_LEN + 1, p.stock_no);
    return true;
}

/* =============================================================== stock form */

typedef struct {
    char number[WT_STOCK_NO_LEN + 1]; /* empty = new */
    bool changed;
    int64_t orig_qty; /* quantity when the form opened */
} stock_ctx;

static void update_price_hint(HWND dlg)
{
    const wt_settings *s = &g_app.snap.settings;
    char price[64];
    ui_get_text(dlg, IDC_S_PRICE, price, sizeof price, "Price");
    if (price[0])
        ui_set_text(dlg, IDC_S_INFO, "");
    else if (s->markup_bp > 0)
        ui_set_text(dlg, IDC_S_INFO, TR("blank = cost + markup"));
    else
        ui_set_text(dlg, IDC_S_INFO, TR("blank = flexible price"));
}

static INT_PTR CALLBACK stock_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    stock_ctx *cx = (stock_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        cx = (stock_ctx *)lp;
        const wt_db *db = &g_app.snap;
        /* offer the categories already in use */
        for (size_t i = 0; i < db->nstock; i++) {
            const char *cat = db->stock[i].category;
            wchar_t *w = ui_wide(cat);
            if (cat[0] && SendDlgItemMessageW(dlg, IDC_S_CATEGORY, CB_FINDSTRINGEXACT,
                                              (WPARAM)-1, (LPARAM)w) == CB_ERR)
                SendDlgItemMessageW(dlg, IDC_S_CATEGORY, CB_ADDSTRING, 0, (LPARAM)w);
            free(w);
        }
        SendDlgItemMessageW(dlg, IDC_S_NUMBER, EM_SETLIMITTEXT, WT_STOCK_NO_LEN, 0);
        SendDlgItemMessageW(dlg, IDC_S_DESC, EM_SETLIMITTEXT, 30, 0);
        const wt_stock_item *s = cx->number[0] ? wt_db_stock(&g_app.snap, cx->number) : NULL;
        if (s) {
            ui_set_window_text(dlg, TR("Modify stock item"));
            ui_set_text(dlg, IDC_S_NUMBER, s->number);
            SendDlgItemMessageW(dlg, IDC_S_NUMBER, EM_SETREADONLY, TRUE, 0);
            ui_set_text(dlg, IDC_S_DESC, s->description);
            ui_set_text(dlg, IDC_S_UNIT, s->unit);
            ui_set_text(dlg, IDC_S_CATEGORY, s->category);
            ui_set_money(dlg, IDC_S_COST, s->cost);
            if (s->price != WT_PRICE_FLEXIBLE)
                ui_set_money(dlg, IDC_S_PRICE, s->price);
            ui_set_int(dlg, IDC_S_QTY, s->quantity);
            cx->orig_qty = s->quantity;
            ui_set_int(dlg, IDC_S_REORDER, s->reorder_level);
            if (s->order_qty > 0)
                ui_set_int(dlg, IDC_S_ORDER_QTY, s->order_qty);
            ui_set_check(dlg, IDC_S_TAXABLE, s->taxable);
            ui_set_check(dlg, IDC_S_WEB, s->web);
        } else {
            ui_set_window_text(dlg, TR("Add stock item"));
            ui_set_text(dlg, IDC_S_QTY, "0");
            ui_set_text(dlg, IDC_S_REORDER, "0");
            ui_set_check(dlg, IDC_S_TAXABLE, true);
            ui_set_check(dlg, IDC_S_WEB, true);
        }
        update_price_hint(dlg);
        SetFocus(GetDlgItem(dlg, s ? IDC_S_DESC : IDC_S_NUMBER));
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDC_S_PRICE && HIWORD(wp) == EN_CHANGE) {
            update_price_hint(dlg);
        } else if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        } else if (LOWORD(wp) == IDOK) {
            wt_stock_item f;
            wt_stock_init(&f);
            if (!ui_get_text(dlg, IDC_S_NUMBER, f.number, sizeof f.number, "Stock number") ||
                !ui_get_text(dlg, IDC_S_DESC, f.description, sizeof f.description,
                             "Description") ||
                !ui_get_text(dlg, IDC_S_UNIT, f.unit, sizeof f.unit, "Unit") ||
                !ui_get_text(dlg, IDC_S_CATEGORY, f.category, sizeof f.category, "Category") ||
                !ui_get_money(dlg, IDC_S_COST, 0, &f.cost, "Cost price") ||
                !ui_get_money(dlg, IDC_S_PRICE, WT_PRICE_FLEXIBLE, &f.price, "Sales price") ||
                !ui_get_int(dlg, IDC_S_QTY, 0, INT64_MIN / 2, &f.quantity, "Quantity") ||
                !ui_get_int(dlg, IDC_S_REORDER, 0, 0, &f.reorder_level, "Reorder level") ||
                !ui_get_int(dlg, IDC_S_ORDER_QTY, 0, 0, &f.order_qty, "Order quantity"))
                return TRUE;
            if (!f.description[0]) {
                ui_msg(dlg, MB_ICONWARNING, TR("The description is required."));
                SetFocus(GetDlgItem(dlg, IDC_S_DESC));
                return TRUE;
            }
            if (f.number[0] && !wt_stock_number_valid(f.number)) {
                ui_msg(dlg, MB_ICONWARNING, "Stock numbers are 1-14 letters or digits, without "
                       "spaces or the characters \" ' < > & / \\ : * ? |");
                SetFocus(GetDlgItem(dlg, IDC_S_NUMBER));
                return TRUE;
            }
            f.taxable = ui_get_check(dlg, IDC_S_TAXABLE);
            f.web = ui_get_check(dlg, IDC_S_WEB);
            wt_db db;
            if (!app_begin(&db))
                return TRUE;
            wt_status st;
            if (cx->number[0]) {
                WT_SET(f.number, cx->number);
                /* apply the change the user made to the count, so sales made
                 * meanwhile on other computers are not overwritten */
                const wt_stock_item *cur = wt_db_stock(&db, cx->number);
                if (cur)
                    f.quantity = cur->quantity + (f.quantity - cx->orig_qty);
                if (f.price == WT_PRICE_FLEXIBLE && f.cost > 0 && db.settings.markup_bp > 0)
                    f.price = wt_stock_markup_price(f.cost, db.settings.markup_bp);
                st = wt_db_update_stock(&db, &f);
            } else {
                st = wt_db_add_stock(&db, &f);
            }
            if (st != WT_OK) {
                app_abort(&db);
                ui_error(dlg, st == WT_ERR_DUPLICATE ? TR("That stock number is already in use")
                                                     : TR("Saving the stock item failed"),
                         st);
                return TRUE;
            }
            if (app_commit(&db)) {
                cx->changed = true;
                EndDialog(dlg, IDOK);
            }
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_stock(HWND owner, const char *number)
{
    stock_ctx cx = {0};
    if (number)
        WT_SET(cx.number, number);
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_STOCK), owner, stock_proc, (LPARAM)&cx);
    return cx.changed;
}

/* ================================================================= receive */

static INT_PTR CALLBACK receive_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    stock_ctx *cx = (stock_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        cx = (stock_ctx *)lp;
        const wt_stock_item *s = wt_db_stock(&g_app.snap, cx->number);
        if (!s) {
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        char info[128];
        snprintf(info, sizeof info, TR("%s  %s\nNow in stock: %lld %s"), s->number, s->description,
                 (long long)s->quantity, s->unit);
        ui_set_text(dlg, IDC_S_INFO, info);
        ui_set_money(dlg, IDC_S_COST, s->cost);
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        } else if (LOWORD(wp) == IDOK) {
            int64_t qty;
            wt_cents cost;
            if (!ui_get_int(dlg, IDC_S_QTY, 0, 1, &qty, "Quantity received") ||
                !ui_get_money(dlg, IDC_S_COST, -1, &cost, "Cost price"))
                return TRUE;
            if (qty <= 0) {
                ui_msg(dlg, MB_ICONWARNING, TR("Enter the quantity received."));
                return TRUE;
            }
            wt_db db;
            if (!app_begin(&db))
                return TRUE;
            wt_stock_item *s = wt_db_stock(&db, cx->number);
            if (!s) {
                app_abort(&db);
                ui_msg(dlg, MB_ICONERROR, TR("That stock item no longer exists."));
                return TRUE;
            }
            s->quantity += qty;
            if (cost >= 0)
                s->cost = cost;
            if (app_commit(&db)) {
                cx->changed = true;
                EndDialog(dlg, IDOK);
            }
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_receive_stock(HWND owner, const char *number)
{
    stock_ctx cx = {0};
    WT_SET(cx.number, number);
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_RECEIVE), owner, receive_proc,
                    (LPARAM)&cx);
    return cx.changed;
}

/* ================================================================ settings */

static void combo_choices(HWND dlg, int id, const char *const *items, size_t n, size_t sel)
{
    for (size_t i = 0; i < n; i++)
        ui_combo_add(dlg, id, items[i]);
    SendDlgItemMessageW(dlg, id, CB_SETCURSEL, sel, 0);
}

static const int k_receipt_widths[] = {48, 42, 32};

static void receipt_init(HWND dlg, const wt_settings *s)
{
    ui_combo_fill_printers(dlg, IDC_ST_RPRINTER, s->receipt_printer);
    static const char *const names[] = {TR_NOOP("80 mm (48 characters a line)"),
                                        TR_NOOP("80 mm (42 characters a line)"),
                                        TR_NOOP("58 mm (32 characters a line)")};
    int sel = -1;
    for (int i = 0; i < 3; i++) {
        ui_combo_add(dlg, IDC_ST_RWIDTH, names[i]);
        if (k_receipt_widths[i] == s->receipt_width)
            sel = i;
    }
    if (sel < 0) { /* set from the command line to something else */
        char other[40];
        snprintf(other, sizeof other, TR("%d characters a line"), s->receipt_width);
        ui_combo_add(dlg, IDC_ST_RWIDTH, other);
        sel = 3;
    }
    SendDlgItemMessageW(dlg, IDC_ST_RWIDTH, CB_SETCURSEL, (WPARAM)sel, 0);
    ui_set_int(dlg, IDC_ST_RCOPIES, s->receipt_copies);
    ui_set_check(dlg, IDC_ST_RAUTO, s->receipt_auto);
    ui_set_check(dlg, IDC_ST_RCUT, s->receipt_cut);
    ui_set_multiline(dlg, IDC_ST_RFOOTER, s->receipt_footer, sizeof s->receipt_footer - 1);
    ui_set_check(dlg, IDC_ST_RQR, s->receipt_qr);
    ui_set_check(dlg, IDC_ST_RIMAGE, s->receipt_image);
    ui_set_text(dlg, IDC_ST_RQRURL, s->weblink_url);
}

/* The Settings field a check last stopped at: its page is shown after the message. */
static int s_bad;

/* The receipt fields into f; false (after saying why) if one is wrong. */
static bool receipt_read(HWND dlg, wt_settings *f)
{
    LRESULT p = SendDlgItemMessageW(dlg, IDC_ST_RPRINTER, CB_GETCURSEL, 0, 0);
    f->receipt_printer[0] = 0;
    if (p > 0) {
        wchar_t w[256];
        if (SendDlgItemMessageW(dlg, IDC_ST_RPRINTER, CB_GETLBTEXTLEN, (WPARAM)p, 0) < 256 &&
            SendDlgItemMessageW(dlg, IDC_ST_RPRINTER, CB_GETLBTEXT, (WPARAM)p, (LPARAM)w) > 0) {
            char *u = ui_utf8(w);
            if (!WT_SET(f->receipt_printer, u)) {
                free(u);
                s_bad = IDC_ST_RPRINTER;
                ui_msg(dlg, MB_ICONWARNING, TR("That printer name is too long."));
                return false;
            }
            free(u);
        }
    }
    LRESULT wsel = SendDlgItemMessageW(dlg, IDC_ST_RWIDTH, CB_GETCURSEL, 0, 0);
    if (wsel >= 0 && wsel < 3)
        f->receipt_width = k_receipt_widths[wsel];
    int64_t copies;
    if (!ui_get_int(dlg, (s_bad = IDC_ST_RCOPIES), 1, 1, &copies, "Copies"))
        return false;
    if (copies > 5) {
        ui_msg(dlg, MB_ICONWARNING, TR("Print at most 5 copies of a slip."));
        SetFocus(GetDlgItem(dlg, s_bad = IDC_ST_RCOPIES));
        return false;
    }
    f->receipt_copies = (int)copies;
    f->receipt_auto = ui_get_check(dlg, IDC_ST_RAUTO);
    f->receipt_cut = ui_get_check(dlg, IDC_ST_RCUT);
    if (!ui_get_multiline(dlg, (s_bad = IDC_ST_RFOOTER), f->receipt_footer, sizeof f->receipt_footer,
                          "The slip footer"))
        return false;
    f->receipt_qr = ui_get_check(dlg, IDC_ST_RQR);
    f->receipt_image = ui_get_check(dlg, IDC_ST_RIMAGE);
    char url[256];
    if (!ui_get_text(dlg, (s_bad = IDC_ST_RQRURL), url, sizeof url, "The WebLink page"))
        return false;
    if (wt_settings_set(f, "weblink_url", url) != WT_OK) {
        ui_msg(dlg, MB_ICONWARNING,
               "The WebLink page must be a web address starting with http:// or https://, "
               "with no spaces, such as https://www.myshop.co.uk/repairs/");
        SetFocus(GetDlgItem(dlg, s_bad = IDC_ST_RQRURL));
        return false;
    }
    if (f->receipt_qr && !f->weblink_url[0]) {
        ui_msg(dlg, MB_ICONWARNING,
               TR("Type the address of your WebLink repair status page, so the QR code knows where to go."));
        SetFocus(GetDlgItem(dlg, s_bad = IDC_ST_RQRURL));
        return false;
    }
    return true;
}

/* ---- Settings pages ----------------------------------------------------
 * bookr.rc stacks the Settings window's pages one under another, 240 dialog
 * units apart, so translating the labels (which fits them along each row)
 * never mixes up two pages. Once translated, every page is moved up beside
 * the list of sections, and only the chosen one is shown. */

enum { SET_PAGES = 7, SET_PAGE_DLU = 240, SET_TOP_DLU = 7 };

static const char *const k_set_pages[SET_PAGES] = {
    TR_NOOP("Shop details"),          TR_NOOP("Prices and tax"),
    TR_NOOP("Tickets and numbering"), TR_NOOP("Receipt printer"),
    TR_NOOP("Repair tracking"),       TR_NOOP("Contracts and reports"),
    TR_NOOP("More settings")};

static int s_set_page; /* the page shown last, shown first next time */

static int dlu_y(HWND dlg, int y)
{
    RECT r = {0, 0, 4, y};
    MapDialogRect(dlg, &r);
    return r.bottom;
}

typedef struct {
    HWND dlg;
    int page_px, top_px;
} pages_ctx;

static BOOL CALLBACK pages_place(HWND w, LPARAM lp)
{
    const pages_ctx *c = (const pages_ctx *)lp;
    if (GetParent(w) != c->dlg)
        return TRUE;
    int id = GetDlgCtrlID(w);
    if (id == IDC_ST_PAGES || id == IDOK || id == IDCANCEL)
        return TRUE;
    RECT r;
    GetWindowRect(w, &r);
    MapWindowPoints(NULL, c->dlg, (POINT *)&r, 2);
    /* every control sits at or just below its page's top */
    int page = (r.top - c->top_px + 4) / c->page_px;
    if (page < 0)
        page = 0;
    if (page >= SET_PAGES)
        page = SET_PAGES - 1;
    SetWindowPos(w, NULL, r.left, r.top - page * c->page_px, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SetPropW(w, L"BookrPage", (HANDLE)(INT_PTR)(page + 1));
    return TRUE;
}

static BOOL CALLBACK pages_show(HWND w, LPARAM lp)
{
    INT_PTR p = (INT_PTR)GetPropW(w, L"BookrPage");
    if (p)
        ShowWindow(w, p - 1 == (INT_PTR)lp ? SW_SHOWNA : SW_HIDE);
    return TRUE;
}

static BOOL CALLBACK pages_forget(HWND w, LPARAM lp)
{
    (void)lp;
    RemovePropW(w, L"BookrPage");
    return TRUE;
}

static void settings_show_page(HWND dlg, int page)
{
    if (page < 0 || page >= SET_PAGES)
        page = 0;
    s_set_page = page;
    SendDlgItemMessageW(dlg, IDC_ST_PAGES, LB_SETCURSEL, (WPARAM)page, 0);
    EnumChildWindows(dlg, pages_show, page);
    InvalidateRect(dlg, NULL, TRUE);
}

/* After a check fails: show the page of the field it stopped at (s_bad),
 * with the cursor in it. */
static void settings_show_focus(HWND dlg)
{
    HWND w = GetDlgItem(dlg, s_bad);
    INT_PTR p = w ? (INT_PTR)GetPropW(w, L"BookrPage") : 0;
    if (p) {
        settings_show_page(dlg, (int)(p - 1));
        SetFocus(w);
    }
}

static void settings_pages_init(HWND dlg)
{
    for (int i = 0; i < SET_PAGES; i++)
    {
        wchar_t *w = ui_wide(TR(k_set_pages[i]));
        SendDlgItemMessageW(dlg, IDC_ST_PAGES, LB_ADDSTRING, 0, (LPARAM)w);
        free(w);
    }
    /* translate now, while the pages are still apart */
    lang_window(dlg);
    SetPropW(dlg, L"BookrLangDone", (HANDLE)1);

    pages_ctx c = {dlg, dlu_y(dlg, SET_PAGE_DLU), dlu_y(dlg, SET_TOP_DLU)};
    EnumChildWindows(dlg, pages_place, (LPARAM)&c);

    /* Save and Cancel under the pages, and the window cut to one page */
    int by = dlu_y(dlg, 249);
    RECT b;
    HWND ok = GetDlgItem(dlg, IDOK), cancel = GetDlgItem(dlg, IDCANCEL);
    GetWindowRect(ok, &b);
    MapWindowPoints(NULL, dlg, (POINT *)&b, 2);
    SetWindowPos(ok, NULL, b.left, by, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    GetWindowRect(cancel, &b);
    MapWindowPoints(NULL, dlg, (POINT *)&b, 2);
    SetWindowPos(cancel, NULL, b.left, by, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

    RECT cl;
    GetClientRect(dlg, &cl);
    RECT want = {0, 0, cl.right, dlu_y(dlg, 270)};
    AdjustWindowRectEx(&want, (DWORD)GetWindowLongW(dlg, GWL_STYLE), FALSE,
                       (DWORD)GetWindowLongW(dlg, GWL_EXSTYLE));
    int ww = want.right - want.left, wh = want.bottom - want.top;
    RECT own = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    HWND owner = GetWindow(dlg, GW_OWNER);
    if (owner)
        GetWindowRect(owner, &own);
    SetWindowPos(dlg, NULL, own.left + ((own.right - own.left) - ww) / 2,
                 own.top + ((own.bottom - own.top) - wh) / 2, ww, wh,
                 SWP_NOZORDER | SWP_NOACTIVATE);

    /* the page headings, bold and a little larger */
    HFONT f = (HFONT)SendMessageW(dlg, WM_GETFONT, 0, 0);
    LOGFONTW lf;
    if (f && GetObjectW(f, sizeof lf, &lf)) {
        lf.lfWeight = FW_BOLD;
        lf.lfHeight = lf.lfHeight * 5 / 4;
        HFONT bold = CreateFontIndirectW(&lf);
        if (bold) {
            SetPropW(dlg, L"BookrBold", bold);
            for (int i = 0; i < SET_PAGES; i++)
                SendDlgItemMessageW(dlg, IDC_ST_HEAD0 + i, WM_SETFONT, (WPARAM)bold, FALSE);
        }
    }
    settings_show_page(dlg, s_set_page);
}

/* The list of sections, drawn to match the theme: the chosen one with a
 * yellow bar down its left side. */
static void settings_draw_item(const DRAWITEMSTRUCT *di)
{
    if (di->itemID == (UINT)-1)
        return;
    bool sel = (di->itemState & ODS_SELECTED) != 0;
    RECT r = di->rcItem;
    FillRect(di->hDC, &r, theme_brush(sel ? TC_MENU_HOT : TC_FIELD));
    int h = r.bottom - r.top;
    if (sel) {
        RECT bar = {r.left, r.top + h / 6, r.left + 4, r.bottom - h / 6};
        HBRUSH y = CreateSolidBrush(RGB(232, 212, 77));
        FillRect(di->hDC, &bar, y);
        DeleteObject(y);
    }
    wchar_t t[128];
    LRESULT n = SendMessageW(di->hwndItem, LB_GETTEXTLEN, di->itemID, 0);
    if (n > 0 && n < 128 && SendMessageW(di->hwndItem, LB_GETTEXT, di->itemID, (LPARAM)t) > 0) {
        SetBkMode(di->hDC, TRANSPARENT);
        SetTextColor(di->hDC, theme_colour(TC_TEXT));
        RECT tr = r;
        tr.left += 12;
        tr.right -= 4;
        DrawTextW(di->hDC, t, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    if (di->itemState & ODS_FOCUS)
        DrawFocusRect(di->hDC, &r);
}

static void settings_pages_done(HWND dlg)
{
    EnumChildWindows(dlg, pages_forget, 0);
    RemovePropW(dlg, L"BookrLangDone");
    HFONT bold = (HFONT)RemovePropW(dlg, L"BookrBold");
    if (bold)
        DeleteObject(bold);
}

static INT_PTR CALLBACK settings_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    bool *changed = (bool *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        const wt_settings *s = &g_app.snap.settings;
        ui_set_text(dlg, IDC_ST_SHOP, s->shop_name);
        ui_set_money(dlg, IDC_ST_TAX, s->tax_rate_bp);
        ui_set_money(dlg, IDC_ST_LABOUR, s->labour_rate);
        ui_set_money(dlg, IDC_ST_MARKUP, s->markup_bp);
        ui_set_text(dlg, IDC_ST_CURRENCY, s->currency);
        ui_set_check(dlg, IDC_ST_ATCOST, s->repairs_at_cost);
        ui_set_text(dlg, IDC_ST_SERIAL, s->serial_label);
        ui_set_text(dlg, IDC_ST_COLLECT, s->collect_label);
        ui_set_text(dlg, IDC_ST_COLLECTED, s->collected_label);
        ui_set_text(dlg, IDC_ST_ADDRESS, s->shop_address);
        ui_set_text(dlg, IDC_ST_PHONE, s->shop_phone);
        ui_set_text(dlg, IDC_ST_EMAIL, s->shop_email);
        ui_set_text(dlg, IDC_ST_TAXNO, s->tax_number);
        receipt_init(dlg, s);
        ui_set_multiline(dlg, IDC_ST_CTEXT, s->contract_text, sizeof s->contract_text - 1);
        ui_set_check(dlg, IDC_ST_RCSV, s->report_csv);
        ui_set_check(dlg, IDC_ST_CHECKLIST, s->checklist);
        ui_set_check(dlg, IDC_ST_CLEARPW, s->clear_passwords);
        static const char *const nummode[] = {
            TR_NOOP("Reserve number when a ticket starts (network)"),
            TR_NOOP("Number when saved (single computer)")};
        static const char *const salenum[] = {TR_NOOP("Same numbers as tickets"),
                                              TR_NOOP("Separate: M0000001, M0000002...")};
        static const char *const dateorder[] = {TR_NOOP("Day/month/year"), TR_NOOP("Month/day/year")};
        combo_choices(dlg, IDC_ST_NUMMODE, nummode, 2, s->number_mode == WT_NUMBER_ON_SAVE);
        combo_choices(dlg, IDC_ST_SALENUM, salenum, 2, s->separate_sale_numbers);
        combo_choices(dlg, IDC_ST_DATEORDER, dateorder, 2, s->date_order == WT_DATE_MDY);
        settings_pages_init(dlg);
        return TRUE;
    }
    case WM_DESTROY:
        settings_pages_done(dlg);
        return FALSE;
    case WM_MEASUREITEM:
        if (wp == IDC_ST_PAGES) {
            ((MEASUREITEMSTRUCT *)lp)->itemHeight = (UINT)dlu_y(dlg, 15);
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, TRUE);
            return TRUE;
        }
        return FALSE;
    case WM_DRAWITEM:
        if (wp == IDC_ST_PAGES) {
            settings_draw_item((const DRAWITEMSTRUCT *)lp);
            return TRUE;
        }
        return FALSE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDC_ST_PAGES) {
            if (HIWORD(wp) == LBN_SELCHANGE)
                settings_show_page(dlg, (int)SendDlgItemMessageW(dlg, IDC_ST_PAGES, LB_GETCURSEL, 0, 0));
            return TRUE;
        }
        {
            bool (*go)(HWND) = NULL;
            switch (LOWORD(wp)) {
            case IDC_ST_GO_PW: go = dlg_passwords; break;
            case IDC_ST_GO_EMAIL: go = dlg_email_setup; break;
            case IDC_ST_GO_FTP: case IDC_ST_GO_FTP2: go = dlg_weblink_setup; break;
            case IDC_ST_GO_LAN: go = dlg_lan_setup; break;
            }
            if (go) {
                if (go(dlg))
                    *changed = true;
                return TRUE;
            }
        }
        if (LOWORD(wp) == IDC_ST_RTEST) {
            /* with what the form says now, saved or not */
            wt_settings f = g_app.snap.settings;
            char shop[sizeof f.shop_name], cur[sizeof f.currency];
            if (receipt_read(dlg, &f) &&
                ui_get_text(dlg, (s_bad = IDC_ST_SHOP), shop, sizeof shop, "Shop name") &&
                ui_get_text(dlg, (s_bad = IDC_ST_CURRENCY), cur, sizeof cur, "Currency symbol")) {
                WT_SET(f.shop_name, shop);
                WT_SET(f.currency, cur);
                if (ui_print_test(dlg, &f))
                    ui_msg(dlg, MB_ICONINFORMATION, TR("Test slip sent to %s."), f.receipt_printer);
            } else {
                settings_show_focus(dlg);
            }
            return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        } else if (LOWORD(wp) == IDOK) {
            wt_settings f = g_app.snap.settings;
            if (!ui_get_text(dlg, (s_bad = IDC_ST_SHOP), f.shop_name, sizeof f.shop_name, "Shop name") ||
                !ui_get_money(dlg, (s_bad = IDC_ST_TAX), 0, &f.tax_rate_bp, "Tax rate") ||
                !ui_get_money(dlg, (s_bad = IDC_ST_LABOUR), 0, &f.labour_rate, "Labour rate") ||
                !ui_get_money(dlg, (s_bad = IDC_ST_MARKUP), 0, &f.markup_bp, "Markup") ||
                !ui_get_text(dlg, (s_bad = IDC_ST_CURRENCY), f.currency, sizeof f.currency,
                             "Currency symbol") ||
                !ui_get_text(dlg, (s_bad = IDC_ST_SERIAL), f.serial_label, sizeof f.serial_label,
                             "Serial number label") ||
                !ui_get_text(dlg, (s_bad = IDC_ST_COLLECT), f.collect_label, sizeof f.collect_label,
                             "\"Collect on\" label") ||
                !ui_get_text(dlg, (s_bad = IDC_ST_COLLECTED), f.collected_label, sizeof f.collected_label,
                             "\"Collected on\" label") ||
                !ui_get_text(dlg, (s_bad = IDC_ST_ADDRESS), f.shop_address, sizeof f.shop_address,
                             "Shop address") ||
                !ui_get_text(dlg, (s_bad = IDC_ST_PHONE), f.shop_phone, sizeof f.shop_phone, "Shop phone") ||
                !ui_get_text(dlg, (s_bad = IDC_ST_EMAIL), f.shop_email, sizeof f.shop_email, "Shop email") ||
                !ui_get_text(dlg, (s_bad = IDC_ST_TAXNO), f.tax_number, sizeof f.tax_number,
                             "Tax registration number"))
            {
                settings_show_focus(dlg);
                return TRUE;
            }
            if (!receipt_read(dlg, &f) ||
                !ui_get_multiline(dlg, (s_bad = IDC_ST_CTEXT), f.contract_text, sizeof f.contract_text,
                                  "The service contract text"))
            {
                settings_show_focus(dlg);
                return TRUE;
            }
            f.report_csv = ui_get_check(dlg, IDC_ST_RCSV);
            f.checklist = ui_get_check(dlg, IDC_ST_CHECKLIST);
            f.clear_passwords = ui_get_check(dlg, IDC_ST_CLEARPW);
            if (f.tax_rate_bp > 10000) {
                ui_msg(dlg, MB_ICONWARNING, TR("The tax rate can be at most 100%%."));
                settings_show_page(dlg, 1);
                SetFocus(GetDlgItem(dlg, s_bad = IDC_ST_TAX));
                return TRUE;
            }
            f.repairs_at_cost = ui_get_check(dlg, IDC_ST_ATCOST);
            f.number_mode = SendDlgItemMessageW(dlg, IDC_ST_NUMMODE, CB_GETCURSEL, 0, 0) == 1
                                ? WT_NUMBER_ON_SAVE
                                : WT_NUMBER_ON_START;
            f.separate_sale_numbers =
                SendDlgItemMessageW(dlg, IDC_ST_SALENUM, CB_GETCURSEL, 0, 0) == 1;
            f.date_order = SendDlgItemMessageW(dlg, IDC_ST_DATEORDER, CB_GETCURSEL, 0, 0) == 1
                               ? WT_DATE_MDY
                               : WT_DATE_DMY;
            if (!f.serial_label[0])
                WT_SET(f.serial_label, "Serial number");
            if (!f.collect_label[0])
                WT_SET(f.collect_label, "Collect on");
            if (!f.collected_label[0])
                WT_SET(f.collected_label, "Collected on");
            wt_db db;
            if (!app_begin(&db))
                return TRUE;
            db.settings = f;
            if (app_commit(&db)) {
                *changed = true;
                EndDialog(dlg, IDOK);
            }
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_settings(HWND owner)
{
    bool changed = false;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_SETTINGS), owner, settings_proc,
                    (LPARAM)&changed);
    return changed;
}

bool dlg_holder(HWND owner, uint32_t number)
{
    customer_ctx cx = {number, 0, false, true, false};
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_HOLDER), owner, customer_proc,
                    (LPARAM)&cx);
    return cx.changed;
}

/* Suppliers have the account holders' full form, numbered automatically. */
bool dlg_supplier(HWND owner, uint32_t number, uint32_t *created)
{
    customer_ctx cx = {number, 0, false, true, true};
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_HOLDER), owner, customer_proc,
                    (LPARAM)&cx);
    if (created)
        *created = cx.created;
    return cx.changed;
}
