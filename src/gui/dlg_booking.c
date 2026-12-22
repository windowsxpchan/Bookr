/* Bookr GUI - the booking-in checklist and the customer's approval of the
 * estimate, both opened from the ticket window. See booking.h. */
#include "gui.h"

#include "strutil.h"

#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------- checklist */

static INT_PTR CALLBACK checklist_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    checklist_form *f = (checklist_form *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        f = (checklist_form *)lp;
        for (int i = 0; i < WT_CHECK_COUNT; i++) {
            int id = IDC_CK_FIRST + i;
            ui_set_text(dlg, IDC_CK_LABEL + i, TR(wt_check_items[i]));
            for (int a = 0; a < WT_CHECK_ANSWERS; a++)
                ui_combo_add(dlg, id, wt_check_answer_label((wt_check_answer)a));
            SendDlgItemMessageW(dlg, id, CB_SETCURSEL, wt_check_get(f->checklist, (size_t)i), 0);
            ui_enable(dlg, id, !f->read_only);
        }
        ui_set_text(dlg, IDC_CK_DAMAGE, f->condition);
        SendDlgItemMessageW(dlg, IDC_CK_DAMAGE, EM_SETLIMITTEXT, sizeof f->condition - 1, 0);
        ui_enable(dlg, IDC_CK_DAMAGE, !f->read_only);
        ui_enable(dlg, IDC_CK_ALL, !f->read_only);
        ui_show(dlg, IDOK, !f->read_only);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDC_CK_ALL) {
            /* only the blank ones, so faults already picked stay */
            for (int i = 0; i < WT_CHECK_COUNT; i++)
                if (SendDlgItemMessageW(dlg, IDC_CK_FIRST + i, CB_GETCURSEL, 0, 0) <= 0)
                    SendDlgItemMessageW(dlg, IDC_CK_FIRST + i, CB_SETCURSEL, WT_CHECK_WORKS, 0);
        } else if (LOWORD(wp) == IDOK) {
            if (f->read_only || !ui_get_text(dlg, IDC_CK_DAMAGE, f->condition, sizeof f->condition,
                                             "Existing damage"))
                return TRUE;
            for (int i = 0; i < WT_CHECK_COUNT; i++) {
                LRESULT a = SendDlgItemMessageW(dlg, IDC_CK_FIRST + i, CB_GETCURSEL, 0, 0);
                wt_check_set(f->checklist, (size_t)i,
                             a > 0 ? (wt_check_answer)a : WT_CHECK_BLANK);
            }
            EndDialog(dlg, IDOK);
        } else if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_checklist(HWND owner, checklist_form *f)
{
    return DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_CHECKLIST), owner, checklist_proc,
                           (LPARAM)f) == IDOK;
}

/* -------------------------------------------------------------- approval */

/* the choices in the Answer list */
static const wt_approval k_answers[] = {WT_APPROVAL_APPROVED, WT_APPROVAL_DECLINED,
                                        WT_APPROVAL_WAITING, WT_APPROVAL_NONE};

static wt_approval chosen(HWND dlg)
{
    LRESULT i = SendDlgItemMessageW(dlg, IDC_AP_ANSWER, CB_GETCURSEL, 0, 0);
    return i >= 0 && i < (LRESULT)WT_ARRAY_LEN(k_answers) ? k_answers[i] : WT_APPROVAL_NONE;
}

static void sync_answer(HWND dlg)
{
    wt_approval a = chosen(dlg);
    bool answer = a == WT_APPROVAL_APPROVED || a == WT_APPROVAL_DECLINED;
    ui_enable(dlg, IDC_AP_PRICE, a != WT_APPROVAL_NONE);
    ui_enable(dlg, IDC_AP_BY, answer);
    ui_enable(dlg, IDC_AP_METHOD, answer);
}

static INT_PTR CALLBACK approval_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    approval_form *f = (approval_form *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        f = (approval_form *)lp;
        static const char *const names[] = {TR_NOOP("Approved"), TR_NOOP("Declined"),
                                            TR_NOOP("Asked, waiting for an answer"),
                                            TR_NOOP("Nothing recorded")};
        for (size_t i = 0; i < WT_ARRAY_LEN(names); i++)
            ui_combo_add(dlg, IDC_AP_ANSWER, names[i]);
        SendDlgItemMessageW(dlg, IDC_AP_ANSWER, CB_SETCURSEL,
                            f->state == WT_APPROVAL_DECLINED ? 1 : 0, 0);
        for (size_t i = 0; i < WT_APPROVAL_METHODS; i++)
            ui_combo_add(dlg, IDC_AP_METHOD, wt_approval_methods[i]);
        SendDlgItemMessageW(dlg, IDC_AP_METHOD, CB_SETCURSEL, 0, 0);
        if (f->method[0])
            ui_set_text(dlg, IDC_AP_METHOD, TR(f->method));
        if (f->amount > 0)
            ui_set_money(dlg, IDC_AP_PRICE, f->amount);
        ui_set_text(dlg, IDC_AP_BY, f->by);
        ui_set_text(dlg, IDC_AP_NOW, f->now[0] ? f->now : TR("Nothing recorded yet."));
        sync_answer(dlg);
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDC_AP_ANSWER && HIWORD(wp) == CBN_SELCHANGE) {
            sync_answer(dlg);
        } else if (LOWORD(wp) == IDOK) {
            f->state = chosen(dlg);
            bool answer = f->state == WT_APPROVAL_APPROVED || f->state == WT_APPROVAL_DECLINED;
            f->amount = 0;
            if (f->state != WT_APPROVAL_NONE) {
                if (!ui_get_money(dlg, IDC_AP_PRICE, 0, &f->amount, "Price"))
                    return TRUE;
                if (f->amount <= 0) {
                    ui_msg(dlg, MB_ICONWARNING, TR("Enter the price the customer was given."));
                    SetFocus(GetDlgItem(dlg, IDC_AP_PRICE));
                    return TRUE;
                }
            }
            f->by[0] = f->method[0] = '\0';
            if (answer) {
                if (!ui_get_text(dlg, IDC_AP_BY, f->by, sizeof f->by, "Name") ||
                    !ui_get_text(dlg, IDC_AP_METHOD, f->method, sizeof f->method, "How"))
                    return TRUE;
                if (!f->by[0]) {
                    ui_msg(dlg, MB_ICONWARNING, TR("Enter the name of the person who answered."));
                    SetFocus(GetDlgItem(dlg, IDC_AP_BY));
                    return TRUE;
                }
            }
            EndDialog(dlg, IDOK);
        } else if (LOWORD(wp) == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
        }
        return TRUE;
    }
    return FALSE;
}

bool dlg_approval(HWND owner, approval_form *f)
{
    return DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_APPROVAL), owner, approval_proc,
                           (LPARAM)f) == IDOK;
}
