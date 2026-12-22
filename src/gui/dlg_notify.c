/* Bookr GUI - telling a customer about their repair (Notify), and
 * Setup > Email and notifications. See notify.h and smtp.h. */
#include "gui.h"

#include "notify.h"
#include "smtp.h"
#include "strutil.h"

#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MSG_MAX 1024

typedef struct {
    char number[WT_TICKET_NO_LEN + 1];
    bool changed;
} notify_ctx;

static const wt_customer *customer_of(const char *ticket_no)
{
    const wt_ticket *t = wt_db_ticket(&g_app.snap, ticket_no);
    return t ? wt_db_customer(&g_app.snap, t->customer_no) : NULL;
}

static void show_last(HWND dlg, const notify_ctx *cx)
{
    const wt_notification *n = wt_db_last_notification(&g_app.snap, cx->number);
    char text[160];
    WT_SET(text, TR("Not notified yet."));
    if (n) {
        char d[11], t[6];
        wt_date_format(n->date, d);
        wt_time_format(n->time, t);
        snprintf(text, sizeof text, TR("Last notified %s %s: %s (%s)."), d, t,
                 TR(wt_note_kind_label(n->kind)), TR(wt_note_method_label(n->method)));
    }
    ui_set_text(dlg, IDC_NF_LAST, text);
}

static void fill_message(HWND dlg, const notify_ctx *cx)
{
    wt_note_kind k = SendDlgItemMessageW(dlg, IDC_NF_KIND, CB_GETCURSEL, 0, 0) == 1
                         ? WT_NOTE_UPDATE
                         : WT_NOTE_READY;
    char msg[MSG_MAX];
    wt_db_note_message(&g_app.snap, cx->number, k, msg, sizeof msg);
    ui_set_multiline(dlg, IDC_NF_TEXT, msg, MSG_MAX - 1);
}

static bool log_it(HWND dlg, notify_ctx *cx, wt_note_method m)
{
    wt_note_kind k = SendDlgItemMessageW(dlg, IDC_NF_KIND, CB_GETCURSEL, 0, 0) == 1
                         ? WT_NOTE_UPDATE
                         : WT_NOTE_READY;
    wt_db db;
    if (!app_begin(&db))
        return false;
    wt_status st = wt_db_log_notification(&db, cx->number, k, m);
    if (st != WT_OK) {
        app_abort(&db);
        ui_error(dlg, TR("Recording the notification failed"), st);
        return false;
    }
    if (!app_commit(&db))
        return false;
    cx->changed = true;
    show_last(dlg, cx);
    return true;
}

static bool copy_text(HWND dlg, const char *utf8)
{
    wchar_t *w = ui_wide(utf8);
    size_t n = (wcslen(w) + 1) * sizeof *w;
    bool ok = false;
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n);
    if (h && OpenClipboard(dlg)) {
        memcpy(GlobalLock(h), w, n);
        GlobalUnlock(h);
        EmptyClipboard();
        ok = SetClipboardData(CF_UNICODETEXT, h) != NULL;
        CloseClipboard();
    }
    if (!ok && h)
        GlobalFree(h);
    free(w);
    return ok;
}

static void send_email(HWND dlg, notify_ctx *cx, const char *msg)
{
    const wt_customer *c = customer_of(cx->number);
    const wt_settings *s = &g_app.snap.settings;
    if (!c || !wt_email_valid(c->email)) {
        ui_msg(dlg, MB_ICONWARNING,
               TR("%s has no email address. Add one on the customer's details, or use WhatsApp or a "
               "text."),
               c ? c->name : TR("The customer"));
        return;
    }
    if (!s->smtp_host[0] || !wt_email_valid(s->smtp_from)) {
        ui_msg(dlg, MB_ICONWARNING, TR("Set up the email account first: Setup > Email and "
                                    "notifications."));
        return;
    }
    const wt_ticket *t = wt_db_ticket(&g_app.snap, cx->number);
    wt_note_fields f = {c->name,          t->number, t->description, t->status, "",
                        s->shop_name,     s->shop_phone};
    char subject[400], pw[256], err[600];
    wt_note_fill(s->notify_subject, &f, subject, sizeof subject);
    wt_smtp_password_load(pw, sizeof pw);
    wt_smtp_account a = {s->smtp_host, s->smtp_port, (wt_smtp_security)s->smtp_security,
                         s->smtp_user, pw,           s->smtp_from,
                         s->shop_name};
    HCURSOR old = SetCursor(LoadCursorW(NULL, IDC_WAIT));
    wt_status st = wt_smtp_send(&a, c->email, subject, msg, err, sizeof err);
    SetCursor(old);
    SecureZeroMemory(pw, sizeof pw);
    if (st != WT_OK) {
        ui_msg(dlg, MB_ICONERROR, TR("The email wasn't sent.\n\n%s"), err[0] ? err : wt_status_str(st));
        return;
    }
    if (log_it(dlg, cx, WT_NOTE_EMAIL))
        ui_msg(dlg, MB_ICONINFORMATION, TR("Emailed %s at %s."), c->name, c->email);
}

