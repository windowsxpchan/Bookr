#include "db.h"
#include "activity.h"
#include "db_priv.h"

#include "smtp.h"
#include "booking.h"
#include "numbering.h"
#include "strutil.h"
#include "tsv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define F_SETTINGS "settings.tsv"
#define F_CUSTOMERS "customers.tsv"
#define F_TICKETS "tickets.tsv"
#define F_CHARGES "charges.tsv"
#define F_STOCK "stock.tsv"
#define F_HOLDERS "holders.tsv"
#define F_PAYMENTS "payments.tsv"
#define F_QUOTES "quotes.tsv"
#define F_QUOTE_CHARGES "quote_charges.tsv"
#define F_SUPPLIERS "suppliers.tsv"
#define F_ORDERS "orders.tsv"
#define F_ORDER_LINES "order_lines.tsv"
#define F_EMPLOYEES "employees.tsv"
#define F_HOLIDAYS "holidays.tsv"
#define F_BREAKS "breaks.tsv"
#define F_SCHEDULE "schedule.tsv"
#define F_CONTRACTS "contracts.tsv"
#define F_CONTRACT_PAYMENTS "contract_payments.tsv"
#define F_TIMECLOCK "timeclock.tsv"
#define F_SECURITY "security.tsv"
#define F_NOTES "notifications.tsv"
#define F_LAYBYS "laybys.tsv"
#define F_LAYBY_PAYMENTS "layby_payments.tsv"
#define FORMAT_VERSION WT_FORMAT_VERSION

/* ---------------------------------------------------------------- settings */

void wt_settings_defaults(wt_settings *s)
{
    memset(s, 0, sizeof *s);
    WT_SET(s->shop_name, "My Workshop");
    s->tax_rate_bp = 0;
    s->labour_rate = 4500;
    WT_SET(s->serial_label, "Serial number");
    WT_SET(s->collect_label, "Collect on");
    WT_SET(s->collected_label, "Collected on");
    s->number_mode = WT_NUMBER_ON_START;
    s->date_order = WT_DATE_DMY;
    s->separate_sale_numbers = false;
    s->markup_bp = 0;
    s->repairs_at_cost = false;
    WT_SET(s->currency, "\xC2\xA3"); /* £ */
    s->receipt_width = 48;
    s->receipt_auto = true;
    s->receipt_copies = 1;
    s->quote_days = 30;
    s->receipt_cut = true;
    WT_SET(s->receipt_footer, "Please keep this slip: you will need it to collect your item.");
    WT_SET(s->notify_subject, "Your repair at {shop}: ticket {ticket}");
    WT_SET(s->notify_ready, "Hello {name}, your {item} (ticket {ticket}) is ready to collect from {shop}. Amount to pay: {balance}. Please bring your booking slip. {shop_phone}");
    WT_SET(s->notify_update, "Hello {name}, an update on your {item} (ticket {ticket}) at {shop}: {status}. {shop_phone}");
    WT_SET(s->notify_country, "44");
    s->smtp_port = 587;
    s->smtp_security = WT_SMTP_STARTTLS;
    s->ftp_port = 21;
    s->lan_port = 8080;
    s->receipt_qr = true; /* prints once a WebLink page is given */
    s->backup_auto = true;
    s->clear_passwords = true;
    s->weblink_protect = true;
    s->day_start = 9 * 60;
    s->day_end = 18 * 60;
    s->slot_minutes = 30;
    WT_SET(s->contract_text, "The discounts apply to repairs booked in while the contract is in force.");
}

static const char *const SETTING_KEYS[] = {
    "shop_name", "tax_rate", "labour_rate", "serial_label",
    "collect_label", "collected_label", "number_mode", "date_order",
    "sale_numbering", "markup", "repairs_at_cost", "currency",
    "shop_address", "shop_phone", "shop_email", "tax_number",
    "receipt_printer", "receipt_width", "receipt_auto", "receipt_copies", "receipt_cut",
    "receipt_footer", "quote_days", "day_start", "day_end", "slot_minutes",
    "contract_text", "report_csv", "backup_prompt", "backup_folder", "notify_subject", "notify_ready", "notify_update", "notify_country", "smtp_host", "smtp_port", "smtp_security", "smtp_user", "smtp_from",
    "ftp_host", "ftp_port", "ftp_user", "ftp_folder", "ftp_auto",
    "lan_on", "lan_port", "lan_hash",
    "receipt_qr", "weblink_url", "receipt_image",
    "checklist", "ftp_tls",
    "backup_auto", "clear_passwords", "weblink_protect",
};

static wt_status set_text(char *dst, size_t sz, const char *v)
{
    return wt_strcpy(dst, sz, v) ? WT_OK : WT_ERR_INVALID;
}

