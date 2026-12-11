#include "args.h"

#include <stdio.h>
#include <string.h>

bool wt_args_parse(wt_args *a, int argc, char **argv, const wt_optspec *spec, size_t nspec,
                   char *err, size_t errsz)
{
    memset(a, 0, sizeof *a);
    bool only_positional = false;
    for (int i = 0; i < argc; i++) {
        const char *arg = argv[i];
        if (!only_positional && strcmp(arg, "--") == 0) {
            only_positional = true;
            continue;
        }
        if (only_positional || strncmp(arg, "--", 2) != 0 || arg[2] == '\0') {
            if (a->npos == WT_ARGS_MAX) {
                snprintf(err, errsz, "too many arguments");
                return false;
            }
            a->pos[a->npos++] = arg;
            continue;
        }
        const wt_optspec *o = NULL;
        for (size_t k = 0; k < nspec; k++) {
            if (strcmp(spec[k].name, arg + 2) == 0) {
                o = &spec[k];
                break;
            }
        }
        if (!o) {
            snprintf(err, errsz, "unknown option %s", arg);
            return false;
        }
        if (a->nopts == WT_ARGS_MAX) {
            snprintf(err, errsz, "too many options");
            return false;
        }
        const char *val = NULL;
        if (o->takes_value) {
            if (i + 1 >= argc) {
                snprintf(err, errsz, "option %s needs a value", arg);
                return false;
            }
            val = argv[++i];
        }
        a->keys[a->nopts] = o->name;
        a->vals[a->nopts++] = val;
    }
    return true;
}

const char *wt_args_get(const wt_args *a, const char *name)
{
    const char *v = NULL;
    for (size_t i = 0; i < a->nopts; i++) {
        if (strcmp(a->keys[i], name) == 0)
            v = a->vals[i]; /* last one wins */
    }
    return v;
}

bool wt_args_has(const wt_args *a, const char *name)
{
    for (size_t i = 0; i < a->nopts; i++) {
        if (strcmp(a->keys[i], name) == 0)
            return true;
    }
    return false;
}