static void send_whatsapp(HWND dlg, notify_ctx *cx, const char *msg)
{
    const wt_customer *c = customer_of(cx->number);
    const char *phone = c ? (c->phone[0] ? c->phone : c->mobile) : "";
    char num[24];
    if (!wt_phone_international(phone, g_app.snap.settings.notify_country, num, sizeof num)) {
        ui_msg(dlg, MB_ICONWARNING, TR("%s has no usable contact number for WhatsApp."),
               c ? c->name : TR("The customer"));
        return;
    }
    size_t size = strlen(msg) * 6 + 64;
    char *enc = malloc(size), *url = malloc(size + 64);
    if (enc && url && wt_url_encode(msg, enc, size)) {
        snprintf(url, size + 64, "https://wa.me/%s?text=%s", num, enc);
        wchar_t *w = ui_wide(url);
        INT_PTR r = (INT_PTR)ShellExecuteW(dlg, L"open", w, NULL, NULL, SW_SHOWNORMAL);
        free(w);
        if (r <= 32)
            ui_msg(dlg, MB_ICONERROR, TR("WhatsApp couldn't be opened."));
        else if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION,
                        TR("WhatsApp opens with the message for %s. Did you send it?"),
                        c->name) == IDYES)
            log_it(dlg, cx, WT_NOTE_WHATSAPP);
    }
    free(enc);
    free(url);
}

static INT_PTR CALLBACK notify_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    notify_ctx *cx = (notify_ctx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        cx = (notify_ctx *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)cx);
        const wt_ticket *t = wt_db_ticket(&g_app.snap, cx->number);
        const wt_customer *c = customer_of(cx->number);
        char head[400];
        snprintf(head, sizeof head, TR("Ticket %s, %s\n%s%s%s%s%s"), t->number, t->description,
                 c ? c->name : "", c && (c->phone[0] || c->mobile[0]) ? ", " : "",
                 c ? (c->phone[0] ? c->phone : c->mobile) : "", c && c->email[0] ? ", " : "",
                 c ? c->email : "");
        ui_set_text(dlg, IDC_NF_HEAD, head);
        ui_combo_add(dlg, IDC_NF_KIND, wt_note_kind_label(WT_NOTE_READY));
        ui_combo_add(dlg, IDC_NF_KIND, wt_note_kind_label(WT_NOTE_UPDATE));
        SendDlgItemMessageW(dlg, IDC_NF_KIND, CB_SETCURSEL,
                            t->completed && !wt_ticket_stopped(t) ? 0 : 1, 0);
        fill_message(dlg, cx);
        show_last(dlg, cx);
        ui_enable(dlg, IDC_NF_EMAIL, c && c->email[0]);
        return TRUE;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id == IDC_NF_KIND && HIWORD(wp) == CBN_SELCHANGE) {
            fill_message(dlg, cx);
            break;
        }
        char text[MSG_MAX];
        if ((id == IDC_NF_EMAIL || id == IDC_NF_WHATSAPP || id == IDC_NF_COPY ||
             id == IDC_NF_PHONED) &&
            !ui_get_multiline(dlg, IDC_NF_TEXT, text, sizeof text, "The message"))
            break;
        if ((id == IDC_NF_EMAIL || id == IDC_NF_WHATSAPP || id == IDC_NF_COPY) && !text[0]) {
            ui_msg(dlg, MB_ICONWARNING, TR("Type the message first."));
            break;
        }
        switch (id) {
        case IDC_NF_EMAIL: send_email(dlg, cx, text); break;
        case IDC_NF_WHATSAPP: send_whatsapp(dlg, cx, text); break;
        case IDC_NF_COPY:
            if (!copy_text(dlg, text))
                ui_msg(dlg, MB_ICONERROR, TR("The message couldn't be copied."));
            else if (ui_msg(dlg, MB_YESNO | MB_ICONQUESTION,
                            TR("The message is copied: paste it into a text message. Record it as "
                            "sent?")) == IDYES)
                log_it(dlg, cx, WT_NOTE_TEXT);
            break;
        case IDC_NF_PHONED: log_it(dlg, cx, WT_NOTE_PHONED); break;
        case IDCANCEL: EndDialog(dlg, IDCANCEL); break;
        }
        return TRUE;
    }
    }
    return FALSE;
}

