/* Bookr - booking slips for receipt (POS) printers.
 *
 * Slips are made as ESC/POS commands, which nearly every 58 mm and 80 mm
 * thermal receipt printer understands (Epson TM series, Xprinter, the
 * generic "POS-80" printers and so on). They are sent to the printer as raw
 * data, so no page layout from the Windows driver gets in the way: the slip
 * is exactly as long as its contents, and the paper is cut after it.
 *
 * Text is printed in code page 437 (the printers' default), which has the
 * pound sign and the common accented letters; characters it lacks are
 * replaced (EUR for the euro sign, plain letters for others).
 *
 * With settings.receipt_image the text is drawn instead, with a Windows font,
 * and sent as pictures (GS v 0): every accented letter, the euro sign, Greek
 * and Cyrillic print as typed. Barcodes and QR codes stay printer commands. */
#ifndef WT_RECEIPT_H
#define WT_RECEIPT_H

#include "db.h"
#include "strutil.h"

typedef enum {
    WT_RECEIPT_ESCPOS, /* printer commands, code page 437 */
    WT_RECEIPT_TEXT    /* plain UTF-8 text of one copy, for previews */
} wt_receipt_format;

/* The booking slip for a ticket: shop, ticket number (large, and as a
 * barcode), date, customer, equipment, fault, collection date, deposit and
 * any charges, the footer text and a signature line. ESC/POS output holds
 * settings.receipt_copies copies, each cut off if receipt_cut is set. */
wt_status wt_receipt_ticket(const wt_db *db, const wt_ticket *t, wt_receipt_format fmt,
                            wt_buf *out);

/* A short test slip showing the line width and special characters. */
wt_status wt_receipt_test(const wt_settings *s, wt_receipt_format fmt, wt_buf *out);

/* Send raw bytes to a printer. On Windows, printer is the name of an
 * installed printer (as in Settings > Printers) and the data goes through
 * the print spooler untouched. Elsewhere it is a device or file path, such
 * as /dev/usb/lp0. */
wt_status wt_print_raw(const char *printer, const char *doc_name, const void *data,
                       size_t len);

/* UTF-8 to code page 437, one byte per character. No replacement is longer
 * than the UTF-8 it replaces, so strlen(utf8) + 1 bytes of out always do.
 * Returns the length written. */
size_t wt_to_cp437(const char *utf8, char *out, size_t outsz);

#endif