wt_status wt_settings_set(wt_settings *s, const char *key, const char *value)
{
    int64_t v;
    if (strcmp(key, "shop_name") == 0)
        return set_text(s->shop_name, sizeof s->shop_name, value);
    if (strcmp(key, "serial_label") == 0)
        return set_text(s->serial_label, sizeof s->serial_label, value);
    if (strcmp(key, "collect_label") == 0)
        return set_text(s->collect_label, sizeof s->collect_label, value);
    if (strcmp(key, "collected_label") == 0)
        return set_text(s->collected_label, sizeof s->collected_label, value);
    if (strcmp(key, "tax_rate") == 0) {
        if (wt_parse_fixed2(value, &v) != WT_OK || v < 0 || v > 10000)
            return WT_ERR_INVALID;
        s->tax_rate_bp = v;
        return WT_OK;
    }
    if (strcmp(key, "labour_rate") == 0) {
        if (wt_parse_fixed2(value, &v) != WT_OK || v < 0)
            return WT_ERR_INVALID;
        s->labour_rate = v;
        return WT_OK;
    }
    if (strcmp(key, "number_mode") == 0) {
        if (strcmp(value, "on_start") == 0)
            s->number_mode = WT_NUMBER_ON_START;
        else if (strcmp(value, "on_save") == 0)
            s->number_mode = WT_NUMBER_ON_SAVE;
        else
            return WT_ERR_INVALID;
        return WT_OK;
    }
    if (strcmp(key, "date_order") == 0) {
        if (strcmp(value, "dmy") == 0)
            s->date_order = WT_DATE_DMY;
        else if (strcmp(value, "mdy") == 0)
            s->date_order = WT_DATE_MDY;
        else
            return WT_ERR_INVALID;
        return WT_OK;
    }
    if (strcmp(key, "sale_numbering") == 0) {
        if (strcmp(value, "shared") == 0)
            s->separate_sale_numbers = false;
        else if (strcmp(value, "separate") == 0)
            s->separate_sale_numbers = true;
        else
            return WT_ERR_INVALID;
        return WT_OK;
    }
    if (strcmp(key, "markup") == 0) {
        if (wt_parse_fixed2(value, &v) != WT_OK || v < 0 || v > 1000000)
            return WT_ERR_INVALID;
        s->markup_bp = v;
        return WT_OK;
    }
    if (strcmp(key, "repairs_at_cost") == 0) {
        if (strcmp(value, "yes") == 0)
            s->repairs_at_cost = true;
        else if (strcmp(value, "no") == 0)
            s->repairs_at_cost = false;
        else
            return WT_ERR_INVALID;
        return WT_OK;
    }
    if (strcmp(key, "currency") == 0)
        return set_text(s->currency, sizeof s->currency, value); /* 4 bytes */
    if (strcmp(key, "shop_address") == 0)
        return set_text(s->shop_address, sizeof s->shop_address, value);
    if (strcmp(key, "shop_phone") == 0)
        return set_text(s->shop_phone, sizeof s->shop_phone, value);
    if (strcmp(key, "shop_email") == 0)
        return set_text(s->shop_email, sizeof s->shop_email, value);
    if (strcmp(key, "tax_number") == 0)
        return set_text(s->tax_number, sizeof s->tax_number, value);
    if (strcmp(key, "receipt_printer") == 0)
        return set_text(s->receipt_printer, sizeof s->receipt_printer, value);
    if (strcmp(key, "contract_text") == 0)
        return set_text(s->contract_text, sizeof s->contract_text, value);
    if (strcmp(key, "smtp_host") == 0)
        return set_text(s->smtp_host, sizeof s->smtp_host, value);
    if (strcmp(key, "smtp_user") == 0)
        return set_text(s->smtp_user, sizeof s->smtp_user, value);
    if (strcmp(key, "smtp_from") == 0) {
        if (value[0] && !wt_email_valid(value))
            return WT_ERR_INVALID;
        return set_text(s->smtp_from, sizeof s->smtp_from, value);
    }
    if (strcmp(key, "smtp_port") == 0) {
        char *end;
        long port = strtol(value, &end, 10);
        if (!*value || *end || port < 1 || port > 65535)
            return WT_ERR_INVALID;
        s->smtp_port = (int)port;
        return WT_OK;
    }
    if (strcmp(key, "smtp_security") == 0) {
        wt_smtp_security sec;
        if (!wt_smtp_security_parse(value, &sec))
            return WT_ERR_INVALID;
        s->smtp_security = (int)sec;
        return WT_OK;
    }
    if (strcmp(key, "notify_subject") == 0)
        return set_text(s->notify_subject, sizeof s->notify_subject, value);
    if (strcmp(key, "notify_ready") == 0)
        return set_text(s->notify_ready, sizeof s->notify_ready, value);
    if (strcmp(key, "notify_update") == 0)
        return set_text(s->notify_update, sizeof s->notify_update, value);
    if (strcmp(key, "notify_country") == 0) {
        for (const char *p = value; *p; p++)
            if (*p < '0' || *p > '9')
                return WT_ERR_INVALID;
        return set_text(s->notify_country, sizeof s->notify_country, value);
    }
    if (strcmp(key, "ftp_host") == 0)
        return set_text(s->ftp_host, sizeof s->ftp_host, value);
    if (strcmp(key, "ftp_user") == 0)
        return set_text(s->ftp_user, sizeof s->ftp_user, value);
    if (strcmp(key, "ftp_folder") == 0)
        return set_text(s->ftp_folder, sizeof s->ftp_folder, value);
    if (strcmp(key, "ftp_port") == 0) {
        char *end;
        long port = strtol(value, &end, 10);
        if (!*value || *end || port < 1 || port > 65535)
            return WT_ERR_INVALID;
        s->ftp_port = (int)port;
        return WT_OK;
    }
    if (strcmp(key, "lan_on") == 0) {
        if (strcmp(value, "yes") == 0)
            s->lan_on = true;
        else if (strcmp(value, "no") == 0)
            s->lan_on = false;
        else
            return WT_ERR_INVALID;
        return WT_OK;
    }
    if (strcmp(key, "lan_port") == 0) {
        char *end;
        long port = strtol(value, &end, 10);
        if (!*value || *end || port < 1 || port > 65535)
            return WT_ERR_INVALID;
        s->lan_port = (int)port;
        return WT_OK;
    }
    if (strcmp(key, "lan_hash") == 0) {
        if (value[0] && !wt_hash_text_valid(value))
            return WT_ERR_INVALID;
        return set_text(s->lan_hash, sizeof s->lan_hash, value);
    }
    if (strcmp(key, "ftp_auto") == 0) {
        if (strcmp(value, "yes") == 0)
            s->ftp_auto = true;
        else if (strcmp(value, "no") == 0)
            s->ftp_auto = false;
        else
            return WT_ERR_INVALID;
        return WT_OK;
    }
    if (strcmp(key, "backup_folder") == 0)
        return set_text(s->backup_folder, sizeof s->backup_folder, value);
    if (strcmp(key, "backup_prompt") == 0) {
        if (strcmp(value, "yes") == 0)
            s->backup_prompt = true;
        else if (strcmp(value, "no") == 0)
            s->backup_prompt = false;
        else
            return WT_ERR_INVALID;
        return WT_OK;
    }
    if (strcmp(key, "report_csv") == 0) {
        if (strcmp(value, "yes") == 0)
            s->report_csv = true;
        else if (strcmp(value, "no") == 0)
            s->report_csv = false;
        else
            return WT_ERR_INVALID;
        return WT_OK;
    }
    if (strcmp(key, "receipt_footer") == 0)
        return set_text(s->receipt_footer, sizeof s->receipt_footer, value);
    if (strcmp(key, "quote_days") == 0) {
        char *end;
        long n = strtol(value, &end, 10);
        if (!*value || *end || n < 0 || n > 3650)
            return WT_ERR_INVALID;
        s->quote_days = (int)n;
        return WT_OK;
    }
    if (strcmp(key, "day_start") == 0 || strcmp(key, "day_end") == 0) {
        int m;
        if (wt_time_parse(value, &m) != WT_OK || m < 0)
            return WT_ERR_INVALID;
        if (strcmp(key, "day_end") == 0 && m == 0)
            m = WT_DAY_MINUTES; /* "00:00" ends at midnight */
        *(strcmp(key, "day_start") == 0 ? &s->day_start : &s->day_end) = m;
        return WT_OK;
    }
    if (strcmp(key, "slot_minutes") == 0) {
        if (strcmp(value, "15") != 0 && strcmp(value, "30") != 0 && strcmp(value, "60") != 0)
            return WT_ERR_INVALID;
        s->slot_minutes = atoi(value);
        return WT_OK;
    }
    if (strcmp(key, "receipt_width") == 0 || strcmp(key, "receipt_copies") == 0) {
        char *end;
        long n = strtol(value, &end, 10);
        bool width = strcmp(key, "receipt_width") == 0;
        if (!*value || *end || n < (width ? 24 : 1) || n > (width ? 64 : 5))
            return WT_ERR_INVALID;
        *(width ? &s->receipt_width : &s->receipt_copies) = (int)n;
        return WT_OK;
    }
    if (strcmp(key, "weblink_url") == 0) {
        if (*value && strncmp(value, "http://", 7) != 0 && strncmp(value, "https://", 8) != 0)
            return WT_ERR_INVALID;
        for (const char *p = value; *p; p++)
            if ((unsigned char)*p <= 32 || (unsigned char)*p >= 127)
                return WT_ERR_INVALID; /* no spaces or other characters a QR reader would choke on */
        return set_text(s->weblink_url, sizeof s->weblink_url, value);
    }
    if (strcmp(key, "receipt_auto") == 0 || strcmp(key, "receipt_cut") == 0 ||
        strcmp(key, "receipt_qr") == 0 || strcmp(key, "receipt_image") == 0 ||
        strcmp(key, "checklist") == 0 || strcmp(key, "ftp_tls") == 0 ||
        strcmp(key, "backup_auto") == 0 || strcmp(key, "clear_passwords") == 0 ||
        strcmp(key, "weblink_protect") == 0) {
        bool *b = strcmp(key, "receipt_auto") == 0 ? &s->receipt_auto
                  : strcmp(key, "receipt_cut") == 0 ? &s->receipt_cut
                  : strcmp(key, "receipt_qr") == 0 ? &s->receipt_qr
                  : strcmp(key, "checklist") == 0 ? &s->checklist
                  : strcmp(key, "ftp_tls") == 0 ? &s->ftp_tls
                  : strcmp(key, "backup_auto") == 0 ? &s->backup_auto
                  : strcmp(key, "clear_passwords") == 0 ? &s->clear_passwords
                  : strcmp(key, "weblink_protect") == 0 ? &s->weblink_protect : &s->receipt_image;
        if (strcmp(value, "yes") == 0)
            *b = true;
        else if (strcmp(value, "no") == 0)
            *b = false;
        else
            return WT_ERR_INVALID;
        return WT_OK;
    }
    return WT_ERR_NOT_FOUND;
}

bool wt_settings_get(const wt_settings *s, size_t index, const char **key,
                     char value[WT_SETTING_VALUE_MAX])
{
    if (index >= WT_ARRAY_LEN(SETTING_KEYS))
        return false;
    *key = SETTING_KEYS[index];
    char num[24];
    switch (index) {
    case 0: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->shop_name); break;
    case 1: wt_format_fixed2(s->tax_rate_bp, num); wt_strcpy(value, WT_SETTING_VALUE_MAX, num); break;
    case 2: wt_format_fixed2(s->labour_rate, num); wt_strcpy(value, WT_SETTING_VALUE_MAX, num); break;
    case 3: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->serial_label); break;
    case 4: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->collect_label); break;
    case 5: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->collected_label); break;
    case 6: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->number_mode == WT_NUMBER_ON_SAVE ? "on_save" : "on_start"); break;
    case 7: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->date_order == WT_DATE_MDY ? "mdy" : "dmy"); break;
    case 8: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->separate_sale_numbers ? "separate" : "shared"); break;
    case 9: wt_format_fixed2(s->markup_bp, num); wt_strcpy(value, WT_SETTING_VALUE_MAX, num); break;
    case 10: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->repairs_at_cost ? "yes" : "no"); break;
    case 11: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->currency); break;
    case 12: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->shop_address); break;
    case 13: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->shop_phone); break;
    case 14: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->shop_email); break;
    case 15: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->tax_number); break;
    case 16: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->receipt_printer); break;
    case 17: snprintf(value, WT_SETTING_VALUE_MAX, "%d", s->receipt_width); break;
    case 18: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->receipt_auto ? "yes" : "no"); break;
    case 19: snprintf(value, WT_SETTING_VALUE_MAX, "%d", s->receipt_copies); break;
    case 20: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->receipt_cut ? "yes" : "no"); break;
    case 21: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->receipt_footer); break;
    case 22: snprintf(value, WT_SETTING_VALUE_MAX, "%d", s->quote_days); break;
    case 23: wt_time_format(s->day_start, value); break;
    case 24:
        if (s->day_end >= WT_DAY_MINUTES)
            wt_strcpy(value, WT_SETTING_VALUE_MAX, "00:00"); /* midnight; read back as the end */
        else
            wt_time_format(s->day_end, value);
        break;
    case 25: snprintf(value, WT_SETTING_VALUE_MAX, "%d", s->slot_minutes); break;
    case 26: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->contract_text); break;
    case 27: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->report_csv ? "yes" : "no"); break;
    case 28: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->backup_prompt ? "yes" : "no"); break;
    case 29: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->backup_folder); break;
    case 30: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->notify_subject); break;
    case 31: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->notify_ready); break;
    case 32: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->notify_update); break;
    case 33: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->notify_country); break;
    case 34: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->smtp_host); break;
    case 35: snprintf(value, WT_SETTING_VALUE_MAX, "%d", s->smtp_port); break;
    case 36: wt_strcpy(value, WT_SETTING_VALUE_MAX, wt_smtp_security_key((wt_smtp_security)s->smtp_security)); break;
    case 37: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->smtp_user); break;
    case 38: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->smtp_from); break;
    case 39: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->ftp_host); break;
    case 40: snprintf(value, WT_SETTING_VALUE_MAX, "%d", s->ftp_port); break;
    case 41: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->ftp_user); break;
    case 42: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->ftp_folder); break;
    case 43: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->ftp_auto ? "yes" : "no"); break;
    case 44: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->lan_on ? "yes" : "no"); break;
    case 45: snprintf(value, WT_SETTING_VALUE_MAX, "%d", s->lan_port); break;
    case 46: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->lan_hash); break;
    case 47: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->receipt_qr ? "yes" : "no"); break;
    case 48: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->weblink_url); break;
    case 49: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->receipt_image ? "yes" : "no"); break;
    case 50: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->checklist ? "yes" : "no"); break;
    case 51: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->ftp_tls ? "yes" : "no"); break;
    case 52: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->backup_auto ? "yes" : "no"); break;
    case 53: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->clear_passwords ? "yes" : "no"); break;
    case 54: wt_strcpy(value, WT_SETTING_VALUE_MAX, s->weblink_protect ? "yes" : "no"); break;
    default: return false;
    }
    return true;
}

