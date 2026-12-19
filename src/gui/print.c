/* Bookr GUI - booking slips on the receipt (POS) printer. */
#include "gui.h"

#include "receipt.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <winspool.h>

/* Report a printing problem; nothing is locked while this shows. */
static void print_failed(HWND owner, const char *printer, wt_status st)
{
    if (st == WT_ERR_NOT_FOUND)
        ui_msg(owner, MB_ICONWARNING,
               TR("The receipt printer \"%s\" was not found.\nCheck its name in Setup > Settings."),
               printer);
    else
        ui_msg(owner, MB_ICONWARNING,
               TR("The slip could not be sent to \"%s\" (%s).\nCheck that the printer is switched "
               "on and connected."),
               printer, wt_status_str(st));
}

static bool send(HWND owner, const wt_settings *s, const wt_buf *b, const char *doc)
{
    if (!s->receipt_printer[0]) {
        ui_msg(owner, MB_ICONINFORMATION,
               TR("No receipt printer is set up yet.\nChoose it in Setup > Settings, under "
               "Receipt printer."));
        return false;
    }
    wt_status st = wt_print_raw(s->receipt_printer, doc, b->data, b->len);
    if (st != WT_OK) {
        print_failed(owner, s->receipt_printer, st);
        return false;
    }
    return true;
}

bool ui_print_slip(HWND owner, const char *ticket_no, bool automatic)
{
    const wt_db *db = &g_app.snap;
    if (automatic && (!db->settings.receipt_auto || !db->settings.receipt_printer[0]))
        return false; /* not wanted, or not set up: say nothing */
    const wt_ticket *t = NULL;
    for (size_t i = 0; i < db->ntickets && !t; i++)
        if (strcmp(db->tickets[i].number, ticket_no) == 0)
            t = &db->tickets[i];
    if (!t)
        return false;
    wt_buf b = {0};
    bool ok = false;
    if (wt_receipt_ticket(db, t, WT_RECEIPT_ESCPOS, &b) != WT_OK) {
        ui_msg(owner, MB_ICONERROR, TR("Out of memory making the slip."));
    } else {
        char doc[40];
        snprintf(doc, sizeof doc, TR("Ticket %s"), t->number);
        ok = send(owner, &db->settings, &b, doc);
    }
    wt_buf_free(&b);
    return ok;
}

bool ui_print_test(HWND owner, const wt_settings *s)
{
    wt_buf b = {0};
    bool ok = false;
    if (wt_receipt_test(s, WT_RECEIPT_ESCPOS, &b) == WT_OK)
        ok = send(owner, s, &b, TR("Printer test"));
    wt_buf_free(&b);
    return ok;
}

void ui_combo_fill_printers(HWND dlg, int id, const char *current)
{
    HWND cb = GetDlgItem(dlg, id);
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);
    SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)trw(L"(none)"));
    DWORD need = 0, count = 0;
    EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, NULL, 4, NULL, 0, &need,
                  &count);
    BYTE *buf = need ? malloc(need) : NULL;
    if (buf && EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, NULL, 4, buf, need,
                             &need, &count)) {
        PRINTER_INFO_4W *p = (PRINTER_INFO_4W *)buf;
        for (DWORD i = 0; i < count; i++)
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)p[i].pPrinterName);
    }
    free(buf);
    LRESULT sel = 0;
    if (current[0]) {
        wchar_t *w = ui_wide(current);
        sel = SendMessageW(cb, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)w);
        if (sel < 0) /* set up, but not installed here: keep it */
            sel = SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
    }
    SendMessageW(cb, CB_SETCURSEL, (WPARAM)(sel < 0 ? 0 : sel), 0);
}
