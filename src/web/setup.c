/* Bookr web - settings, passwords, email, backup and restore, importing old
 * WorkTracer data, resetting the database and the WebLink export. */
#include "web.h"

#include "backup.h"
#include "import_old.h"
#include "publish.h"
#include "receipt.h"
#include "smtp.h"
#include "weblink.h"

#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- labels */

typedef struct {
    const char *key, *label, *group;
} setting_label;

static const setting_label k_labels[] = {
    {"shop_name", "Shop name", "The shop"},
    {"shop_address", "Address (one line)", "The shop"},
    {"shop_phone", "Phone", "The shop"},
    {"shop_email", "Email", "The shop"},
    {"tax_number", "Tax (VAT) number", "The shop"},
    {"currency", "Currency sign", "The shop"},
    {"tax_rate", "Tax rate %", "Prices"},
    {"labour_rate", "Labour rate per hour", "Prices"},
    {"markup", "Standard stock markup %", "Prices"},
    {"repairs_at_cost", "Stock used on repairs charged at cost", "Prices"},
    {"number_mode", "Ticket numbering", "Tickets"},
    {"sale_numbering", "Counter sale numbers (shared / separate)", "Tickets"},
    {"serial_label", "Name of the serial number field", "Tickets"},
    {"collect_label", "Name of the collect-on field", "Tickets"},
    {"collected_label", "Name of the collected-on field", "Tickets"},
    {"date_order", "Date order on WebLink files (dmy / mdy / ymd)", "Tickets"},
    {"quote_days", "Quotations valid for (days, 0 = no limit)", "Tickets"},
    {"receipt_printer", "Receipt printer", "Receipt printer"},
    {"receipt_width", "Characters a line (48 or 42 = 80 mm, 32 = 58 mm)", "Receipt printer"},
    {"receipt_copies", "Copies", "Receipt printer"},
    {"receipt_auto", "Print a slip when a new ticket is saved", "Receipt printer"},
    {"receipt_cut", "Cut the paper after each slip", "Receipt printer"},
    {"receipt_footer", "Terms at the bottom of the slip", "Receipt printer"},
    {"day_start", "Shop opens", "Scheduler"},
    {"day_end", "Shop closes", "Scheduler"},
    {"slot_minutes", "Slot length (15, 30 or 60 minutes)", "Scheduler"},
    {"contract_text", "Terms printed on service contracts", "Other"},
    {"report_csv", "Also save each report as a spreadsheet", "Other"},
    {"backup_prompt", "Offer a backup when Bookr.exe closes", "Other"},
    {"backup_folder", "Backup folder", "Other"},
};

static const setting_label *label_of(const char *key)
{
    for (size_t i = 0; i < sizeof k_labels / sizeof k_labels[0]; i++)
        if (strcmp(k_labels[i].key, key) == 0)
            return &k_labels[i];
    return NULL;
}

/* email settings are on their own page */
static bool is_email_key(const char *key)
{
    return strncmp(key, "smtp_", 5) == 0 || strncmp(key, "notify_", 7) == 0 ||
           strncmp(key, "ftp_", 4) == 0;
}

static bool is_bool(const char *v)
{
    return strcmp(v, "yes") == 0 || strcmp(v, "no") == 0;
}

static void printer_select(web_req *r, const char *cur)
{
    out(r, "<div class=\"fld\"><label>Receipt printer</label><select name=\"s_receipt_printer\">"
           "<option value=\"\">(none)</option>");
    DWORD need = 0, n = 0;
    EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, NULL, 4, NULL, 0, &need, &n);
    BYTE *buf = need ? malloc(need) : NULL;
    bool found = false;
    if (buf && EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, NULL, 4, buf, need,
                             &need, &n)) {
        PRINTER_INFO_4W *p = (PRINTER_INFO_4W *)buf;
        for (DWORD i = 0; i < n; i++) {
            char name[221];
            if (!WideCharToMultiByte(CP_UTF8, 0, p[i].pPrinterName, -1, name, sizeof name, NULL,
                                     NULL))
                continue;
            bool sel = strcmp(name, cur) == 0;
            found |= sel;
            out(r, "<option value=\"%s\"%s>%s</option>", E(name), sel ? " selected" : "",
                E(name));
        }
    }
    free(buf);
    if (cur[0] && !found)
        out(r, "<option value=\"%s\" selected>%s (not found on this PC)</option>", E(cur), E(cur));
    out(r, "</select></div>");
}