static wt_status settings_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    if (n < 2)
        return WT_ERR_PARSE;
    wt_status st = wt_settings_set(ctx, f[0], f[1]);
    return st == WT_ERR_NOT_FOUND ? WT_OK : (st == WT_OK ? WT_OK : WT_ERR_PARSE);
}

static wt_status save_settings(const char *path, const wt_settings *s)
{
    wt_atomic_file af;
    wt_status st = wt_atomic_open(&af, path);
    if (st != WT_OK)
        return st;
    st = wt_tsv_write_header(af.fp, "bookr-settings", FORMAT_VERSION);
    const char *key;
    char value[WT_SETTING_VALUE_MAX];
    for (size_t i = 0; st == WT_OK && wt_settings_get(s, i, &key, value); i++) {
        const char *row[] = {key, value};
        st = wt_tsv_write_row(af.fp, row, 2);
    }
    if (st != WT_OK) {
        wt_atomic_abort(&af);
        return st;
    }
    return wt_atomic_commit(&af);
}

/* ------------------------------------------------------------ field codecs */

wt_status wtp_parse_i64(const char *s, int64_t *out)
{
    char *end;
    if (!*s)
        return WT_ERR_PARSE;
    long long v = strtoll(s, &end, 10);
    if (*end)
        return WT_ERR_PARSE;
    *out = v;
    return WT_OK;
}

wt_status wtp_parse_u32(const char *s, uint32_t *out)
{
    int64_t v;
    if (wtp_parse_i64(s, &v) != WT_OK || v < 0 || v > (int64_t)UINT32_MAX)
        return WT_ERR_PARSE;
    *out = (uint32_t)v;
    return WT_OK;
}

wt_status wtp_parse_bool(const char *s, bool *out)
{
    if (strcmp(s, "1") == 0 || strcmp(s, "0") == 0) {
        *out = s[0] == '1';
        return WT_OK;
    }
    return WT_ERR_PARSE;
}

static const char *const CHARGE_KINDS[] = {"hourly", "flat", "stock", "percent"};

/* ------------------------------------------------------------------- load */

wt_status wtp_grow(void **arr, size_t *cap, size_t need, size_t elem)
{
    if (need <= *cap)
        return WT_OK;
    size_t cap2 = *cap ? *cap * 2 : 16;
    while (cap2 < need)
        cap2 *= 2;
    void *p = realloc(*arr, cap2 * elem);
    if (!p)
        return WT_ERR_NOMEM;
    *arr = p;
    *cap = cap2;
    return WT_OK;
}

/* Customers and account holders share one row layout. */
wt_status wtp_parse_person(const char *const *f, size_t n, wt_customer *c)
{
    if (n < 10)
        return WT_ERR_PARSE;
    memset(c, 0, sizeof *c);
    if (wtp_parse_u32(f[0], &c->number) != WT_OK || c->number == 0)
        return WT_ERR_PARSE;
    WT_SET(c->name, f[1]);
    WT_SET(c->contact, f[2]);
    WT_SET(c->address1, f[3]);
    WT_SET(c->address2, f[4]);
    WT_SET(c->address3, f[5]);
    WT_SET(c->postcode, f[6]);
    WT_SET(c->phone, f[7]);
    WT_SET(c->mobile, f[8]);
    WT_SET(c->email, f[9]);
    return WT_OK;
}

static wt_status customer_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    wt_customer c;
    if (wtp_parse_person(f, n, &c) != WT_OK)
        return WT_ERR_PARSE;
    if (wt_db_customer(db, c.number))
        return WT_ERR_DUPLICATE;
    wt_status st = wtp_grow((void **)&db->customers, &db->capcustomers, db->ncustomers + 1,
                        sizeof *db->customers);
    if (st == WT_OK)
        db->customers[db->ncustomers++] = c;
    return st;
}

static wt_status holder_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    wt_account_holder h;
    if (wtp_parse_person(f, n, &h) != WT_OK)
        return WT_ERR_PARSE;
    if (wt_db_holder(db, h.number))
        return WT_ERR_DUPLICATE;
    wt_status st = wtp_grow((void **)&db->holders, &db->capholders, db->nholders + 1,
                        sizeof *db->holders);
    if (st == WT_OK)
        db->holders[db->nholders++] = h;
    return st;
}

static wt_status payment_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 9)
        return WT_ERR_PARSE;
    wt_payment p = {0};
    int64_t tm;
    if (wtp_parse_u32(f[0], &p.id) != WT_OK || p.id == 0 || wt_date_parse(f[1], &p.date) != WT_OK ||
        !wt_date_is_set(p.date) || wtp_parse_i64(f[2], &tm) != WT_OK || tm < -1 ||
        tm >= 24 * 60 || (strcmp(f[3], "c") != 0 && strcmp(f[3], "h") != 0) ||
        wtp_parse_u32(f[4], &p.account.number) != WT_OK || !WT_SET(p.ticket, f[5]) ||
        wtp_parse_i64(f[6], &p.amount) != WT_OK || p.amount <= 0 ||
        wtp_parse_bool(f[8], &p.cancelled) != WT_OK)
        return WT_ERR_PARSE;
    p.time = (int)tm;
    p.account.kind = f[3][0] == 'h' ? WT_ACCOUNT_HOLDER : WT_ACCOUNT_CUSTOMER;
    WT_SET(p.method, f[7]);
    if (wt_db_payment(db, p.id))
        return WT_ERR_DUPLICATE;
    wt_status st = wtp_grow((void **)&db->payments, &db->cappayments, db->npayments + 1,
                        sizeof *db->payments);
    if (st == WT_OK)
        db->payments[db->npayments++] = p;
    return st;
}

/* The ticket columns, shared by tickets.tsv and quotes.tsv. */
static wt_status parse_ticket_fields(const char *const *f, size_t n, wt_ticket *out)
{
    if (n < 19)
        return WT_ERR_PARSE;
    wt_ticket t;
    wt_ticket_init(&t);
    int64_t tm;
    if (!WT_SET(t.number, f[0]) || wtp_parse_u32(f[1], &t.customer_no) != WT_OK ||
        wt_date_parse(f[2], &t.received) != WT_OK)
        return WT_ERR_PARSE;
    WT_SET(t.manufacturer, f[3]);
    WT_SET(t.model, f[4]);
    WT_SET(t.serial, f[5]);
    WT_SET(t.description, f[6]);
    WT_SET(t.work_required, f[7]);
    WT_SET(t.notes, f[8]);
    WT_SET(t.status, f[9]);
    WT_SET(t.deposit_method, f[15]);
    WT_SET(t.payment_method, f[17]);
    if (wtp_parse_bool(f[10], &t.priority) != WT_OK ||
        wt_date_parse(f[11], &t.collect_date) != WT_OK ||
        wtp_parse_i64(f[12], &tm) != WT_OK || tm < -1 || tm >= 24 * 60 ||
        wtp_parse_bool(f[13], &t.collected) != WT_OK ||
        wtp_parse_i64(f[14], &t.deposit) != WT_OK ||
        wtp_parse_bool(f[16], &t.closed) != WT_OK ||
        wtp_parse_i64(f[18], &t.discount) != WT_OK)
        return WT_ERR_PARSE;
    t.collect_time = (int)tm;
    /* column added in stage 2; older files have 19 columns */
    if (n > 19 && wtp_parse_bool(f[19], &t.sale) != WT_OK)
        return WT_ERR_PARSE;
    /* columns added in stage 4 */
    if (n > 20 && wtp_parse_u32(f[20], &t.account_holder) != WT_OK)
        return WT_ERR_PARSE;
    if (n > 21 && wt_date_parse(f[21], &t.closed_on) != WT_OK)
        return WT_ERR_PARSE;
    if (n > 22 && wtp_parse_bool(f[22], &t.completed) != WT_OK)
        return WT_ERR_PARSE;
    if (wt_status_stopped(t.status)) /* also when set by 0.23 to 0.24.0 */
        t.completed = true;
    if (t.closed && !wt_date_is_set(t.closed_on)) /* closed before stage 4 */
        t.closed_on = wt_date_is_set(t.collect_date) ? t.collect_date : t.received;
    *out = t;
    return WT_OK;
}

/* The booking-in checklist and approval columns, from f[26] on; files from
 * before them have none. */
