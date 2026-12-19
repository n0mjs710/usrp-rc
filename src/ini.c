#include "ini.h"
#include "log.h"
#include "util.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Problems are counted rather than returned so that one pass reports all of
 * them -- fixing a config shouldn't take one restart per typo. */
int         ini_errors;
int         ini_line;   /* line the current error refers to; 0 = none */
const char *ini_file;   /* set while reading the tone catalog, so errors say which file */

void ini_err(const char *fmt, ...)
{
    LOGE("config: ");
    if (ini_file)
        LOGE("%s ", ini_file);
    if (ini_line)
        LOGE("line %d: ", ini_line);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    ini_errors++;
}

static size_t edit_distance(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);
    size_t row[65];
    if (la > 64 || lb > 64)
        return (size_t)-1;
    for (size_t j = 0; j <= lb; j++)
        row[j] = j;
    for (size_t i = 1; i <= la; i++) {
        size_t diag = row[0];
        row[0] = i;
        for (size_t j = 1; j <= lb; j++) {
            size_t up = row[j];
            size_t sub = diag + (tolower((unsigned char)a[i - 1]) != tolower((unsigned char)b[j - 1]));
            size_t best = sub;
            if (up + 1 < best)         best = up + 1;
            if (row[j - 1] + 1 < best) best = row[j - 1] + 1;
            row[j] = best;
            diag = up;
        }
    }
    return row[lb];
}

static bool looks_like(const char *typed, const char *known)
{
    size_t d = edit_distance(typed, known);
    size_t len = strlen(known);
    return d <= 2 && d < len && d < strlen(typed);
}

/* Is typed a better match for known than the current best? */
bool ini_closer(const char *typed, const char *known, const char *best)
{
    return looks_like(typed, known) && (!best || edit_distance(typed, known) < edit_distance(typed, best));
}

const char *ini_closest(const char *typed, const char *const *known)
{
    const char *best = NULL;
    for (int i = 0; known[i]; i++)
        if (ini_closer(typed, known[i], best))
            best = known[i];
    return best;
}

void ini_free(ini_t *es)
{
    for (int i = 0; i < es->n; i++) {
        free(es->v[i].key);
        free(es->v[i].value);
    }
    free(es->v);
    memset(es, 0, sizeof(*es));
}

const ini_entry_t *ini_find(const ini_t *es, const char *section, const char *key)
{
    for (int i = 0; i < es->n; i++)
        if (strcmp(es->v[i].section, section) == 0 && strcmp(es->v[i].key, key) == 0)
            return &es->v[i];
    return NULL;
}

/* Trim in place; returns the start of the trimmed text. */
char *ini_trim(char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1]))
        *--end = '\0';
    return s;
}

/* '#' starts a comment at the start of a line or after whitespace. It isn't a
 * Morse character or part of any name, so this can't eat real content. */
static void strip_comment(char *s)
{
    for (char *p = s; *p; p++) {
        if (*p == '#' && (p == s || isspace((unsigned char)p[-1]))) {
            *p = '\0';
            return;
        }
    }
}

static void read_section_header(char *line, const char *const *sections, char *section,
                                size_t sectionsz, bool *skipping)
{
    size_t len = strlen(line);
    if (line[len - 1] != ']') {
        ini_err("expected [section]: %s\n", line);
        *skipping = true;
        return;
    }
    line[len - 1] = '\0';
    char *name = ini_trim(line + 1);

    for (int i = 0; sections[i]; i++) {
        if (strcmp(sections[i], name) == 0) {
            snprintf(section, sectionsz, "%s", name);
            *skipping = false;
            return;
        }
    }

    /* Don't also report every key under it. */
    *skipping = true;
    const char *hint = ini_closest(name, sections);
    if (hint)
        ini_err("[%s]: unknown section (did you mean [%s]?)\n", name, hint);
    else
        ini_err("[%s]: unknown section\n", name);
}

int ini_read(const char *path, const char *const *sections, ini_t *es)
{
    FILE *fp = fopen(path, "r");
    if (!fp)
        return -1;

    char   *buf = NULL;
    size_t  bufsz = 0;
    int     lineno = 0;
    char    section[16] = "";
    bool    skipping = false;

    while (getline(&buf, &bufsz, fp) != -1) {
        ini_line = ++lineno;
        strip_comment(buf);
        char *line = ini_trim(buf);
        if (!line[0])
            continue;

        if (line[0] == '[') {
            read_section_header(line, sections, section, sizeof(section), &skipping);
            continue;
        }
        if (skipping)
            continue;

        char *eq = strchr(line, '=');
        if (!eq) {
            ini_err("expected key = value: %s\n", line);
            continue;
        }
        *eq = '\0';
        char *key = ini_trim(line);
        char *value = ini_trim(eq + 1);

        if (!key[0] || strcspn(key, " \t") != strlen(key)) {
            ini_err("'%s' is not a valid setting name\n", key);
            continue;
        }
        size_t vlen = strlen(value);
        if (vlen >= 2 && value[0] == '"' && value[vlen - 1] == '"') {
            ini_err("%s: values don't take quotes\n", key);
            continue;
        }
        const ini_entry_t *dup = ini_find(es, section, key);
        if (dup) {
            ini_err("%s: already set on line %d\n", key, dup->line);
            continue;
        }

        if (es->n >= es->cap) {
            es->cap = es->cap ? es->cap * 2 : 128;
            es->v = xrealloc(es->v, (size_t)es->cap * sizeof(ini_entry_t));
        }
        ini_entry_t *e = &es->v[es->n++];
        e->line = lineno;
        snprintf(e->section, sizeof(e->section), "%s", section);
        e->key = strdup(key);
        e->value = strdup(value);
    }

    free(buf);
    fclose(fp);
    ini_line = 0;
    return 0;
}