/* ----------------------------------------------------------------- setup */

void route_setup(web_req *r)
{
    wt_db db;
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    if (!need_setup(r, &db, WT_AREA_SETUP))
        return;
    if (r->post) {
        const char *what = PV(r, "do", "save");
        if (strcmp(what, "testslip") == 0) {
            wt_buf b = {0};
            wt_status st = wt_receipt_test(&db.settings, WT_RECEIPT_ESCPOS, &b);
            const char *msg;
            if (!db.settings.receipt_printer[0])
                msg = "Choose the receipt printer first.";
            else if (st == WT_OK && wt_print_raw(db.settings.receipt_printer, "Bookr test slip",
                                                 b.data, b.len) == WT_OK)
                msg = F("Printed a test slip on %s.", db.settings.receipt_printer);
            else
                msg = F("The test slip couldn't be printed on %s.",
                        db.settings.receipt_printer);
            wt_buf_free(&b);
            wt_db_close(&db);
            redirect(r, "/setup?msg=%s", U(msg));
            return;
        }
        if (strcmp(what, "ftp") == 0 || strcmp(what, "ftpupload") == 0) {
            wt_settings s = db.settings;
            const char *keys[] = {"ftp_host", "ftp_port", "ftp_user", "ftp_folder"};
            for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
                const char *v = P(r, keys[i]);
                if (v && wt_settings_set(&s, keys[i], v) != WT_OK) {
                    wt_db_close(&db);
                    web_error_page(r, 400, "\"%s\" isn't a valid value for %s.", v, keys[i]);
                    return;
                }
            }
            s.ftp_auto = PB(r, "ftp_auto");
            const char *pw = PV(r, "ftp_password", "");
            if (strcmp(what, "ftpupload") == 0) {
                wt_db tmp = db; /* read only, with the settings from the form */
                tmp.settings = s;
                char err[400];
                wt_status st = wt_weblink_publish(&tmp, pw[0] ? pw : NULL, err, sizeof err);
                wt_db_close(&db);
                redirect(r, "/setup?msg=%s",
                         U(st == WT_OK ? "Uploaded the WebLink files."
                                       : F("The WebLink upload failed: %s", err)));
                return;
            }
            if (s.ftp_auto && !s.ftp_host[0]) {
                wt_db_close(&db);
                web_error_page(r, 400, "Give the FTP server to upload automatically.");
                return;
            }
            if (pw[0] || PB(r, "ftp_clear"))
                wt_ftp_password_save(PB(r, "ftp_clear") ? NULL : pw);
            db.settings = s;
            if (db_commit(r, &db))
                redirect(r, "/setup?msg=%s", U("Saved the WebLink upload settings."));
            return;
        }
        if (strcmp(what, "weblink") == 0) {
            char *dir = data_file(&db, "weblink", "");
            wt_status st = dir ? wt_weblink_export(&db, dir) : WT_ERR_NOMEM;
            const char *msg = st == WT_OK ? F("Wrote the WebLink files to %s", dir)
                                          : F("The WebLink export failed: %s.", status_text(st));
            free(dir);
            wt_db_close(&db);
            redirect(r, "/setup?msg=%s", U(msg));
            return;
        }
        wt_settings s = db.settings;
        const char *key;
        char val[WT_SETTING_VALUE_MAX];
        for (size_t i = 0; wt_settings_get(&db.settings, i, &key, val); i++) {
            if (is_email_key(key))
                continue;
            const char *posted = P(r, F("s_%s", key));
            if (is_bool(val))
                posted = PB(r, F("s_%s", key)) ? "yes" : "no";
            if (!posted)
                continue;
            if (wt_settings_set(&s, key, posted) != WT_OK) {
                const setting_label *l = label_of(key);
                wt_db_close(&db);
                web_error_page(r, 400, "%s: \"%s\" isn't a valid value.",
                               l ? l->label : key, posted);
                return;
            }
        }
        db.settings = s;
        if (db_commit(r, &db))
            redirect(r, "/setup?msg=%s", U("Saved the settings."));
        return;
    }

    page_begin(r, &db, "Setup");
    out(r, "<h1>Setup</h1><div class=\"bar\"><a class=\"btn plain\" href=\"/passwords\">"
           "Passwords</a> <a class=\"btn plain\" href=\"/email\">Email and notifications</a> "
           "<a class=\"btn plain\" href=\"/backup\">Back up and restore</a> <a class=\"btn plain\" "
           "href=\"/import\">Import old WorkTracer data</a> <a class=\"btn plain\" "
           "href=\"/reset\">Reset database</a> <a class=\"btn plain\" href=\"/employees\">"
           "Employees</a> <a class=\"btn plain\" href=\"/holder\">Account holders</a> "
           "<a class=\"btn plain\" href=\"/suppliers\">Suppliers</a></div>");
    out(r, "<p>Colours in this browser: <a href=\"/theme?light=%d\">%s</a></p>", r->light ? 0 : 1,
        r->light ? "switch to dark" : "switch to light");
    form_begin(r, "/setup");
    f_hidden(r, "do", "save");
    const char *groups[] = {"The shop", "Prices", "Tickets", "Receipt printer", "Scheduler",
                            "Other"};
    for (size_t g = 0; g < sizeof groups / sizeof groups[0]; g++) {
        out(r, "<h2>%s</h2>", groups[g]);
        const char *key;
        char val[WT_SETTING_VALUE_MAX];
        for (size_t i = 0; wt_settings_get(&db.settings, i, &key, val); i++) {
            if (is_email_key(key))
                continue;
            const setting_label *l = label_of(key);
            const char *grp = l ? l->group : "Other";
            if (strcmp(grp, groups[g]) != 0)
                continue;
            const char *label = l ? l->label : key;
            const char *name = F("s_%s", key);
            if (strcmp(key, "receipt_printer") == 0)
                printer_select(r, val);
            else if (is_bool(val))
                f_check(r, label, name, strcmp(val, "yes") == 0);
            else if (strcmp(key, "receipt_footer") == 0 || strcmp(key, "contract_text") == 0)
                f_area(r, label, name, val, 240);
            else
                f_text(r, label, name, val, WT_SETTING_VALUE_MAX - 1, NULL);
        }
    }
    form_end(r, "Save settings");
    out(r, "<div class=\"bar\">");
    button_form(r, "/setup?do=testslip", "Print test slip", NULL, "plain");
    button_form(r, "/setup?do=weblink", "Export WebLink files", NULL, "plain");
    out(r, "</div><p class=\"small muted\">Data folder: %s</p>", E(db.dir));
    {
        const wt_settings *s = &db.settings;
        char pw[256] = "", st[400];
        bool have_pw = wt_ftp_password_load(pw, sizeof pw) && pw[0];
        SecureZeroMemory(pw, sizeof pw);
        wt_weblink_publish_status(st, sizeof st);
        out(r, "<h2 id=\"ftp\">WebLink upload (FTP)</h2><p>Bookr can send the WebLink files to the "
               "shop website itself, to the folder holding the WebLink pages. Your web host gives "
               "the FTP details. Plain FTP: the password is sent unencrypted.</p>");
        if (st[0])
            out(r, "<p class=\"muted\">%s</p>", E(st));
        form_begin(r, "/setup");
        f_text(r, "Server", "ftp_host", s->ftp_host, 120, NULL);
        f_text(r, "Port", "ftp_port", F("%d", s->ftp_port), 5, NULL);
        f_text(r, "User name", "ftp_user", s->ftp_user, 80, NULL);
        f_text(r, have_pw ? "Password (saved on the server PC; blank = keep it)" : "Password",
               "ftp_password", "", 200, "type=\"password\" autocomplete=\"new-password\"");
        if (have_pw)
            f_check(r, "Remove the saved password", "ftp_clear", false);
        f_text(r, "Folder (e.g. /public_html/repairs)", "ftp_folder", s->ftp_folder, 240, NULL);
        out(r, "<br>");
        f_check(r, "Upload automatically after every change", "ftp_auto", s->ftp_auto);
        out(r, "<div><button type=\"submit\" name=\"do\" value=\"ftp\">Save</button> "
               "<button type=\"submit\" name=\"do\" value=\"ftpupload\" class=\"plain\">"
               "Upload now</button></div></form>");
    }
    page_end(r);
    wt_db_close(&db);
}

