/* Bookr GUI - shared declarations.
 *
 * Data access model: the app keeps a read-only snapshot of the data folder
 * for display (g_app.snap). Every change is a short transaction:
 * app_begin() opens the folder for writing (taking the folder lock and
 * re-reading the latest data from disk), the caller changes that copy,
 * app_commit() saves it, releases the lock and refreshes the snapshot.
 * Dialogs therefore keep record *keys* (ticket number, stock number,
 * customer number) and look records up again after every reload. */
#ifndef WT_GUI_H
#define WT_GUI_H

#ifndef UNICODE
#  define UNICODE
#endif
#ifndef _UNICODE
#  define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>

#include "booking.h"
#include "db.h"
#include "i18n.h"
#include "resource.h"

typedef struct {
    HINSTANCE inst;
    HWND main;
    char dir[MAX_PATH * 3]; /* data folder, UTF-8 */
    wt_db snap;             /* read-only snapshot for display */
    bool loaded;
    bool setup_ok; /* the setup password was given this session */
} wt_app;

extern wt_app g_app;

/* ---- snapshot and transactions (app.c) ---- */
bool app_reload(void);                 /* re-read snapshot; reports errors */
bool app_begin(wt_db *db);             /* open for writing; reports errors */
bool app_commit(wt_db *db);            /* save + close + reload */
/* Reload the snapshot if a data file changed since the last load (another PC,
 * or the network ticket view); true if it did. */
bool app_poll_changes(void);
void app_abort(wt_db *db);             /* close without saving */
/* Switch folder (creates it if needed); remember = open it next time too. */
bool app_set_folder(const char *dir, bool remember);

/* ---- text conversion and controls (ui.c) ---- */
wchar_t *ui_wide(const char *utf8);    /* malloc'd; never NULL (empty on error) */
char *ui_utf8(const wchar_t *w);       /* malloc'd; never NULL */

void ui_set_text(HWND dlg, int id, const char *utf8);
/* Read a control into a fixed buffer. Returns false (and complains, focusing
 * the control) if the text is too long for it. */
bool ui_get_text(HWND dlg, int id, char *out, size_t outsz, const char *what);
void ui_set_window_text(HWND w, const char *utf8);

/* Multi-line text (LF in the data, CR LF in the box). limit 0 = leave it. */
void ui_set_multiline(HWND dlg, int id, const char *utf8, size_t limit);
bool ui_get_multiline(HWND dlg, int id, char *out, size_t outsz, const char *what);

void ui_set_check(HWND dlg, int id, bool on);
bool ui_get_check(HWND dlg, int id);
void ui_show(HWND dlg, int id, bool visible);
void ui_enable(HWND dlg, int id, bool enabled);

/* Number fields. Blank -> *out = blank_value. Invalid -> error box. */
bool ui_get_money(HWND dlg, int id, int64_t blank_value, int64_t *out, const char *what);
bool ui_get_int(HWND dlg, int id, int64_t blank_value, int64_t min, int64_t *out,
                const char *what);
void ui_set_money(HWND dlg, int id, int64_t cents); /* "12.50" */
void ui_set_int(HWND dlg, int id, int64_t v);

void ui_combo_add(HWND dlg, int id, const char *utf8);
void ui_combo_fill_payment(HWND dlg, int id);

/* Date picker with "none" checkbox <-> wt_date; time picker <-> minutes. */
void ui_set_date(HWND dlg, int id, wt_date d);
wt_date ui_get_date(HWND dlg, int id);
void ui_set_time(HWND dlg, int id, int minutes);
int ui_get_time(HWND dlg, int id);

/* List views */
void ui_lv_setup(HWND lv, const wchar_t *const *cols, const int *widths, int ncols);
int ui_lv_add(HWND lv, LPARAM tag, const char *const *cells, int ncells);
int ui_lv_selected(HWND lv);           /* index or -1 */
LPARAM ui_lv_tag(HWND lv, int index);
void ui_lv_select(HWND lv, int index);
void ui_lv_sort(HWND lv, int col, bool desc);
int ui_compare_cells(const wchar_t *a, const wchar_t *b); /* the order it sorts in */

