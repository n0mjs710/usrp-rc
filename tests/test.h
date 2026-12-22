#pragma once

/* The tests' one way to check and report: a line for each check, "  ok   - what" or
 * "  FAIL - what", and at the end a summary line, whose result main() returns. */

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>

static int t_failed;

/* `what` is a printf format. Returns ok. */
__attribute__((format(printf, 2, 3), unused))
static bool check(bool ok, const char *what, ...)
{
    va_list ap;
    va_start(ap, what);
    printf("  %s - ", ok ? "ok  " : "FAIL");
    vprintf(what, ap);
    printf("\n");
    va_end(ap);
    if (!ok)
        t_failed++;
    return ok;
}

__attribute__((unused))
static int test_done(const char *name)
{
    if (t_failed)
        printf("\n==== %s: %d check(s) FAILED ====\n", name, t_failed);
    else
        printf("\n==== %s: all checks passed ====\n", name);
    return t_failed != 0;
}