bool dlg_notify(HWND owner, const char *ticket_no)
{
    notify_ctx cx = {0};
    const wt_ticket *t = wt_db_ticket(&g_app.snap, ticket_no);
    if (!t)
        return false;
    if (t->customer_no == WT_WALK_IN || !customer_of(ticket_no)) {
        ui_msg(owner, MB_ICONINFORMATION, TR("This ticket has no customer to notify."));
        return false;
    }
    WT_SET(cx.number, t->number);
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_NOTIFY), owner, notify_proc, (LPARAM)&cx);
    return cx.changed;
}

/* -------------------------------------- Setup > Email and notifications */

static bool read_account(HWND dlg, wt_settings *s, char *pw, size_t pwsize)
{
    char port[8];
    wt_settings n = *s;
    if (!ui_get_text(dlg, IDC_EM_HOST, n.smtp_host, sizeof n.smtp_host, "Server") ||
        !ui_get_text(dlg, IDC_EM_PORT, port, sizeof port, "Port") ||
        !ui_get_text(dlg, IDC_EM_USER, n.smtp_user, sizeof n.smtp_user, "User name") ||
        !ui_get_text(dlg, IDC_EM_FROM, n.smtp_from, sizeof n.smtp_from, "Shop's email address") ||
        !ui_get_text(dlg, IDC_EM_SUBJECT, n.notify_subject, sizeof n.notify_subject, "Subject") ||
        !ui_get_multiline(dlg, IDC_EM_READY, n.notify_ready, sizeof n.notify_ready,
                          "Ready to collect message") ||
        !ui_get_multiline(dlg, IDC_EM_UPDATE, n.notify_update, sizeof n.notify_update,
                          "Repair update message") ||
        !ui_get_text(dlg, IDC_EM_COUNTRY, n.notify_country, sizeof n.notify_country,
                     "Country code"))
        return false;
    wchar_t w[256];
    GetDlgItemTextW(dlg, IDC_EM_PASSWORD, w, 256);
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, pw, (int)pwsize, NULL, NULL))
        pw[0] = '\0';
    SecureZeroMemory(w, sizeof w);
    n.smtp_security = (int)SendDlgItemMessageW(dlg, IDC_EM_SECURITY, CB_GETCURSEL, 0, 0);
    if (n.smtp_security < 0)
        n.smtp_security = WT_SMTP_STARTTLS;
    const char *bad = NULL;
    int focus = 0;
    if (wt_settings_set(&n, "smtp_port", port) != WT_OK)
        bad = TR("The port is a number from 1 to 65535 (usually 587, or 465 with TLS)."), focus = IDC_EM_PORT;
    else if (n.smtp_from[0] && !wt_email_valid(n.smtp_from))
        bad = TR("The shop's email address isn't valid."), focus = IDC_EM_FROM;
    else if (n.smtp_host[0] && !n.smtp_from[0])
        bad = TR("Type the shop's email address: messages are sent from it."), focus = IDC_EM_FROM;
    else if (wt_settings_set(&n, "notify_country", n.notify_country) != WT_OK)
        bad = TR("The country code is digits only, such as 44."), focus = IDC_EM_COUNTRY;
    if (bad) {
        ui_msg(dlg, MB_ICONWARNING, "%s", bad);
        SetFocus(GetDlgItem(dlg, focus));
        return false;
    }
    *s = n;
    return true;
}

#define PW_UNCHANGED "\x01\x01\x01\x01\x01\x01\x01\x01"