static wt_status parse_booking(const char *const *f, size_t n, wt_ticket *t)
{
    if (n <= 26)
        return WT_OK;
    int64_t state, tm;
    if (n < 34 || !WT_SET(t->checklist, f[26]) || !wt_check_valid(t->checklist) ||
        !WT_SET(t->condition, f[27]) || wtp_parse_i64(f[28], &state) != WT_OK || state < 0 ||
        state > WT_APPROVAL_DECLINED || wtp_parse_i64(f[29], &t->approval_amount) != WT_OK ||
        !WT_SET(t->approval_by, f[30]) || !WT_SET(t->approval_method, f[31]) ||
        wt_date_parse(f[32], &t->approval_date) != WT_OK || wtp_parse_i64(f[33], &tm) != WT_OK ||
        tm < -1 || tm >= 24 * 60)
        return WT_ERR_PARSE;
    t->approval = (wt_approval)state;
    t->approval_time = (int)tm;
    return WT_OK;
}

static wt_status ticket_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    wt_ticket t;
    if (parse_ticket_fields(f, n, &t) != WT_OK)
        return WT_ERR_PARSE;
    if (n > 23 && (wtp_parse_i64(f[23], &t.estimate) != WT_OK || t.estimate < 0)) {
        wt_ticket_free(&t);
        return WT_ERR_PARSE;
    }
    int64_t tm = -1;
    if (n > 24 && f[24][0] && (wtp_parse_i64(f[24], &tm) != WT_OK || tm < -1 || tm >= 24 * 60)) {
        wt_ticket_free(&t);
        return WT_ERR_PARSE;
    }
    t.received_time = (int)tm;
    if (n > 25 && !WT_SET(t.device_password, f[25])) {
        wt_ticket_free(&t);
        return WT_ERR_PARSE;
    }
    if (parse_booking(f, n, &t) != WT_OK || wt_ticket_validate(&t) != WT_OK)
        return WT_ERR_PARSE;
    if (wt_db_ticket(db, t.number))
        return WT_ERR_DUPLICATE;
    wt_status st = wtp_grow((void **)&db->tickets, &db->captickets, db->ntickets + 1,
                        sizeof *db->tickets);
    if (st == WT_OK)
        db->tickets[db->ntickets++] = t;
    return st;
}

/* quotes.tsv: the 23 ticket columns, then valid_until, ticket_no, declined. */
static wt_status quote_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 26)
        return WT_ERR_PARSE;
    wt_quote q;
    wt_quote_init(&q);
    if (parse_ticket_fields(f, n, &q.t) != WT_OK || wt_date_parse(f[23], &q.valid_until) != WT_OK ||
        !WT_SET(q.ticket_no, f[24]) || wtp_parse_bool(f[25], &q.declined) != WT_OK ||
        wt_quote_validate(&q) != WT_OK)
        return WT_ERR_PARSE;
    if (wt_db_quote(db, q.t.number))
        return WT_ERR_DUPLICATE;
    wt_status st = wtp_grow((void **)&db->quotes, &db->capquotes, db->nquotes + 1,
                        sizeof *db->quotes);
    if (st == WT_OK)
        db->quotes[db->nquotes++] = q;
    return st;
}

static wt_status parse_charge(const char *const *f, size_t n, wt_charge *out);

static wt_status charge_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 10)
        return WT_ERR_PARSE;
    wt_ticket *t = wt_db_ticket(db, f[0]);
    if (!t)
        return WT_ERR_PARSE; /* charge for a ticket that does not exist */
    wt_charge c;
    if (parse_charge(f, n, &c) != WT_OK)
        return WT_ERR_PARSE;
    wt_status st = wt_ticket_add_charge(t, &c);
    return st == WT_ERR_INVALID ? WT_ERR_PARSE : st;
}

static wt_status quote_charge_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 10)
        return WT_ERR_PARSE;
    wt_quote *q = wt_db_quote(db, f[0]);
    wt_charge c;
    if (!q || parse_charge(f, n, &c) != WT_OK || c.inventory)
        return WT_ERR_PARSE;
    wt_status st = wt_ticket_add_charge(&q->t, &c);
    return st == WT_ERR_INVALID ? WT_ERR_PARSE : st;
}

/* The charge columns after the ticket number (charges.tsv, quote_charges.tsv). */
static wt_status parse_charge(const char *const *f, size_t n, wt_charge *out)
{
    wt_charge c = {0};
    size_t k = 0;
    while (k < WT_ARRAY_LEN(CHARGE_KINDS) && strcmp(f[1], CHARGE_KINDS[k]) != 0)
        k++;
    if (k == WT_ARRAY_LEN(CHARGE_KINDS))
        return WT_ERR_PARSE;
    c.kind = (wt_charge_kind)k;
    WT_SET(c.description, f[2]);
    WT_SET(c.stock_no, f[3]);
    WT_SET(c.employee, f[4]);
    if (wtp_parse_i64(f[5], &c.quantity) != WT_OK || wtp_parse_i64(f[6], &c.unit) != WT_OK ||
        wtp_parse_i64(f[7], &c.discount_bp) != WT_OK || wtp_parse_bool(f[8], &c.taxable) != WT_OK ||
        wtp_parse_bool(f[9], &c.percent_incl_stock) != WT_OK)
        return WT_ERR_PARSE;
    if (n > 10 && wtp_parse_bool(f[10], &c.inventory) != WT_OK) /* stage 2 column */
        return WT_ERR_PARSE;
    *out = c;
    return WT_OK;
}

static wt_status parse_price(const char *s, wt_cents *out)
{
    if (!*s) {
        *out = WT_PRICE_FLEXIBLE;
        return WT_OK;
    }
    return wtp_parse_i64(s, out);
}

static wt_status stock_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    (void)line;
    wt_db *db = ctx;
    if (n < 10)
        return WT_ERR_PARSE;
    wt_stock_item s;
    wt_stock_init(&s);
    if (!WT_SET(s.number, f[0]))
        return WT_ERR_PARSE;
    WT_SET(s.description, f[1]);
    WT_SET(s.unit, f[2]);
    WT_SET(s.category, f[3]);
    if (wtp_parse_i64(f[4], &s.cost) != WT_OK || parse_price(f[5], &s.price) != WT_OK ||
        wtp_parse_i64(f[6], &s.quantity) != WT_OK || wtp_parse_i64(f[7], &s.reorder_level) != WT_OK ||
        wtp_parse_bool(f[8], &s.taxable) != WT_OK || wtp_parse_bool(f[9], &s.web) != WT_OK ||
        (n > 10 && wtp_parse_i64(f[10], &s.order_qty) != WT_OK) ||
        wt_stock_validate(&s) != WT_OK)
        return WT_ERR_PARSE;
    if (wt_db_stock(db, s.number))
        return WT_ERR_DUPLICATE;
    wt_status st = wtp_grow((void **)&db->stock, &db->capstock, db->nstock + 1, sizeof *db->stock);
    if (st == WT_OK)
        db->stock[db->nstock++] = s;
    return st;
}

wt_status wt_db_init_dir(const char *dir)
{
    wt_status st = wt_mkdir(dir);
    if (st != WT_OK)
        return st;
    char *path = wt_path_join(dir, F_SETTINGS);
    if (!path)
        return WT_ERR_NOMEM;
    if (!wt_file_exists(path)) {
        wt_settings s;
        wt_settings_defaults(&s);
        st = save_settings(path, &s);
    }
    free(path);
    return st;
}

/* Wraps a row callback to remember the last line seen, for error reports. */
typedef struct {
    wt_tsv_row_fn fn;
    void *ctx;
    size_t *line;
} tracking_ctx;

static wt_status tracking_row(const char *const *f, size_t n, size_t line, void *ctx)
{
    tracking_ctx *tc = ctx;
    *tc->line = line;
    return tc->fn(f, n, line, tc->ctx);
}