/* The ticket list: rows are coloured by state. Tickets are given by their
 * index in g_app.snap. */
typedef enum { UI_TICKET_PENDING, UI_TICKET_COMPLETED, UI_TICKET_CLOSED } ui_ticket_state;
ui_ticket_state ui_ticket_state_of(const wt_ticket *t);
COLORREF ui_ticket_colour(ui_ticket_state s); /* blue, green, white */
void ui_lv_setup_tickets(HWND lv);
void ui_ticket_cell(size_t index, int col, wchar_t *out, int size); /* a cell's text */
LRESULT ui_ticket_customdraw(NMLVCUSTOMDRAW *cd, size_t index); /* reply to NM_CUSTOMDRAW */

int ui_msg(HWND owner, UINT flags, const char *fmt, ...);
void ui_error(HWND owner, const char *what, wt_status st);

/* Scale a 96-DPI pixel value for the window's monitor. */
int ui_scale(HWND w, int px);

/* compat.c: the newer per-monitor DPI functions when Windows has them, the
 * Windows 7 ones when not. */
UINT ui_dpi(HWND w);
HFONT ui_message_font(HWND w); /* the system message font for w's DPI */
int ui_metric(HWND w, int index); /* GetSystemMetrics for w's DPI */
bool ui_windows_build_at_least(DWORD major, DWORD build); /* e.g. (10, 17763) */

/* Write a page into DATA\<sub>\<name> with fn and open it in the web browser
 * for printing (not when BOOKR_NO_OPEN is set). */
typedef wt_status (*ui_page_writer)(const void *arg, const char *path);
void ui_make_page(HWND owner, const char *sub, const char *name, ui_page_writer fn,
                  const void *arg);

/* ---- dialogs ---- */
/* Each returns true when it changed data (the caller refreshes its view). */
bool dlg_new_ticket(HWND owner);
bool dlg_ticket(HWND owner, const char *number);
bool dlg_ticket_list(HWND owner);                       /* "Open tickets" popup */
bool dlg_ticket_find(HWND owner);   /* the same, ready to search: "Edit ticket" */
bool dlg_customer_list(HWND owner);
bool dlg_stock_list(HWND owner, bool low_only);
/* quotations */
bool dlg_new_quote(HWND owner);
bool dlg_quote(HWND owner, const char *number);
bool dlg_quote_list(HWND owner);
/* stock orders (dlg_lists.c, dlg_orders.c) */
bool dlg_supplier(HWND owner, uint32_t number, uint32_t *created); /* 0 = new */
bool dlg_supplier_list(HWND owner);
bool dlg_pick_supplier(HWND owner, uint32_t *out); /* may add a supplier */
bool dlg_order_list(HWND owner, uint32_t supplier);  /* 0 = all suppliers */
bool dlg_new_order(HWND owner, uint32_t supplier);   /* 0 = ask */
bool dlg_order(HWND owner, const char *number);
/* the work scheduler (dlg_sched.c) */
/* service contracts (dlg_contracts.c); number NULL = a new contract for
 * customer (0 = ask) */
bool dlg_contract_list(HWND owner, bool owing_only);
bool dlg_contract(HWND owner, const char *number, uint32_t customer);
bool dlg_contract_payment(HWND owner, const char *number);
/* lay-bys (dlg_layby.c; the list in dlg_lists.c) */
bool dlg_layby_list(HWND owner);
bool dlg_new_layby(HWND owner);
bool dlg_layby(HWND owner, const char *number);
bool dlg_layby_payment(HWND owner, const char *number);
/* reports (dlg_reports.c) */
void dlg_reports(HWND owner);
/* the setup password (dlg_password.c). ui_unlock: true when the area is free
 * or the password is given now (or was earlier this session). */
bool ui_unlock(HWND owner, wt_area area);
void ui_startup_password(HWND owner);
void ui_logon(HWND owner); /* log on, or off when on */
bool dlg_passwords(HWND owner);

/* backup and restore (dlg_backup.c) */
#define WT_GUI_VERSION "0.28.0"

