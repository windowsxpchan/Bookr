/* Bookr CLI - minimal "--name value" / "--flag" argument parser. */
#ifndef WT_ARGS_H
#define WT_ARGS_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    const char *name; /* without the leading "--" */
    bool takes_value;
} wt_optspec;

#define WT_ARGS_MAX 32

typedef struct {
    const char *pos[WT_ARGS_MAX];
    size_t npos;
    const char *keys[WT_ARGS_MAX];
    const char *vals[WT_ARGS_MAX]; /* NULL for flags */
    size_t nopts;
} wt_args;

/* Parses argv[0..argc). Writes a message to err and returns false on an
 * unknown option, a missing value or too many arguments. */
bool wt_args_parse(wt_args *a, int argc, char **argv, const wt_optspec *spec, size_t nspec,
                   char *err, size_t errsz);

const char *wt_args_get(const wt_args *a, const char *name); /* NULL if absent */
bool wt_args_has(const wt_args *a, const char *name);

#endif