/* ------------------------------------------------------------- passwords */

void route_passwords(web_req *r)
{
    wt_db db;
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    if (!need_setup(r, &db, WT_AREA_SETUP))
        return;
    if (r->post) {
        const char *what = PV(r, "do", "");
        const char *msg = "Saved.";
        if (strcmp(what, "set") == 0) {
            const char *a = PV(r, "pw1", ""), *b = PV(r, "pw2", "");
            if (strcmp(a, b) != 0) {
                wt_db_close(&db);
                web_error_page(r, 400, "The two passwords are different.");
                return;
            }
            if (wt_password_validate(a) != WT_OK) {
                wt_db_close(&db);
                web_error_page(r, 400, "A password is %d to %d characters.", WT_PASSWORD_MIN,
                               WT_PASSWORD_MAX);
                return;
            }
            wt_db_set_setup_password(&db, a);
            msg = "The setup password is set.";
        } else if (strcmp(what, "clear") == 0) {
            wt_db_set_setup_password(&db, NULL);
            msg = "The setup password is removed: nothing is locked.";
        } else if (strcmp(what, "protect") == 0) {
            unsigned bits = 1u << WT_AREA_SETUP;
            for (int a = 1; a < WT_AREA_COUNT; a++)
                if (PB(r, F("a_%s", wt_area_key((wt_area)a))))
                    bits |= 1u << a;
            db.protect = bits;
            msg = "Saved which areas need the password.";
        }
        bool set_now = strcmp(what, "set") == 0;
        if (db_commit(r, &db)) {
            if (set_now)
                web_log_on(r);
            redirect(r, "/passwords?msg=%s", U(msg));
        }
        return;
    }
    page_begin(r, &db, "Passwords");
    bool has = wt_db_has_setup_password(&db);
    out(r, "<h1>Passwords</h1><p>%s</p>",
        has ? "A setup password is set. It is needed for Setup and for the areas ticked below."
            : "No setup password is set, so nothing is locked.");
    form_begin(r, "/passwords");
    f_hidden(r, "do", "set");
    f_text(r, has ? "New password" : "Password", "pw1", "", WT_PASSWORD_MAX,
           "type=\"password\" autocomplete=\"new-password\"");
    f_text(r, "Type it again", "pw2", "", WT_PASSWORD_MAX,
           "type=\"password\" autocomplete=\"new-password\"");
    form_end(r, has ? "Change password" : "Set password");
    if (has) {
        out(r, "<h2>Areas that need the password</h2>");
        form_begin(r, "/passwords");
        f_hidden(r, "do", "protect");
        for (int a = 1; a < WT_AREA_COUNT; a++)
            f_check(r, wt_area_label((wt_area)a), F("a_%s", wt_area_key((wt_area)a)),
                    (db.protect & (1u << a)) != 0);
        form_end(r, "Save");
        out(r, "<div class=\"bar\">");
        button_form(r, "/passwords?do=clear", "Remove the password",
                    "Remove the setup password? Nothing will be locked.", "danger");
        out(r, "</div>");
    }
    out(r, "<p class=\"small muted\">If the password is forgotten, delete security.tsv from the "
           "data folder.</p>");
    page_end(r);
    wt_db_close(&db);
}