static INT_PTR CALLBACK email_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    bool *changed = (bool *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        const wt_settings *s = &g_app.snap.settings;
        char port[8], pw[256];
        snprintf(port, sizeof port, "%d", s->smtp_port);
        ui_set_text(dlg, IDC_EM_HOST, s->smtp_host);
        ui_set_text(dlg, IDC_EM_PORT, port);
        ui_combo_add(dlg, IDC_EM_SECURITY, TR("STARTTLS (usually port 587)"));
        ui_combo_add(dlg, IDC_EM_SECURITY, TR("TLS (usually port 465)"));
        ui_combo_add(dlg, IDC_EM_SECURITY, TR("None (local network only)"));
        SendDlgItemMessageW(dlg, IDC_EM_SECURITY, CB_SETCURSEL, (WPARAM)s->smtp_security, 0);
        ui_set_text(dlg, IDC_EM_USER, s->smtp_user);
        /* the saved password is never shown: a placeholder stands for it */
        bool have = wt_smtp_password_load(pw, sizeof pw) && pw[0];
        SecureZeroMemory(pw, sizeof pw);
        ui_set_text(dlg, IDC_EM_PASSWORD, have ? PW_UNCHANGED : "");
        ui_set_text(dlg, IDC_EM_FROM, s->smtp_from);
        ui_set_text(dlg, IDC_EM_SUBJECT, s->notify_subject);
        ui_set_multiline(dlg, IDC_EM_READY, s->notify_ready, WT_TEMPLATE_MAX - 1);
        ui_set_multiline(dlg, IDC_EM_UPDATE, s->notify_update, WT_TEMPLATE_MAX - 1);
        ui_set_text(dlg, IDC_EM_COUNTRY, s->notify_country);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_EM_TEST: {
            wt_settings s = g_app.snap.settings;
            char pw[256], to[81], err[600];
            if (!read_account(dlg, &s, pw, sizeof pw) ||
                !ui_get_text(dlg, IDC_EM_TEST_TO, to, sizeof to, "Send a test to"))
                break;
            if (!to[0])
                wt_strcpy(to, sizeof to, s.smtp_from);
            if (strcmp(pw, PW_UNCHANGED) == 0)
                wt_smtp_password_load(pw, sizeof pw);
            wt_smtp_account a = {s.smtp_host, s.smtp_port, (wt_smtp_security)s.smtp_security,
                                 s.smtp_user, pw,          s.smtp_from,
                                 s.shop_name};
            char body[300];
            snprintf(body, sizeof body,
                     TR("This is a test message from Bookr at %s.\nThe email account is set up "
                     "correctly.\n"),
                     s.shop_name);
            HCURSOR old = SetCursor(LoadCursorW(NULL, IDC_WAIT));
            wt_status st = wt_smtp_send(&a, to, TR("Bookr test message"), body, err, sizeof err);
            SetCursor(old);
            SecureZeroMemory(pw, sizeof pw);
            if (st == WT_OK)
                ui_msg(dlg, MB_ICONINFORMATION, TR("A test message was sent to %s."), to);
            else
                ui_msg(dlg, MB_ICONERROR, TR("The test message wasn't sent.\n\n%s"),
                       err[0] ? err : wt_status_str(st));
            break;
        }
        case IDOK: {
            char pw[256];
            wt_db db;
            wt_settings s = g_app.snap.settings;
            if (!read_account(dlg, &s, pw, sizeof pw))
                break;
            if (strcmp(pw, PW_UNCHANGED) != 0 && wt_smtp_password_save(pw) != WT_OK)
                ui_msg(dlg, MB_ICONERROR, TR("The password couldn't be saved on this PC."));
            SecureZeroMemory(pw, sizeof pw);
            if (!app_begin(&db))
                break;
            WT_SET(db.settings.smtp_host, s.smtp_host);
            db.settings.smtp_port = s.smtp_port;
            db.settings.smtp_security = s.smtp_security;
            WT_SET(db.settings.smtp_user, s.smtp_user);
            WT_SET(db.settings.smtp_from, s.smtp_from);
            WT_SET(db.settings.notify_subject, s.notify_subject);
            WT_SET(db.settings.notify_ready, s.notify_ready);
            WT_SET(db.settings.notify_update, s.notify_update);
            WT_SET(db.settings.notify_country, s.notify_country);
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

bool dlg_email_setup(HWND owner)
{
    bool changed = false;
    DialogBoxParamW(g_app.inst, MAKEINTRESOURCEW(IDD_EMAIL), owner, email_proc, (LPARAM)&changed);
    return changed;
}