wt_status wt_db_open(wt_db *db, const char *dir, bool for_write, wt_db_error *err)
{
    memset(db, 0, sizeof *db);
    wt_settings_defaults(&db->settings);
    /* data from before 0.27 doesn't say: its website may still have pages that
     * can't read the protected files */
    db->settings.weblink_protect = false;
    if (err)
        *err = (wt_db_error){NULL, 0};

    size_t dl = strlen(dir);
    db->dir = malloc(dl + 1);
    if (!db->dir)
        return WT_ERR_NOMEM;
    memcpy(db->dir, dir, dl + 1);

    wt_status st = WT_OK;
    if (for_write) {
        char *lock_base = wt_path_join(dir, "data");
        if (!lock_base) {
            wt_db_close(db);
            return WT_ERR_NOMEM;
        }
        st = wt_lock_acquire(&db->lock, lock_base, 5000);
        free(lock_base);
        if (st != WT_OK) {
            wt_db_close(db);
            return st;
        }
    }

    const struct {
        const char *name;
        wt_tsv_row_fn fn;
        void *ctx;
    } files[] = {
        {F_SETTINGS, settings_row, &db->settings},
        {F_CUSTOMERS, customer_row, db},
        {F_TICKETS, ticket_row, db},
        {F_CHARGES, charge_row, db}, /* after tickets: charges attach to them */
        {F_STOCK, stock_row, db},
        {F_HOLDERS, holder_row, db},
        {F_PAYMENTS, payment_row, db},
        {F_QUOTES, quote_row, db},
        {F_QUOTE_CHARGES, quote_charge_row, db}, /* after quotes */
        {F_SUPPLIERS, wtp_supplier_row, db},
        {F_ORDERS, wtp_order_row, db},
        {F_ORDER_LINES, wtp_order_line_row, db}, /* after orders */
        {F_EMPLOYEES, wtp_employee_row, db},
        {F_HOLIDAYS, wtp_holiday_row, db},
        {F_BREAKS, wtp_break_row, db},
        {F_SCHEDULE, wtp_period_row, db},
        {F_CONTRACTS, wtp_contract_row, db},
        {F_CONTRACT_PAYMENTS, wtp_contract_payment_row, db}, /* after contracts */
        {F_TIMECLOCK, wtp_clock_row, db},
        {F_SECURITY, wtp_security_row, db},
        {F_NOTES, wtp_note_row, db},
        {F_LAYBYS, wtp_layby_row, db},
        {F_LAYBY_PAYMENTS, wtp_layby_payment_row, db}, /* after lay-bys */
    };
    for (size_t i = 0; i < WT_ARRAY_LEN(files) && st == WT_OK; i++) {
        char *path = wt_path_join(dir, files[i].name);
        if (!path) {
            st = WT_ERR_NOMEM;
            break;
        }
        size_t last_line = 0;
        tracking_ctx tc = {files[i].fn, files[i].ctx, &last_line};
        st = wt_tsv_read(path, tracking_row, &tc);
        free(path);
        if (st != WT_OK && err)
            *err = (wt_db_error){files[i].name, last_line};
    }
    if (st == WT_OK && for_write) {
        wt_computer_name(db->actor, sizeof db->actor);
        st = wtp_activity_snapshot(db);
    }
    if (st != WT_OK)
        wt_db_close(db);
    return st;
}

void wt_db_close(wt_db *db)
{
    wt_lock_release(&db->lock);
    wtp_activity_free(db);
    for (size_t i = 0; i < db->ntickets; i++)
        wt_ticket_free(&db->tickets[i]);
    free(db->tickets);
    for (size_t i = 0; i < db->nquotes; i++)
        wt_quote_free(&db->quotes[i]);
    free(db->quotes);
    free(db->customers);
    free(db->stock);
    free(db->holders);
    free(db->payments);
    for (size_t i = 0; i < db->norders; i++)
        wt_order_free(&db->orders[i]);
    free(db->orders);
    free(db->suppliers);
    free(db->employees);
    free(db->holidays);
    free(db->breaks);
    free(db->periods);
    free(db->contracts);
    free(db->contract_payments);
    free(db->clocks);
    free(db->notes);
    free(db->laybys);
    free(db->layby_payments);
    free(db->dir);
    memset(db, 0, sizeof *db);
}

/* ------------------------------------------------------------------- save */

wt_status wtp_save_people(FILE *fp, const char *name, const wt_customer *list, size_t n)
{
    wt_status st = wt_tsv_write_header(fp, name, FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < n; i++) {
        const wt_customer *c = &list[i];
        char num[16];
        snprintf(num, sizeof num, "%u", (unsigned)c->number);
        const char *row[] = {num, c->name, c->contact, c->address1, c->address2,
                             c->address3, c->postcode, c->phone, c->mobile, c->email};
        st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
    }
    return st;
}

static wt_status save_customers(FILE *fp, const wt_db *db)
{
    return wtp_save_people(fp, "bookr-customers", db->customers, db->ncustomers);
}

static wt_status save_holders(FILE *fp, const wt_db *db)
{
    return wtp_save_people(fp, "bookr-holders", db->holders, db->nholders);
}

static wt_status save_payments(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-payments", FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->npayments; i++) {
        const wt_payment *p = &db->payments[i];
        char id[16], date[11], tm[8], acct[16], amount[24];
        snprintf(id, sizeof id, "%u", (unsigned)p->id);
        wt_date_format(p->date, date);
        snprintf(tm, sizeof tm, "%d", p->time);
        snprintf(acct, sizeof acct, "%u", (unsigned)p->account.number);
        snprintf(amount, sizeof amount, "%lld", (long long)p->amount);
        const char *row[] = {id, date, tm, p->account.kind == WT_ACCOUNT_HOLDER ? "h" : "c",
                             acct, p->ticket, amount, p->method, p->cancelled ? "1" : "0"};
        st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
    }
    return st;
}

/* One tickets.tsv row; quotes.tsv adds its own columns after these. */
static wt_status write_ticket_row(FILE *fp, const wt_ticket *t, const char *const *extra,
                                  size_t nextra)
{
    {
        char cust[16], recv[11], cdate[11], ctime[8], dep[24], disc[24], holder[16], closed[11];
        snprintf(holder, sizeof holder, "%u", (unsigned)t->account_holder);
        wt_date_format(t->closed_on, closed);
        snprintf(cust, sizeof cust, "%u", (unsigned)t->customer_no);
        wt_date_format(t->received, recv);
        wt_date_format(t->collect_date, cdate);
        snprintf(ctime, sizeof ctime, "%d", t->collect_time);
        snprintf(dep, sizeof dep, "%lld", (long long)t->deposit);
        snprintf(disc, sizeof disc, "%lld", (long long)t->discount);
        const char *row[] = {
            t->number, cust, recv, t->manufacturer, t->model, t->serial,
            t->description, t->work_required, t->notes, t->status,
            t->priority ? "1" : "0", cdate, ctime, t->collected ? "1" : "0",
            dep, t->deposit_method, t->closed ? "1" : "0", t->payment_method, disc,
            t->sale ? "1" : "0", holder, closed, t->completed ? "1" : "0",
        };
        const char *all[WT_ARRAY_LEN(row) + 12];
        size_t n = 0;
        for (size_t k = 0; k < WT_ARRAY_LEN(row); k++)
            all[n++] = row[k];
        for (size_t k = 0; k < nextra && n < WT_ARRAY_LEN(all); k++)
            all[n++] = extra[k];
        return wt_tsv_write_row(fp, all, n);
    }
}

static wt_status save_tickets(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-tickets", FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->ntickets; i++)
    {
        const wt_ticket *t = &db->tickets[i];
        char est[24], tm[8], state[8], price[24], adate[11], atime[8];
        snprintf(est, sizeof est, "%lld", (long long)t->estimate);
        snprintf(tm, sizeof tm, "%d", t->received_time);
        snprintf(state, sizeof state, "%d", (int)t->approval);
        snprintf(price, sizeof price, "%lld", (long long)t->approval_amount);
        wt_date_format(t->approval_date, adate);
        snprintf(atime, sizeof atime, "%d", t->approval_time);
        const char *extra[] = {est, tm, t->device_password, /* added in 0.15 */
                               t->checklist, t->condition, state, price, t->approval_by,
                               t->approval_method, adate, atime}; /* after 0.22 */
        st = write_ticket_row(fp, t, extra, WT_ARRAY_LEN(extra));
    }
    return st;
}

static wt_status save_quotes(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-quotes", FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->nquotes; i++) {
        const wt_quote *q = &db->quotes[i];
        char valid[11];
        wt_date_format(q->valid_until, valid);
        const char *extra[] = {valid, q->ticket_no, q->declined ? "1" : "0"};
        st = write_ticket_row(fp, &q->t, extra, WT_ARRAY_LEN(extra));
    }
    return st;
}

static wt_status write_charge_rows(FILE *fp, const wt_ticket *t)
{
    wt_status st = WT_OK;
    {
        for (size_t j = 0; st == WT_OK && j < t->ncharges; j++) {
            const wt_charge *c = &t->charges[j];
            char qty[24], unit[24], disc[24];
            snprintf(qty, sizeof qty, "%lld", (long long)c->quantity);
            snprintf(unit, sizeof unit, "%lld", (long long)c->unit);
            snprintf(disc, sizeof disc, "%lld", (long long)c->discount_bp);
            const char *row[] = {
                t->number, CHARGE_KINDS[c->kind], c->description, c->stock_no,
                c->employee, qty, unit, disc, c->taxable ? "1" : "0",
                c->percent_incl_stock ? "1" : "0", c->inventory ? "1" : "0",
            };
            st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
        }
    }
    return st;
}

static wt_status save_charges(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-charges", FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->ntickets; i++)
        st = write_charge_rows(fp, &db->tickets[i]);
    return st;
}

static wt_status save_quote_charges(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-quote-charges", FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->nquotes; i++)
        st = write_charge_rows(fp, &db->quotes[i].t);
    return st;
}

static wt_status save_stock(FILE *fp, const wt_db *db)
{
    wt_status st = wt_tsv_write_header(fp, "bookr-stock", FORMAT_VERSION);
    for (size_t i = 0; st == WT_OK && i < db->nstock; i++) {
        const wt_stock_item *s = &db->stock[i];
        char cost[24], price[24] = "", qty[24], reorder[24], oq[24];
        snprintf(cost, sizeof cost, "%lld", (long long)s->cost);
        if (s->price != WT_PRICE_FLEXIBLE)
            snprintf(price, sizeof price, "%lld", (long long)s->price);
        snprintf(qty, sizeof qty, "%lld", (long long)s->quantity);
        snprintf(reorder, sizeof reorder, "%lld", (long long)s->reorder_level);
        snprintf(oq, sizeof oq, "%lld", (long long)s->order_qty);
        const char *row[] = {s->number, s->description, s->unit, s->category, cost, price,
                             qty, reorder, s->taxable ? "1" : "0", s->web ? "1" : "0", oq};
        st = wt_tsv_write_row(fp, row, WT_ARRAY_LEN(row));
    }
    return st;
}

