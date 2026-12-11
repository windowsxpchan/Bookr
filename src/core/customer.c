#include "customer.h"

#include "strutil.h"

#include <stdlib.h>
#include <string.h>

wt_status wt_customer_validate(const wt_customer *c)
{
    if (c->number == 0 || wt_is_blank(c->name))
        return WT_ERR_INVALID;
    if (c->email[0] && !strchr(c->email, '@'))
        return WT_ERR_INVALID;
    return WT_OK;
}

static bool phone_tail_matches(const char *phone, const char *query)
{
    char tail[5];
    return wt_last_digits(phone, 4, tail) && strcmp(tail, query) == 0;
}

bool wt_customer_matches(const wt_customer *c, const char *query)
{
    if (!*query)
        return false;

    if (wt_all_digits(query)) {
        char *end;
        unsigned long n = strtoul(query, &end, 10);
        if (*end == '\0' && n == c->number)
            return true;
        if (strlen(query) == 4 &&
            (phone_tail_matches(c->phone, query) || phone_tail_matches(c->mobile, query)))
            return true;
    }

    if (wt_icontains(c->name, query) || wt_icontains(c->contact, query))
        return true;

    if (strlen(query) >= 3) {
        const char *addr[] = {c->address1, c->address2, c->address3, c->postcode, c->email};
        for (size_t i = 0; i < WT_ARRAY_LEN(addr); i++) {
            if (wt_icontains(addr[i], query))
                return true;
        }
    }
    return false;
}
