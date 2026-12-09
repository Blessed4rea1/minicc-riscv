#include "minicc.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static const char *g_filename = "<input>";
static const char *g_source = "";

void diag_init(const char *filename, const char *source) {
    g_filename = filename;
    g_source = source;
}

/* Print the offending source line with a caret under the column, clang-style. */
static void show_line(SrcLoc loc) {
    const char *p = g_source;
    for (int l = 1; l < loc.line && *p; p++)
        if (*p == '\n') l++;
    const char *end = strchr(p, '\n');
    int n = end ? (int)(end - p) : (int)strlen(p);
    fprintf(stderr, "%5d | %.*s\n      | ", loc.line, n, p);
    for (int i = 1; i < loc.col; i++) fputc(p[i - 1] == '\t' ? '\t' : ' ', stderr);
    fprintf(stderr, "^\n");
}

_Noreturn void error_at(SrcLoc loc, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "%s:%d:%d: error: ", g_filename, loc.line, loc.col);
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    if (loc.line > 0) show_line(loc);
    exit(1);
}

_Noreturn void fatal(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "minicc: fatal: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(1);
}

void *xcalloc(size_t n, size_t size) {
    void *p = calloc(n, size);
    if (!p) fatal("out of memory");
    return p;
}

char *xstrndup(const char *s, size_t n) {
    char *p = xcalloc(1, n + 1);
    memcpy(p, s, n);
    return p;
}