wt_status wtp_save_file(const wt_db *db, const char *name,
                           wt_status (*writer)(FILE *, const wt_db *))
{
    char *path = wt_path_join(db->dir, name);
    if (!path)
        return WT_ERR_NOMEM;
    wt_atomic_file af;
    wt_status st = wt_atomic_open(&af, path);
    free(path);
    if (st != WT_OK)
        return st;
    if ((st = writer(af.fp, db)) != WT_OK) {
        wt_atomic_abort(&af);
        return st;
    }
    return wt_atomic_commit(&af);
}

wt_status wt_db_save(wt_db *db)
{
    if (!db->lock.lock_path)
        return WT_ERR_CONFLICT; /* opened read-only */
    if (db->settings.clear_passwords) { /* no longer needed once it is back with its owner */
        for (size_t i = 0; i < db->ntickets; i++)
            if (db->tickets[i].collected)
                memset(db->tickets[i].device_password, 0, sizeof db->tickets[i].device_password);
    }
    char *path = wt_path_join(db->dir, F_SETTINGS);
    if (!path)
        return WT_ERR_NOMEM;
    wt_status st = save_settings(path, &db->settings);
    free(path);
    if (st == WT_OK)
        st = wtp_save_file(db, F_CUSTOMERS, save_customers);
    if (st == WT_OK)
        st = wtp_save_file(db, F_TICKETS, save_tickets);
    if (st == WT_OK)
        st = wtp_save_file(db, F_CHARGES, save_charges);
    if (st == WT_OK)
        st = wtp_save_file(db, F_STOCK, save_stock);
    if (st == WT_OK)
        st = wtp_save_file(db, F_HOLDERS, save_holders);
    if (st == WT_OK)
        st = wtp_save_file(db, F_PAYMENTS, save_payments);
    if (st == WT_OK)
        st = wtp_save_file(db, F_QUOTES, save_quotes);
    if (st == WT_OK)
        st = wtp_save_file(db, F_QUOTE_CHARGES, save_quote_charges);
    if (st == WT_OK)
        st = wtp_save_file(db, F_SUPPLIERS, wtp_save_suppliers);
    if (st == WT_OK)
        st = wtp_save_file(db, F_ORDERS, wtp_save_orders);
    if (st == WT_OK)
        st = wtp_save_file(db, F_ORDER_LINES, wtp_save_order_lines);
    if (st == WT_OK)
        st = wtp_save_file(db, F_EMPLOYEES, wtp_save_employees);
    if (st == WT_OK)
        st = wtp_save_file(db, F_HOLIDAYS, wtp_save_holidays);
    if (st == WT_OK)
        st = wtp_save_file(db, F_BREAKS, wtp_save_breaks);
    if (st == WT_OK)
        st = wtp_save_file(db, F_SCHEDULE, wtp_save_periods);
    if (st == WT_OK)
        st = wtp_save_file(db, F_CONTRACTS, wtp_save_contracts);
    if (st == WT_OK)
        st = wtp_save_file(db, F_CONTRACT_PAYMENTS, wtp_save_contract_payments);
    if (st == WT_OK)
        st = wtp_save_file(db, F_TIMECLOCK, wtp_save_clocks);
    if (st == WT_OK)
        st = wtp_save_file(db, F_SECURITY, wtp_save_security);
    if (st == WT_OK)
        st = wtp_save_file(db, F_NOTES, wtp_save_notes);
    if (st == WT_OK)
        st = wtp_save_file(db, F_LAYBYS, wtp_save_laybys);
    if (st == WT_OK)
        st = wtp_save_file(db, F_LAYBY_PAYMENTS, wtp_save_layby_payments);
    if (st == WT_OK)
        (void)wtp_activity_record(db); /* a log that can't be written never stops a save */
    return st;
}

/* ----------------------------------------------------------- operations */

static const wt_customer *find_customer(const wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->ncustomers; i++) {
        if (db->customers[i].number == number)
            return &db->customers[i];
    }
    return NULL;
}

wt_customer *wt_db_customer(wt_db *db, uint32_t number)
{
    return (wt_customer *)find_customer(db, number);
}

wt_ticket *wt_db_ticket(wt_db *db, const char *number)
{
    char norm[WT_TICKET_NO_LEN + 1];
    if (wt_ticket_normalize_no(number, norm) != WT_OK)
        return NULL;
    for (size_t i = 0; i < db->ntickets; i++) {
        if (strcmp(db->tickets[i].number, norm) == 0)
            return &db->tickets[i];
    }
    return NULL;
}

bool wt_db_customer_has_open_tickets(const wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->ntickets; i++) {
        if (db->tickets[i].customer_no == number && !db->tickets[i].closed)
            return true;
    }
    return false;
}

static bool customer_has_tickets(const wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->ntickets; i++) {
        if (db->tickets[i].customer_no == number)
            return true;
    }
    return false;
}

wt_status wt_db_add_customer(wt_db *db, wt_customer *c)
{
    wt_status st;
    if (c->number == 0) {
        do {
            if ((st = wt_next_customer_no(db->dir, &c->number)) != WT_OK)
                return st;
        } while (wt_db_customer(db, c->number));
    } else if (wt_db_customer(db, c->number)) {
        return WT_ERR_DUPLICATE;
    }
    if ((st = wt_customer_validate(c)) != WT_OK)
        return st;
    if ((st = wtp_grow((void **)&db->customers, &db->capcustomers, db->ncustomers + 1,
                   sizeof *db->customers)) != WT_OK)
        return st;
    db->customers[db->ncustomers++] = *c;
    return wt_counter_bump(db->dir, 0, c->number);
}

wt_status wt_db_update_customer(wt_db *db, const wt_customer *c)
{
    wt_customer *existing = wt_db_customer(db, c->number);
    if (!existing)
        return WT_ERR_NOT_FOUND;
    wt_status st = wt_customer_validate(c);
    if (st == WT_OK)
        *existing = *c;
    return st;
}

wt_status wt_db_remove_customer(wt_db *db, uint32_t number)
{
    wt_customer *c = wt_db_customer(db, number);
    if (!c)
        return WT_ERR_NOT_FOUND;
    if (wt_db_customer_has_quotes(db, number) || wt_db_customer_has_contracts(db, number) ||
        wt_db_customer_has_laybys(db, number) ||
        wt_db_customer_has_open_tickets(db, number) ||
        wt_db_account_balance(db, (wt_account){WT_ACCOUNT_CUSTOMER, number}) != 0)
        return WT_ERR_CONFLICT;
    size_t idx = (size_t)(c - db->customers);
    memmove(c, c + 1, (db->ncustomers - idx - 1) * sizeof *c);
    db->ncustomers--;
    return WT_OK;
}

size_t wt_db_remove_customers_without_tickets(wt_db *db)
{
    size_t kept = 0, removed = 0;
    for (size_t i = 0; i < db->ncustomers; i++) {
        if (customer_has_tickets(db, db->customers[i].number) ||
            wt_db_customer_has_quotes(db, db->customers[i].number) ||
            wt_db_customer_has_contracts(db, db->customers[i].number) ||
            wt_db_customer_has_laybys(db, db->customers[i].number))
            db->customers[kept++] = db->customers[i];
        else
            removed++;
    }
    db->ncustomers = kept;
    return removed;
}

wt_status wt_db_add_ticket(wt_db *db, wt_ticket *t)
{
    wt_status st;
    if (t->received_time < 0 && wt_date_compare(t->received, wt_date_today()) == 0)
        t->received_time = wt_time_now(); /* booked in now */
    if (!t->sale && !t->closed && !t->completed && t->status[0] == '\0')
        WT_SET(t->status, "In progress"); /* a new repair starts in progress */
    bool walk_in = t->sale && t->customer_no == WT_WALK_IN;
    if (!walk_in && !wt_db_customer(db, t->customer_no))
        return WT_ERR_NOT_FOUND;
    if (t->number[0] == '\0') {
        bool m_number = t->sale && db->settings.separate_sale_numbers;
        do {
            st = m_number ? wt_next_sale_no(db->dir, t->number)
                          : wt_next_ticket_no(db->dir, t->number);
            if (st != WT_OK)
                return st;
        } while (wt_db_ticket(db, t->number));
    } else {
        char norm[WT_TICKET_NO_LEN + 1];
        if (wt_ticket_normalize_no(t->number, norm) != WT_OK)
            return WT_ERR_INVALID;
        memcpy(t->number, norm, sizeof norm);
        if (wt_db_ticket(db, t->number))
            return WT_ERR_DUPLICATE;
    }
    if ((st = wt_ticket_validate(t)) != WT_OK)
        return st;
    if (t->closed) { /* e.g. a counter sale, closed as it is made */
        bool account = wt_is_account_method(t->payment_method);
        if (account)
            WT_SET(t->payment_method, WT_POST_TO_ACCOUNT);
        else
            t->account_holder = 0;
        if (account && !t->account_holder && walk_in)
            return WT_ERR_INVALID; /* nobody to send the bill to */
        if (t->account_holder && !wt_db_holder(db, t->account_holder))
            return WT_ERR_NOT_FOUND;
        if (!wt_date_is_set(t->closed_on))
            t->closed_on = wt_date_today();
    }
    if ((st = wtp_grow((void **)&db->tickets, &db->captickets, db->ntickets + 1,
                   sizeof *db->tickets)) != WT_OK)
        return st;
    db->tickets[db->ntickets++] = *t; /* takes ownership of t->charges */
    t->charges = NULL;
    t->ncharges = t->capcharges = 0;

    if (wt_all_digits(db->tickets[db->ntickets - 1].number)) {
        uint32_t n = (uint32_t)strtoul(db->tickets[db->ntickets - 1].number, NULL, 10);
        return wt_counter_bump(db->dir, n, 0);
    }
    return WT_OK;
}

