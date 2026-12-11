/* Bookr - shared types and status codes. */
#ifndef WT_COMMON_H
#define WT_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    WT_OK = 0,
    WT_ERR_IO,        /* file could not be read or written */
    WT_ERR_NOMEM,     /* allocation failed */
    WT_ERR_PARSE,     /* malformed data file or input value */
    WT_ERR_NOT_FOUND, /* no record with that key */
    WT_ERR_DUPLICATE, /* key already in use */
    WT_ERR_INVALID,   /* argument fails validation */
    WT_ERR_CONFLICT,  /* operation not allowed in the current state */
    WT_ERR_BUSY       /* lock held by another process */
} wt_status;

const char *wt_status_str(wt_status s);

#define WT_ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

#endif