/* updates from GitHub (update.c) */
#define WM_BOOKR_UPDATE (WM_APP + 40) /* wParam: UPDATE_*, lParam: asked by the user */
enum { UPDATE_LATEST, UPDATE_INSTALLED, UPDATE_FAILED };
#define WM_BOOKR_UPDATE_FOUND (WM_APP + 41) /* a newer version is downloading */
#define WM_APP_BACKUP (WM_APP + 43)         /* the daily backup had a problem; wParam: wt_status */
#define WM_BOOKR_CHANGELOG (WM_APP + 42)    /* lParam: the changes as malloc'd text */
enum { UPDATE_PHASE_IDLE, UPDATE_PHASE_CHECKING, UPDATE_PHASE_DOWNLOADING, UPDATE_PHASE_INSTALLING };
bool update_auto(void);
void update_set_auto(bool on);
void update_cleanup(void);                /* removes files left by the last update */
bool update_start(HWND notify, bool loud); /* false: a check is already running */
const char *update_message(void);
const char *update_installed(void);       /* version waiting for a restart, or "" */
void update_relaunch(void);
int update_progress(long *done, long *total, char *ver, size_t vsize); /* UPDATE_PHASE_* */
void update_set_notify(HWND notify);      /* where the end of a check is told */
void update_changelog_start(HWND notify); /* fetches recent changes: WM_BOOKR_CHANGELOG */
bool update_window(HWND owner, bool check); /* true: restart now was chosen */

bool ui_pick_folder(HWND owner, const wchar_t *title, char *out, size_t size);
void dlg_backup(HWND owner);
bool dlg_restore(HWND owner); /* true if the data changed */

/* import and reset (dlg_import.c); true if the data changed */
bool dlg_import_old(HWND owner);
bool dlg_reset(HWND owner);
bool ui_backup_on_close(HWND owner); /* false: stay open */
void backup_tick(HWND wnd);          /* now and then: makes the daily backup when due */
void backup_look_again(void);        /* the folder or the setting changed */
void backup_report(wt_status st);    /* WM_APP_BACKUP: tell the user when nothing else is open */
void backup_wait(void);              /* before closing: let one under way finish */

/* customer notifications (dlg_notify.c) */
bool dlg_notify(HWND owner, const char *ticket_no); /* true if one was recorded */
/* the booking-in checklist and estimate approval (dlg_booking.c); true if OK
 * was pressed, with the form filled in */
typedef struct {
    char checklist[WT_CHECK_COUNT + 1];
    char condition[121];
    bool read_only;
} checklist_form;
bool dlg_checklist(HWND owner, checklist_form *f);
typedef struct {
    char now[300]; /* what is recorded already, "" = nothing */
    wt_approval state; /* these start as what is recorded */
    wt_cents amount;
    char by[61];
    char method[21];
} approval_form;
bool dlg_approval(HWND owner, approval_form *f);
/* who changed what on a ticket, and when (dlg_history.c) */
void dlg_history(HWND owner, const char *ticket_no);
bool dlg_email_setup(HWND owner);
bool dlg_weblink_setup(HWND owner);
bool dlg_lan_setup(HWND owner); /* Setup > Network ticket view */
bool dlg_ticket_notify_list(HWND owner); /* the ticket list, completed ones, to notify */
/* the employee time clock (dlg_timeclock.c) */
bool dlg_timeclock(HWND owner);
bool dlg_scheduler(HWND owner);
bool dlg_employees(HWND owner);
bool dlg_timeoff(HWND owner); /* holidays and breaks */
void dlg_worksheet(HWND owner, uint32_t employee, wt_date date);
/* Ask, convert to a work ticket, then open the ticket. */
bool ui_convert_quote(HWND owner, const char *number);
bool dlg_pick_customer(HWND owner, uint32_t *out);      /* may add a customer */
bool dlg_customer(HWND owner, uint32_t number);         /* 0 = new */
bool dlg_customer_new(HWND owner, uint32_t *created);   /* add, return number */
bool dlg_stock(HWND owner, const char *number);         /* NULL = new */
bool dlg_receive_stock(HWND owner, const char *number);