size_t wt_db_find_customers(const wt_db *db, const char *query, wt_customer_fn fn, void *ctx)
{
    size_t hits = 0;
    for (size_t i = 0; i < db->ncustomers; i++) {
        if (wt_customer_matches(&db->customers[i], query)) {
            hits++;
            if (fn)
                fn(&db->customers[i], ctx);
        }
    }
    return hits;
}

size_t wt_db_find_tickets(const wt_db *db, const char *query, wt_ticket_fn fn, void *ctx)
{
    size_t hits = 0;
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        bool match = wt_ticket_matches(t, query);
        if (!match) {
            const wt_customer *c = find_customer(db, t->customer_no);
            match = c && wt_icontains(c->name, query);
        }
        if (match) {
            hits++;
            if (fn)
                fn(t, ctx);
        }
    }
    return hits;
}

/* ------------------------------------------------------------------ stock */

wt_stock_item *wt_db_stock(wt_db *db, const char *number)
{
    for (size_t i = 0; i < db->nstock; i++) {
        if (strcmp(db->stock[i].number, number) == 0)
            return &db->stock[i];
    }
    return NULL;
}

wt_status wt_db_add_stock(wt_db *db, wt_stock_item *s)
{
    wt_status st;
    if (s->number[0] == '\0') {
        do {
            if ((st = wt_next_stock_no(db->dir, s->number)) != WT_OK)
                return st;
        } while (wt_db_stock(db, s->number));
    } else if (wt_db_stock(db, s->number)) {
        return WT_ERR_DUPLICATE;
    }
    if (s->price == WT_PRICE_FLEXIBLE && s->cost > 0 && db->settings.markup_bp > 0)
        s->price = wt_stock_markup_price(s->cost, db->settings.markup_bp);
    if ((st = wt_stock_validate(s)) != WT_OK)
        return st;
    if ((st = wtp_grow((void **)&db->stock, &db->capstock, db->nstock + 1, sizeof *db->stock)) !=
        WT_OK)
        return st;
    db->stock[db->nstock++] = *s;
    return WT_OK;
}

wt_status wt_db_update_stock(wt_db *db, const wt_stock_item *s)
{
    wt_stock_item *existing = wt_db_stock(db, s->number);
    if (!existing)
        return WT_ERR_NOT_FOUND;
    wt_status st = wt_stock_validate(s);
    if (st == WT_OK)
        *existing = *s;
    return st;
}

wt_status wt_db_remove_stock(wt_db *db, const char *number)
{
    wt_stock_item *s = wt_db_stock(db, number);
    if (!s)
        return WT_ERR_NOT_FOUND;
    size_t idx = (size_t)(s - db->stock);
    memmove(s, s + 1, (db->nstock - idx - 1) * sizeof *s);
    db->nstock--;
    return WT_OK;
}

size_t wt_db_find_stock(const wt_db *db, const char *query, wt_stock_fn fn, void *ctx)
{
    size_t hits = 0;
    for (size_t i = 0; i < db->nstock; i++) {
        if (wt_stock_matches(&db->stock[i], query)) {
            hits++;
            if (fn)
                fn(&db->stock[i], ctx);
        }
    }
    return hits;
}

wt_status wt_db_resolve_stock(wt_db *db, const char *query, wt_stock_item **out)
{
    *out = wt_db_stock(db, query);
    if (*out)
        return WT_OK;
    for (size_t i = 0; i < db->nstock; i++) {
        if (wt_stock_matches(&db->stock[i], query)) {
            if (*out) {
                *out = NULL;
                return WT_ERR_DUPLICATE;
            }
            *out = &db->stock[i];
        }
    }
    return *out ? WT_OK : WT_ERR_NOT_FOUND;
}

/* A priced line for an inventory item (not yet taken from stock). */
static wt_status stock_line(wt_db *db, const wt_ticket *t, const char *stock_no, int64_t qty,
                            wt_cents price, int64_t discount_bp, wt_charge *c,
                            wt_stock_item **item)
{
    wt_stock_item *s = wt_db_stock(db, stock_no);
    if (!s)
        return WT_ERR_NOT_FOUND;
    if (qty <= 0)
        return WT_ERR_INVALID;
    if (price < 0) {
        if (!t->sale && db->settings.repairs_at_cost)
            price = s->cost;
        else if (s->price != WT_PRICE_FLEXIBLE)
            price = s->price;
        else
            return WT_ERR_INVALID; /* flexible price: caller must give one */
    }
    *c = (wt_charge){0};
    c->kind = WT_CHARGE_STOCK;
    WT_SET(c->description, s->description);
    WT_SET(c->stock_no, s->number);
    c->quantity = qty;
    c->unit = price;
    c->discount_bp = discount_bp;
    wt_db_apply_contract(db, t, c);
    c->taxable = s->taxable;
    *item = s;
    return WT_OK;
}

wt_status wt_db_charge_stock(wt_db *db, wt_ticket *t, const char *stock_no, int64_t qty,
                             wt_cents price, int64_t discount_bp)
{
    wt_charge c;
    wt_stock_item *s;
    wt_status st = stock_line(db, t, stock_no, qty, price, discount_bp, &c, &s);
    if (st != WT_OK)
        return st;
    c.inventory = true;
    st = wt_ticket_add_charge(t, &c);
    if (st == WT_OK)
        s->quantity -= qty;
    return st;
}

/* ------------------------------------------------------------------ quotes */

wt_quote *wt_db_quote(wt_db *db, const char *number)
{
    char norm[WT_TICKET_NO_LEN + 1];
    if (wt_quote_normalize_no(number, norm) != WT_OK)
        return NULL;
    for (size_t i = 0; i < db->nquotes; i++)
        if (strcmp(db->quotes[i].t.number, norm) == 0)
            return &db->quotes[i];
    return NULL;
}

wt_status wt_db_add_quote(wt_db *db, wt_quote *q)
{
    if (!wt_db_customer(db, q->t.customer_no))
        return WT_ERR_NOT_FOUND;
    if (!wt_date_is_set(q->t.received))
        q->t.received = wt_date_today();
    wt_status st;
    if (q->t.number[0] == '\0') {
        do {
            if ((st = wt_next_quote_no(db->dir, q->t.number)) != WT_OK)
                return st;
        } while (wt_db_quote(db, q->t.number));
    } else {
        char norm[WT_TICKET_NO_LEN + 1];
        if (wt_quote_normalize_no(q->t.number, norm) != WT_OK)
            return WT_ERR_INVALID;
        memcpy(q->t.number, norm, sizeof norm);
        if (wt_db_quote(db, norm))
            return WT_ERR_DUPLICATE;
    }
    if ((st = wt_quote_validate(q)) != WT_OK)
        return st;
    if ((st = wtp_grow((void **)&db->quotes, &db->capquotes, db->nquotes + 1,
                   sizeof *db->quotes)) != WT_OK)
        return st;
    db->quotes[db->nquotes++] = *q; /* takes ownership of the charges */
    q->t.charges = NULL;
    q->t.ncharges = q->t.capcharges = 0;
    return WT_OK;
}

wt_status wt_db_quote_stock(wt_db *db, wt_quote *q, const char *stock_no, int64_t qty,
                            wt_cents price, int64_t discount_bp)
{
    if (q->ticket_no[0])
        return WT_ERR_CONFLICT;
    wt_charge c;
    wt_stock_item *s;
    wt_status st = stock_line(db, &q->t, stock_no, qty, price, discount_bp, &c, &s);
    return st == WT_OK ? wt_ticket_add_charge(&q->t, &c) : st;
}

wt_status wt_db_remove_quote(wt_db *db, const char *number)
{
    wt_quote *q = wt_db_quote(db, number);
    if (!q)
        return WT_ERR_NOT_FOUND;
    size_t idx = (size_t)(q - db->quotes);
    wt_quote_free(q);
    memmove(q, q + 1, (db->nquotes - idx - 1) * sizeof *q);
    db->nquotes--;
    return WT_OK;
}