/* ----------------------------------------------------------------- email */

void route_email(web_req *r)
{
    wt_db db;
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    if (!need_setup(r, &db, WT_AREA_SETUP))
        return;
    if (r->post) {
        const char *what = PV(r, "do", "save");
        if (strcmp(what, "test") == 0) {
            char pw[256] = "", err[300] = "";
            wt_smtp_password_load(pw, sizeof pw);
            wt_smtp_account a = {db.settings.smtp_host,
                                 db.settings.smtp_port,
                                 (wt_smtp_security)db.settings.smtp_security,
                                 db.settings.smtp_user,
                                 pw,
                                 db.settings.smtp_from,
                                 db.settings.shop_name};
            const char *to = PV(r, "to", db.settings.smtp_from);
            wt_status st = !db.settings.smtp_host[0] ? WT_ERR_INVALID
                           : !wt_email_valid(to)    ? WT_ERR_INVALID
                                                    : wt_smtp_send(&a, to, "Bookr test message",
                                                                   "This is a test message from "
                                                                   "Bookr. Email is working.",
                                                                   err, sizeof err);
            SecureZeroMemory(pw, sizeof pw);
            const char *msg = st == WT_OK ? F("Sent a test message to %s.", to)
                              : !db.settings.smtp_host[0] ? "Set the mail server first."
                              : err[0] ? F("The test failed: %s", err)
                                       : "Give an email address to send the test to.";
            wt_db_close(&db);
            redirect(r, "/email?msg=%s", U(msg));
            return;
        }
        wt_settings s = db.settings;
        const char *keys[] = {"smtp_host", "smtp_port", "smtp_security", "smtp_user",
                              "smtp_from", "notify_subject", "notify_ready", "notify_update",
                              "notify_country"};
        for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
            const char *v = P(r, keys[i]);
            if (v && wt_settings_set(&s, keys[i], v) != WT_OK) {
                wt_db_close(&db);
                web_error_page(r, 400, "\"%s\" isn't a valid value for %s.", v,
                               keys[i]);
                return;
            }
        }
        db.settings = s;
        const char *pw = PV(r, "smtp_password", "");
        if (pw[0] || PB(r, "clear_password"))
            wt_smtp_password_save(PB(r, "clear_password") ? NULL : pw);
        if (db_commit(r, &db))
            redirect(r, "/email?msg=%s", U("Saved."));
        return;
    }
    char pw[256] = "";
    bool have_pw = wt_smtp_password_load(pw, sizeof pw) && pw[0];
    SecureZeroMemory(pw, sizeof pw);
    const wt_settings *s = &db.settings;
    page_begin(r, &db, "Email and notifications");
    out(r, "<h1>Email and notifications</h1>");
    form_begin(r, "/email");
    f_hidden(r, "do", "save");
    out(r, "<h2>The shop's email account</h2>");
    f_text(r, "Mail server (SMTP)", "smtp_host", s->smtp_host, 80, NULL);
    f_text(r, "Port", "smtp_port", F("%d", s->smtp_port), 5, NULL);
    f_select_begin(r, "Security", "smtp_security");
    f_option(r, "starttls", "STARTTLS (usually port 587)", s->smtp_security == WT_SMTP_STARTTLS);
    f_option(r, "tls", "TLS (usually port 465)", s->smtp_security == WT_SMTP_TLS);
    f_option(r, "none", "None (local server only)", s->smtp_security == WT_SMTP_NONE);
    f_select_end(r);
    out(r, "<br>");
    f_text(r, "User name", "smtp_user", s->smtp_user, 80, NULL);
    f_text(r, have_pw ? "Password (saved on the server PC; blank = keep it)" : "Password",
           "smtp_password", "", 200, "type=\"password\" autocomplete=\"new-password\"");
    if (have_pw)
        f_check(r, "Remove the saved password", "clear_password", false);
    f_text(r, "The shop's address (from)", "smtp_from", s->smtp_from, 80, "type=\"email\"");
    out(r, "<h2>Messages</h2><p class=\"small muted\">You can use {name}, {ticket}, {item}, "
           "{status}, {balance}, {shop} and {shop_phone}.</p>");
    f_text(r, "Email subject", "notify_subject", s->notify_subject, WT_TEMPLATE_MAX - 1, NULL);
    f_area(r, "Ready to collect", "notify_ready", s->notify_ready, WT_TEMPLATE_MAX - 1);
    f_area(r, "Repair update", "notify_update", s->notify_update, WT_TEMPLATE_MAX - 1);
    f_text(r, "WhatsApp country code", "notify_country", s->notify_country, 5, NULL);
    form_end(r, "Save");
    out(r, "<h2>Send a test</h2>");
    form_begin(r, "/email");
    f_hidden(r, "do", "test");
    f_text(r, "Send to", "to", s->smtp_from, 80, "type=\"email\"");
    form_end(r, "Send test");
    page_end(r);
    wt_db_close(&db);
}