typedef struct {
    char stock_no[WT_STOCK_NO_LEN + 1];
    int64_t qty;
    wt_cents price; /* -1 = item price */
    int64_t discount_bp;
    bool price_optional; /* flexible-price items may go without a price (at cost) */
    bool item_only;      /* just choose the item: quantity and price are not asked */
} wt_stock_pick;
/* Choose a stock item only (for an order): the number goes in out->stock_no. */
bool dlg_pick_stock_item(HWND owner, char out[WT_STOCK_NO_LEN + 1]);
/* price_optional: a repair charged at cost, where a flexible price needs no entry */
bool dlg_pick_stock(HWND owner, bool price_optional, wt_stock_pick *out);

bool dlg_sell(HWND owner);
bool dlg_settings(HWND owner);

/* receipt printer (print.c). automatic: the slip printed when a ticket is
 * created, only if that setting is on and a printer is set (silently). */
bool ui_print_slip(HWND owner, const char *ticket_no, bool automatic);
bool ui_print_test(HWND owner, const wt_settings *s);
void ui_combo_fill_printers(HWND dlg, int id, const char *current);

/* accounts (dlg_accounts.c); each returns true if the data changed */
bool dlg_holder(HWND owner, uint32_t number);          /* 0 = new */
bool dlg_holders(HWND owner);
bool dlg_accept_payment(HWND owner);
bool dlg_cancel_payment(HWND owner);
bool dlg_invoice(HWND owner);
bool dlg_statement(HWND owner);

/* home.c: the home screen of large buttons */
HWND toolbar_create(HWND parent);
bool toolbar_tooltip(NMHDR *nm); /* TTN_GETDISPINFO: true when answered */
int toolbar_height(void);
void toolbar_dpi_changed(void);
void toolbar_destroy(void);
bool toolbar_customdraw(NMHDR *nm, LRESULT *result);
void toolbar_theme_changed(void);
void toolbar_logged_on(bool on);
HBITMAP toolbar_icon(int id, int size, COLORREF colour); /* premultiplied; the caller deletes it */
HWND home_create(HWND parent);
void home_refresh(void); /* repaint, e.g. after the shop name changed */
void home_dpi_changed(void);
void home_destroy(void);
void home_customise(void); /* start or end arranging the buttons */


/* theme.c: dark mode. Dialogs and message boxes are themed automatically as
 * they open; the main window calls theme_main_message for its menu. */
typedef enum {
    TC_BG,         /* window and dialog background */
    TC_FIELD,      /* edit fields and lists */
    TC_PANEL,      /* home screen panel */
    TC_TEXT,
    TC_DIM,        /* disabled text */
    TC_BORDER,
    TC_MENU,
    TC_MENU_HOT,   /* highlighted menu item */
    TC_PENDING,    /* ticket rows: blue */
    TC_COMPLETED,  /* ticket rows: green */
    TC_ACCENT,     /* section headings: blue */
    TC_STOPPED,    /* ticket rows: red, the repair isn't going ahead */
    TC_WATERMARK,  /* the shop name on the home screen */
    TC_COUNT
} theme_colour_id;

void theme_init(void);
void theme_shutdown(void);
bool theme_dark(void);
bool theme_set_dark(bool dark); /* saved for next time; false in high contrast */
COLORREF theme_colour(theme_colour_id c);
HBRUSH theme_brush(theme_colour_id c); /* owned by the theme; do not delete */
COLORREF theme_text_on(COLORREF bg);
void theme_titlebar(HWND top);
void theme_listview(HWND lv);
void theme_menu(HWND w);         /* once, after the menu is attached */
void theme_refresh_menu(HWND w); /* after theme_set_dark */
bool theme_main_message(HWND w, UINT msg, WPARAM wp, LPARAM lp, LRESULT *result);
void theme_suspend(bool on);     /* around Windows dialogs that must stay as they are */
void theme_before_msgbox(void);

/* compat.c: the menu font for w's DPI */
void ui_menu_logfont(HWND w, LOGFONTW *lf);


/* ---- the program's language (lang.c) ---- */
void lang_init(void);                  /* before any window */
void lang_shutdown(void);
const wchar_t *trw(const wchar_t *en); /* TR() for wide text */
void lang_window(HWND w);              /* translate a window's labels and buttons */
void lang_menu(HMENU m);
void lang_add_menu(HMENU bar);         /* Setup > Language */
void lang_choose(HWND owner, UINT id);

#endif