wt_status wt_db_convert_quote(wt_db *db, wt_quote *q, wt_date today,
                              char ticket_no[WT_TICKET_NO_LEN + 1])
{
    if (q->ticket_no[0])
        return WT_ERR_CONFLICT;
    if (!wt_db_customer(db, q->t.customer_no))
        return WT_ERR_NOT_FOUND;
    wt_ticket t;
    wt_ticket_init(&t);
    t.customer_no = q->t.customer_no;
    t.received = today;
    t.discount = q->t.discount;
    memcpy(t.manufacturer, q->t.manufacturer, sizeof t.manufacturer);
    memcpy(t.model, q->t.model, sizeof t.model);
    memcpy(t.serial, q->t.serial, sizeof t.serial);
    memcpy(t.description, q->t.description, sizeof t.description);
    memcpy(t.work_required, q->t.work_required, sizeof t.work_required);
    memcpy(t.notes, q->t.notes, sizeof t.notes);
    char from[40];
    snprintf(from, sizeof from, "From quotation %s.", q->t.number);
    (void)wt_ticket_append_note(&t, from); /* if the notes are full, leave them */
    wt_status st = WT_OK;
    for (size_t i = 0; i < q->t.ncharges && st == WT_OK; i++) {
        wt_charge c = q->t.charges[i];
        /* quoted stock that is still in the inventory comes out of it now */
        c.inventory = c.kind == WT_CHARGE_STOCK && c.stock_no[0] && wt_db_stock(db, c.stock_no);
        st = wt_ticket_add_charge(&t, &c);
    }
    if (st == WT_OK)
        st = wt_db_add_ticket(db, &t);
    if (st != WT_OK) {
        wt_ticket_free(&t);
        return st;
    }
    const wt_ticket *made = &db->tickets[db->ntickets - 1];
    for (size_t i = 0; i < made->ncharges; i++) {
        const wt_charge *c = &made->charges[i];
        if (c->inventory)
            wt_db_stock(db, c->stock_no)->quantity -= c->quantity;
    }
    memcpy(q->ticket_no, made->number, sizeof q->ticket_no);
    q->declined = false;
    if (ticket_no)
        memcpy(ticket_no, made->number, WT_TICKET_NO_LEN + 1);
    return WT_OK;
}

size_t wt_db_find_quotes(const wt_db *db, const char *query, wt_quote_fn fn, void *ctx)
{
    size_t hits = 0;
    char norm[WT_TICKET_NO_LEN + 1];
    bool by_no = wt_quote_normalize_no(query, norm) == WT_OK;
    for (size_t i = 0; i < db->nquotes; i++) {
        const wt_quote *q = &db->quotes[i];
        bool match = (by_no && strcmp(q->t.number, norm) == 0) ||
                     wt_icontains(q->t.description, query) ||
                     wt_icontains(q->t.manufacturer, query) || wt_icontains(q->t.model, query);
        if (!match) {
            const wt_customer *c = find_customer(db, q->t.customer_no);
            match = c && wt_icontains(c->name, query);
        }
        if (match) {
            hits++;
            if (fn)
                fn(q, ctx);
        }
    }
    return hits;
}

bool wt_db_customer_has_quotes(const wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->nquotes; i++)
        if (db->quotes[i].t.customer_no == number)
            return true;
    return false;
}

wt_status wt_db_remove_charge(wt_db *db, wt_ticket *t, size_t index)
{
    if (index >= t->ncharges)
        return WT_ERR_NOT_FOUND;
    const wt_charge *c = &t->charges[index];
    if (c->inventory) {
        wt_stock_item *s = wt_db_stock(db, c->stock_no);
        if (s)
            s->quantity += c->quantity;
    }
    return wt_ticket_remove_charge(t, index);
}

/* ---------------------------------------------------------------- accounts */

wt_account_holder *wt_db_holder(wt_db *db, uint32_t number)
{
    for (size_t i = 0; i < db->nholders; i++)
        if (db->holders[i].number == number)
            return &db->holders[i];
    return NULL;
}

wt_status wt_db_add_holder(wt_db *db, wt_account_holder *h)
{
    if (h->number == 0) {
        uint32_t max = 0;
        for (size_t i = 0; i < db->nholders; i++)
            if (db->holders[i].number > max)
                max = db->holders[i].number;
        if (max == UINT32_MAX)
            return WT_ERR_INVALID;
        h->number = max + 1;
    } else if (wt_db_holder(db, h->number)) {
        return WT_ERR_DUPLICATE;
    }
    wt_status st = wt_customer_validate(h);
    if (st != WT_OK)
        return st;
    if ((st = wtp_grow((void **)&db->holders, &db->capholders, db->nholders + 1,
                   sizeof *db->holders)) != WT_OK)
        return st;
    db->holders[db->nholders++] = *h;
    return WT_OK;
}

wt_status wt_db_update_holder(wt_db *db, const wt_account_holder *h)
{
    wt_account_holder *cur = wt_db_holder(db, h->number);
    if (!cur)
        return WT_ERR_NOT_FOUND;
    wt_status st = wt_customer_validate(h);
    if (st == WT_OK)
        *cur = *h;
    return st;
}

wt_status wt_db_remove_holder(wt_db *db, uint32_t number)
{
    wt_account_holder *h = wt_db_holder(db, number);
    if (!h)
        return WT_ERR_NOT_FOUND;
    if (wt_db_account_balance(db, (wt_account){WT_ACCOUNT_HOLDER, number}) != 0)
        return WT_ERR_CONFLICT;
    size_t idx = (size_t)(h - db->holders);
    memmove(h, h + 1, (db->nholders - idx - 1) * sizeof *h);
    db->nholders--;
    return WT_OK;
}

size_t wt_db_find_holders(const wt_db *db, const char *query, wt_holder_fn fn, void *ctx)
{
    size_t n = 0;
    for (size_t i = 0; i < db->nholders; i++) {
        if (!*query || wt_customer_matches(&db->holders[i], query)) {
            fn(&db->holders[i], ctx);
            n++;
        }
    }
    return n;
}

const wt_customer *wt_db_account_record(const wt_db *db, wt_account a)
{
    if (a.kind == WT_ACCOUNT_HOLDER) {
        for (size_t i = 0; i < db->nholders; i++)
            if (db->holders[i].number == a.number)
                return &db->holders[i];
        return NULL;
    }
    return find_customer(db, a.number);
}

wt_status wt_db_close_ticket(wt_db *db, wt_ticket *t, const char *method, wt_cents discount,
                             uint32_t holder, wt_date today)
{
    if (!method[0] || discount < 0)
        return WT_ERR_INVALID;
    bool account = wt_is_account_method(method);
    if (holder && !account)
        return WT_ERR_INVALID; /* a holder only makes sense on account */
    if (holder && !wt_db_holder(db, holder))
        return WT_ERR_NOT_FOUND;
    if (account && !holder && t->customer_no == WT_WALK_IN)
        return WT_ERR_INVALID; /* nobody to send the bill to */
    if (!WT_SET(t->payment_method, account ? WT_POST_TO_ACCOUNT : method))
        return WT_ERR_INVALID;
    t->discount = discount;
    t->account_holder = account ? holder : 0;
    t->closed = true;
    t->closed_on = today;
    return WT_OK;
}

wt_status wt_db_reopen_ticket(wt_db *db, wt_ticket *t)
{
    if (wt_db_ticket_paid(db, t->number) != 0)
        return WT_ERR_CONFLICT;
    t->closed = false;
    t->closed_on = (wt_date){0, 0, 0};
    return WT_OK;
}

wt_cents wt_db_ticket_paid(const wt_db *db, const char *ticket_no)
{
    wt_cents sum = 0;
    for (size_t i = 0; i < db->npayments; i++)
        if (!db->payments[i].cancelled && strcmp(db->payments[i].ticket, ticket_no) == 0)
            sum += db->payments[i].amount;
    return sum;
}

wt_cents wt_db_ticket_due(const wt_db *db, const wt_ticket *t)
{
    if (!wt_ticket_on_account(t))
        return 0;
    return wt_ticket_totals(t, db->settings.tax_rate_bp).balance - wt_db_ticket_paid(db, t->number);
}

wt_cents wt_db_account_balance(const wt_db *db, wt_account a)
{
    wt_cents sum = 0;
    for (size_t i = 0; i < db->ntickets; i++) {
        const wt_ticket *t = &db->tickets[i];
        if (wt_ticket_on_account(t) && wt_account_eq(wt_ticket_account(t), a))
            sum += wt_db_ticket_due(db, t);
    }
    return sum;
}

wt_payment *wt_db_payment(wt_db *db, uint32_t id)
{
    for (size_t i = 0; i < db->npayments; i++)
        if (db->payments[i].id == id)
            return &db->payments[i];
    return NULL;
}

wt_status wt_db_add_payment(wt_db *db, wt_payment *p)
{
    wt_ticket *t = wt_db_ticket(db, p->ticket);
    if (!t)
        return WT_ERR_NOT_FOUND;
    if (!wt_ticket_on_account(t) || !wt_account_eq(wt_ticket_account(t), p->account))
        return WT_ERR_CONFLICT; /* not owed by this account */
    if (p->amount <= 0 || p->amount > wt_db_ticket_due(db, t) || !p->method[0] ||
        wt_is_account_method(p->method) || !wt_date_valid(p->date))
        return WT_ERR_INVALID;
    WT_SET(p->ticket, t->number); /* normalised */
    uint32_t max = 0;
    for (size_t i = 0; i < db->npayments; i++)
        if (db->payments[i].id > max)
            max = db->payments[i].id;
    if (max == UINT32_MAX)
        return WT_ERR_INVALID;
    p->id = max + 1;
    p->cancelled = false;
    wt_status st = wtp_grow((void **)&db->payments, &db->cappayments, db->npayments + 1,
                        sizeof *db->payments);
    if (st == WT_OK)
        db->payments[db->npayments++] = *p;
    return st;
}

wt_status wt_db_cancel_payment(wt_db *db, uint32_t id)
{
    wt_payment *p = wt_db_payment(db, id);
    if (!p)
        return WT_ERR_NOT_FOUND;
    if (p->cancelled)
        return WT_ERR_CONFLICT;
    p->cancelled = true;
    return WT_OK;
}