/* ---------------------------------------------------------------- backup */

void route_backup(web_req *r)
{
    wt_db db;
    if (!db_read(r, &db))
        return;
    if (r->post) {
        const char *what = PV(r, "do", "");
        char done[600] = "";
        wt_status st;
        if (strcmp(what, "make") == 0) {
            const char *dest = PV(r, "folder", "");
            if (!dest[0]) {
                wt_db_close(&db);
                web_error_page(r, 400, "Give the folder to back up to.");
                return;
            }
            char *dir = _strdup(db.dir);
            wt_db_close(&db);
            st = dir ? wt_backup_make(dir, dest, WT_VERSION, done, sizeof done) : WT_ERR_NOMEM;
            free(dir);
            if (st != WT_OK) {
                web_error_page(r, 400, "The backup failed: %s",
                               st == WT_ERR_INVALID ? "choose a folder outside the data folder."
                                                    : status_text(st));
                return;
            }
            redirect(r, "/backup?msg=%s", U(F("Backed up to %s", done)));
            return;
        }
        if (strcmp(what, "restore") == 0) {
            if (!need_setup(r, &db, WT_AREA_SETUP))
                return;
            const char *from = PV(r, "folder", "");
            wt_backup_info info;
            st = wt_backup_check(from, &info);
            if (st != WT_OK) {
                wt_db_close(&db);
                web_error_page(r, 400, "%s isn't a backup that reads cleanly: %s.", from,
                               status_text(st));
                return;
            }
            if (!PB(r, "confirm")) {
                page_begin(r, &db, "Restore backup");
                out(r, "<h1>Restore this backup?</h1><p>%s<br>Made %s by Bookr %s: %zu tickets, "
                       "%zu customers, %zu stock items.</p><p>The data now in use is kept in the "
                       "data folder's backups folder first, so this can be undone.</p>",
                    E(from), E(info.made[0] ? info.made : "?"),
                    E(info.version[0] ? info.version : "?"), info.tickets, info.customers,
                    info.stock);
                form_begin(r, "/backup");
                f_hidden(r, "do", "restore");
                f_hidden(r, "folder", from);
                f_hidden(r, "confirm", "1");
                form_end(r, "Yes, restore it");
                out(r, "<p><a href=\"/backup\">No, go back</a></p>");
                page_end(r);
                wt_db_close(&db);
                return;
            }
            char *dir = _strdup(db.dir);
            wt_db_close(&db);
            st = dir ? wt_backup_restore(dir, from, WT_VERSION, done, sizeof done) : WT_ERR_NOMEM;
            free(dir);
            if (st != WT_OK) {
                web_error_page(r, 500, "The restore failed: %s.", status_text(st));
                return;
            }
            redirect(r, "/backup?msg=%s",
                     U(F("Restored. The data as it was before is in %s", done)));
            return;
        }
        wt_db_close(&db);
        redirect(r, "/backup");
        return;
    }
    page_begin(r, &db, "Back up and restore");
    out(r, "<h1>Back up and restore</h1><p class=\"small muted\">Folders are on the PC running "
           "bookr-web (%s).</p><h2>Back up</h2>",
        E(db.dir));
    form_begin(r, "/backup");
    f_hidden(r, "do", "make");
    f_text(r, "Back up into this folder (e.g. a flash drive, E:\\)", "folder",
           db.settings.backup_folder, 240, NULL);
    form_end(r, "Back up now");
    out(r, "<h2>Restore a backup</h2>");
    form_begin(r, "/backup");
    f_hidden(r, "do", "restore");
    f_text(r, "The backup folder", "folder", "", 240, NULL);
    form_end(r, "Check and restore");
    page_end(r);
    wt_db_close(&db);
}

