/* Bookr - fixed-point money. Amounts are int64 cents; rates and
 * percentages are int32 basis points (1250 = 12.50%). No floating point. */
#ifndef WT_MONEY_H
#define WT_MONEY_H

#include "wt_common.h"

typedef int64_t wt_cents;

/* Parse a decimal with up to two fraction digits ("12", "12.5", "-0.75")
 * into hundredths. Used for both money and percentages. */
wt_status wt_parse_fixed2(const char *s, int64_t *out);

/* Format hundredths as "1234.50" / "-0.75". out needs 24 bytes. */
void wt_format_fixed2(int64_t v, char out[24]);

/* round(a * b / c), half away from zero. c must be > 0. */
int64_t wt_mul_div_round(int64_t a, int64_t b, int64_t c);

/* Apply a basis-point rate to an amount, rounded to the cent. */
wt_cents wt_apply_bp(wt_cents amount, int64_t bp);

#endif
