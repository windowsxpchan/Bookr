/* Bookr - customer records. */
#ifndef WT_CUSTOMER_H
#define WT_CUSTOMER_H

#include "wt_common.h"

typedef struct {
    uint32_t number; /* unique, > 0 */
    char name[61];   /* person or company */
    char contact[41];/* contact person when name is a company */
    char address1[61];
    char address2[61];
    char address3[61];
    char postcode[17];
    char phone[25];
    char mobile[25];
    char email[81];
} wt_customer;

wt_status wt_customer_validate(const wt_customer *c);

/* Matches the original program's customer lookup rules:
 *  - all digits: customer number, or the last 4 digits of phone/mobile
 *  - otherwise: part of the name/contact, or (3+ chars) part of any
 *    address line or the postcode. Case-insensitive. */
bool wt_customer_matches(const wt_customer *c, const char *query);

#endif