/* ---------------------------------------------------------------- import */

void route_import(web_req *r)
{
    wt_db db;
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    if (!need_setup(r, &db, WT_AREA_SETUP))
        return;
    if (r->post) {
        const char *cp = PV(r, "customers", ""), *tp = PV(r, "tickets", "");
        if (!cp[0] && !tp[0]) {
            wt_db_close(&db);
            web_error_page(r, 400, "Give the path of customers.dat, ticket.dat, or both.");
            return;
        }
        if (!PB(r, "confirm")) {
            wt_db_close(&db);
            web_error_page(r, 400, "Tick the box to confirm that the customers and tickets here "
                                   "are replaced.");
            return;
        }
        char kept[600] = "";
        wt_status st = wt_backup_keep(db.dir, "Before import", WT_VERSION, kept, sizeof kept);
        if (st != WT_OK) {
            wt_db_close(&db);
            web_error_page(r, 500, "The safety copy couldn't be made, so nothing was imported: "
                                   "%s.",
                           status_text(st));
            return;
        }
        wt_import_result res;
        memset(&res, 0, sizeof res);
        st = wt_import_old(&db, cp[0] ? cp : NULL, tp[0] ? tp : NULL, &res);
        if (st != WT_OK) {
            wt_db_close(&db);
            web_error_page(r, 400, "Nothing was imported: %s",
                           res.problem[0] ? res.problem : status_text(st));
            return;
        }
        const char *msg = F("Imported %zu customers and %zu tickets (%zu closed). Left out: %zu "
                            "repeated customers, %zu repeated tickets, %zu unreadable records.",
                            res.customers, res.tickets, res.closed, res.skipped_customers,
                            res.skipped_tickets, res.bad_records);
        if (db_commit(r, &db))
            redirect(r, "/import?msg=%s", U(msg));
        return;
    }
    page_begin(r, &db, "Import old WorkTracer data");
    out(r, "<h1>Import old WorkTracer data</h1><p>This <b>replaces every customer and ticket</b> "
           "here (with their quotations, contracts, lay-bys and account payments) by those in "
           "the old files. Stock, suppliers, employees and settings stay. A copy of the data is "
           "kept first, so File &gt; Restore backup can undo it.</p><p class=\"small muted\">The "
           "paths are on the PC running bookr-web.</p>");
    form_begin(r, "/import");
    f_text(r, "customers.dat", "customers", "", 240, NULL);
    f_text(r, "ticket.dat", "tickets", "", 240, NULL);
    out(r, "<br>");
    f_check(r, "Replace the customers and tickets here", "confirm", false);
    form_end(r, "Import");
    page_end(r);
    wt_db_close(&db);
}

/* ----------------------------------------------------------------- reset */

void route_reset(web_req *r)
{
    wt_db db;
    if (!(r->post ? db_write(r, &db) : db_read(r, &db)))
        return;
    if (!need_setup(r, &db, WT_AREA_SETUP))
        return;
    if (r->post) {
        const char *what = PV(r, "what", "");
        bool customers = strcmp(what, "customers") == 0, tickets = customers ||
                                                                  strcmp(what, "tickets") == 0;
        if (!tickets || !PB(r, "confirm")) {
            wt_db_close(&db);
            web_error_page(r, 400, "Choose what to clear, and tick the box to confirm.");
            return;
        }
        char kept[600] = "";
        wt_status st = wt_backup_keep(db.dir, "Before reset", WT_VERSION, kept, sizeof kept);
        if (st == WT_OK)
            st = wt_db_reset(&db, customers, tickets);
        if (st != WT_OK) {
            wt_db_close(&db);
            web_error_page(r, 500, "Nothing was cleared: %s.", status_text(st));
            return;
        }
        if (db_commit(r, &db))
            redirect(r, "/reset?msg=%s",
                     U(F("Cleared all %s. The data as it was is in %s",
                         customers ? "customers and tickets" : "tickets", kept)));
        return;
    }
    page_begin(r, &db, "Reset database");
    out(r, "<h1>Reset database</h1><p>Stock, account holders, suppliers, orders, employees and "
           "settings always stay. A copy of the data is kept first.</p>");
    form_begin(r, "/reset");
    f_select_begin(r, "Clear", "what");
    f_option(r, "tickets",
             F("All tickets (%zu), with their payments, notices, time clock entries and "
               "booked work",
               db.ntickets),
             true);
    f_option(r, "customers",
             F("All customers (%zu) and all tickets, with quotations, contracts and lay-bys",
               db.ncustomers),
             false);
    f_select_end(r);
    out(r, "<br>");
    f_check(r, "Yes, clear them", "confirm", false);
    form_end(r, "Reset");
    page_end(r);
    wt_db_close(&db);
}
