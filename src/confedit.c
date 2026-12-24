#include "confedit.h"
#include "config.h"
#include "crx.h"
#include "ini.h"
#include "log.h"
#include "message.h"
#include "util.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

typedef struct {
    char  section[16];
    char *key;
    char *value;      /* NULL = deleted */
} edit_t;

typedef struct {
    char *text;       /* without "config: line N: " and the newline */
    int   line;
    bool  missing;    /* a name that nothing defines yet */
    bool  warning;
} problem_t;

typedef struct {
    problem_t *v;
    int        n, errors;
} problems_t;

/* One line of the changes list. */
typedef struct {
    char  section[16];
    char *key, *was, *now;   /* NULL = not in the file */
    bool  restart;
} change_t;

typedef struct {
    change_t *v;
    int       n;
} changes_t;

typedef enum { ST_MENU, ST_EDIT, ST_COMMENT, ST_RESTART, ST_EXIT, ST_WAIT } state_t;

struct confedit {
    ce_io_t        io;
    vocab_cache_t *vocab;
    const char    *read_only;
    bool           superuser;

    char   *stored;      /* as last read or saved */
    char   *start;       /* what the edits are on: stored, a version or a trial */
    edit_t *edit;
    int     nedits;
    char   *text;        /* start with the edits: the working copy */

    config_t  *cfg;      /* text, parsed: the names for completion */
    problems_t problems; /* of text */
    bool       checked;  /* the user has seen them */

    char    section[16]; /* the menu we are in */
    bool    defaults;    /* the menus show the settings that the file does not have */
    state_t state;
    char   *key;         /* ST_EDIT */
    char   *fill;
    int     try_s;       /* ST_COMMENT: commit confirmed; 0 = commit */
    ce_apply_t asked;    /* ST_WAIT */
    uint64_t trial_until;
    char    *tabbed;     /* the line at the last Tab: the same again shows all */
};

/* ── text ───────────────────────────────────────────────────────────────── */

typedef struct {
    char  *s;
    size_t n, cap;
} buf_t;

static void put(buf_t *b, const char *s, size_t n)
{
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2;
        b->s = xrealloc(b->s, b->cap);
    }
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = '\0';
}
static void puts_(buf_t *b, const char *s) { put(b, s, strlen(s)); }

static char *copy(const char *s)
{
    size_t n = strlen(s) + 1;
    return memcpy(xrealloc(NULL, n), s, n);
}

/* Where the parts of a line are. */
typedef struct {
    enum { L_BLANK, L_COMMENT, L_HEADER, L_ITEM, L_OTHER } kind;
    const char *s;
    size_t len;                /* without the newline */
    size_t name, name_len;     /* of the section or the item */
    size_t eq;                 /* the '=' */
    size_t value, value_end;
} line_t;

static bool blank(char c) { return c == ' ' || c == '\t' || c == '\r'; }

static line_t scan(const char *s, size_t len)
{
    line_t l = {.s = s, .len = len};
    size_t i = 0, end = 0;
    while (i < len && blank(s[i]))
        i++;
    if (i == len)
        return l;
    if (s[i] == '#') {
        l.kind = L_COMMENT;
        return l;
    }
    while (end < len && !(s[end] == '#' && end && blank(s[end - 1])))
        end++;
    while (end > i && blank(s[end - 1]))
        end--;
    l.kind = L_OTHER;
    if (s[i] == '[') {
        if (s[end - 1] != ']')
            return l;
        size_t a = i + 1, b = end - 1;
        while (a < b && blank(s[a])) a++;
        while (b > a && blank(s[b - 1])) b--;
        l.kind = L_HEADER;
        l.name = a;
        l.name_len = b - a;
        return l;
    }
    const char *eq = memchr(s + i, '=', end - i);
    if (!eq)
        return l;
    l.kind = L_ITEM;
    l.eq = (size_t)(eq - s);
    l.name = i;
    size_t b = l.eq;
    while (b > i && blank(s[b - 1])) b--;
    l.name_len = b - i;
    l.value = l.eq + 1;
    while (l.value < end && blank(s[l.value])) l.value++;
    l.value_end = end > l.value ? end : l.value;
    return l;
}

static bool named(const line_t *l, const char *name)
{
    return strlen(name) == l->name_len && memcmp(l->s + l->name, name, l->name_len) == 0;
}

/* A new line for the item, its '=' under the one of the item before it. */
static void put_item(buf_t *out, const char *key, const char *value, const line_t *before)
{
    size_t col = strlen(key) + 1;
    puts_(out, key);
    if (before && before->name == 0 && before->eq > col && before->eq < 40)
        for (; col < before->eq; col++)
            puts_(out, " ");
    puts_(out, value[0] ? " = " : " =");
    puts_(out, value);
    puts_(out, "\n");
}

char *ce_set_item(const char *text, const char *section, const char *key, const char *value)
{
    int n = 0, cap = 0;
    line_t *line = NULL;
    for (const char *p = text; *p;) {
        size_t len = strcspn(p, "\n");
        if (n == cap)
            line = xrealloc(line, (size_t)(cap = cap ? cap * 2 : 256) * sizeof(*line));
        line[n++] = scan(p, len);
        p += len + (p[len] == '\n');
    }

    /* The item, or the end of its section: the last one, if there are two of a name. */
    int at = -1, from = section[0] ? -1 : 0, to = -1;
    bool in = !section[0];
    for (int i = 0; i < n; i++) {
        if (line[i].kind == L_HEADER) {
            if (in)
                to = i;
            in = named(&line[i], section);
            if (in) {
                from = i + 1;
                to = -1;
            }
        } else if (in && at < 0 && line[i].kind == L_ITEM && named(&line[i], key)) {
            at = i;
        }
    }
    const line_t *before = NULL;
    if (from >= 0 && to < 0)
        to = n;
    if (at < 0 && from >= 0) {
        int end = to;
        if (end < n) {   /* a comment block on the next header, after a blank line, is its own */
            int c = end;
            while (c > from && line[c - 1].kind == L_COMMENT)
                c--;
            if (c > from && line[c - 1].kind == L_BLANK)
                end = c;
        }
        while (end > from && line[end - 1].kind == L_BLANK)
            end--;
        to = end;
        for (int i = from; i < end; i++)
            if (line[i].kind == L_ITEM)
                before = &line[i];
    }

    buf_t out = {0};
    puts_(&out, "");
    for (int i = 0; i <= n; i++) {
        if (at < 0 && from >= 0 && i == to && value) {
            if (out.n && out.s[out.n - 1] != '\n')
                puts_(&out, "\n");
            put_item(&out, key, value, before);
        }
        if (i == n)
            break;
        const line_t *l = &line[i];
        size_t whole = l->len + (l->s[l->len] == '\n');
        if (i != at) {
            put(&out, l->s, whole);
        } else if (value) {
            put(&out, l->s, l->value > l->eq + 1 ? l->value : l->eq + 1);
            if (l->value == l->eq + 1 && l->value == l->value_end && value[0])
                puts_(&out, " ");
            puts_(&out, value);
            if (l->value_end < l->len && l->value_end == l->value && !blank(l->s[l->value - 1]))
                puts_(&out, " ");
            if (value[0] && l->value == l->value_end && l->value < l->len)
                puts_(&out, "  ");   /* a comment after what was empty */
            put(&out, l->s + l->value_end, whole - l->value_end);
        }
    }
    if (from < 0 && value) {
        if (out.n && out.s[out.n - 1] != '\n')
            puts_(&out, "\n");
        if (out.n)
            puts_(&out, "\n");
        puts_(&out, "[");
        puts_(&out, section);
        puts_(&out, "]\n");
        put_item(&out, key, value, NULL);
    }
    free(line);
    return out.s;
}

/* ── output ─────────────────────────────────────────────────────────────── */

static void say(confedit_t *e, ce_style_t style, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void say(confedit_t *e, ce_style_t style, const char *fmt, ...)
{
    char line[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    e->io.out(e->io.arg, style, line);
}

/* ── the working copy ───────────────────────────────────────────────────── */

static void nothing(void *arg, log_level_t level, const char *text)
{
    (void)arg;
    (void)level;
    (void)text;
}

static ini_t items_of(const char *text)
{
    ini_t es = {0};
    log_capture(nothing, NULL);
    ini_parse(text, config_sections(), &es);
    log_capture(NULL, NULL);
    return es;
}

static void problem(void *arg, log_level_t level, const char *text)
{
    problems_t *p = arg;
    if (level > LOG_LEVEL_WARN)
        return;
    problem_t q = {.missing = ini_missing, .warning = level == LOG_LEVEL_WARN};
    if (strncmp(text, "config: ", 8) == 0)
        text += 8;
    int used = 0;
    if (sscanf(text, "line %d: %n", &q.line, &used) == 1 && used)
        text += used;
    q.text = copy(text);
    q.text[strcspn(q.text, "\n")] = '\0';
    p->v = xrealloc(p->v, (size_t)(p->n + 1) * sizeof(*p->v));
    p->v[p->n++] = q;
    p->errors += !q.warning;
}

static void problems_free(problems_t *p)
{
    for (int i = 0; i < p->n; i++)
        free(p->v[i].text);
    free(p->v);
    *p = (problems_t){0};
}

/* All that usrp-rc checks before it starts. cfg is left as parsed. */
static problems_t check_text(confedit_t *e, const char *text)
{
    problems_t p = {0};
    config_free(e->cfg);
    log_capture(problem, &p);
    config_parse(e->cfg, text);
    if (message_validate(e->cfg, e->vocab) == 0)
        message_check_macros(e->cfg, e->vocab);
    log_capture(NULL, NULL);
    return p;
}

static bool known(const problems_t *p, const char *text)
{
    for (int i = 0; i < p->n; i++)
        if (strcmp(p->v[i].text, text) == 0)
            return true;
    return false;
}

static const char *value_in(const ini_t *es, const char *section, const char *key)
{
    const ini_entry_t *x = ini_find(es, section, key);
    return x ? x->value : NULL;
}

static bool same(const char *a, const char *b)
{
    return a == b || (a && b && strcmp(a, b) == 0);
}

static void drop_edit(confedit_t *e, int i)
{
    free(e->edit[i].key);
    free(e->edit[i].value);
    memmove(&e->edit[i], &e->edit[i + 1], (size_t)(--e->nedits - i) * sizeof(e->edit[0]));
}

static int find_edit(const confedit_t *e, const char *section, const char *key)
{
    for (int i = 0; i < e->nedits; i++)
        if (strcmp(e->edit[i].section, section) == 0 && strcmp(e->edit[i].key, key) == 0)
            return i;
    return -1;
}

/* The working copy from start and the edits, and what is wrong with it. An edit that
 * changes nothing any more goes. */
static void build(confedit_t *e)
{
    ini_t es = items_of(e->start);
    for (int i = e->nedits - 1; i >= 0; i--)
        if (same(value_in(&es, e->edit[i].section, e->edit[i].key), e->edit[i].value))
            drop_edit(e, i);
    ini_free(&es);

    free(e->text);
    e->text = copy(e->start);
    for (int i = 0; i < e->nedits; i++) {
        char *next = ce_set_item(e->text, e->edit[i].section, e->edit[i].key, e->edit[i].value);
        free(e->text);
        e->text = next;
    }
    problems_free(&e->problems);
    e->problems = check_text(e, e->text);
    e->checked = false;
}

static void set_edit(confedit_t *e, const char *section, const char *key, const char *value)
{
    int i = find_edit(e, section, key);
    if (i < 0) {
        e->edit = xrealloc(e->edit, (size_t)(e->nedits + 1) * sizeof(e->edit[0]));
        i = e->nedits++;
        snprintf(e->edit[i].section, sizeof(e->edit[i].section), "%s", section);
        e->edit[i].key = copy(key);
    } else {
        free(e->edit[i].value);
    }
    e->edit[i].value = value ? copy(value) : NULL;
}

static void set_start(confedit_t *e, const char *text)
{
    while (e->nedits)
        drop_edit(e, e->nedits - 1);
    char *t = copy(text);
    free(e->start);
    e->start = t;
    build(e);
}

bool ce_defaults(const confedit_t *e) { return e->defaults; }

bool ce_changed(const confedit_t *e)
{
    return strcmp(e->stored, e->text) != 0;
}

/* ── the settings table ─────────────────────────────────────────────────── */

static bool setting(const char *section, const char *key, config_setting_info_t *out)
{
    for (size_t i = 0; config_setting_info(i, out); i++)
        if (strcmp(out->section, section) == 0 && strcmp(out->key, key) == 0)
            return true;
    return false;
}

static bool is_section(const char *name)
{
    for (int i = 0; config_sections()[i]; i++)
        if (strcmp(config_sections()[i], name) == 0)
            return true;
    return false;
}

/* Sections whose items the user names. */
static bool named_items(const char *section)
{
    static const char *const S[] = {"messages", "macros", "schedule", "external", "link_ct", "dtmf", NULL};
    for (int i = 0; S[i]; i++)
        if (strcmp(section, S[i]) == 0)
            return true;
    return false;
}

/* Item i of a section, from 0: every setting, then what else the text has there. */
static bool item(const confedit_t *e, const ini_t *es, int i, const char **key, const char **value,
                 const char **def)
{
    config_setting_info_t f;
    *def = NULL;
    for (size_t k = 0; config_setting_info(k, &f); k++) {
        if (strcmp(f.section, e->section) != 0 || i-- > 0)
            continue;
        *key = f.key;
        *value = value_in(es, f.section, f.key);
        *def = f.def ? f.def : "";
        return true;
    }
    for (int k = 0; k < es->n; k++) {
        if (strcmp(es->v[k].section, e->section) != 0 || setting(e->section, es->v[k].key, &f) || i-- > 0)
            continue;
        *key = es->v[k].key;
        *value = es->v[k].value;
        return true;
    }
    return false;
}

static const char *shown(const char *key, const char *value)
{
    return value[0] && strcmp(key, "passphrase") == 0 ? "(set)" : value;
}

static void show_menu(confedit_t *e)
{
    ini_t es = items_of(e->text);
    const char *key, *value, *def;
    int width = 0, n = 0, hidden = 0;
    bool tags = false;   /* a column for the settings that the file does not have */
    for (; item(e, &es, n, &key, &value, &def); n++) {
        if (!value && !e->defaults) {
            hidden++;
            continue;
        }
        if ((int)strlen(key) > width)
            width = (int)strlen(key);
        tags |= !value;
    }
    if (e->section[0])
        say(e, CE_HEAD, "[%s]", e->section);
    for (int i = 0; item(e, &es, i, &key, &value, &def); i++) {
        if (!value && !e->defaults)
            continue;   /* its number stays its own */
        const char *v = shown(key, value ? value : def);
        say(e, value && def ? CE_SET : CE_PLAIN, "%3d) %-*s  %s%s", i + 1, width, key,
            !tags ? "" : value ? "         " : CE_TAG_ON "default" CE_TAG_OFF "  ", v[0] ? v : "(empty)");
    }
    if (!n)
        say(e, CE_DIM, " nothing yet: add NAME");
    else if (hidden)
        say(e, CE_DIM, " %d %s, not in the file: defaults shows %s", hidden,
            hidden == 1 ? "setting at its default" : "settings at their defaults", hidden == 1 ? "it" : "them");
    ini_free(&es);
    if (e->section[0])
        return;
    char line[200] = "";
    say(e, CE_HEAD, "sections");
    for (int i = 0; config_sections()[i]; i++) {
        const char *s = config_sections()[i];
        if (strlen(line) + strlen(s) > 60) {
            say(e, CE_PLAIN, "%s", line);
            line[0] = '\0';
        }
        bool command = strcmp(s, "crx") == 0;
        snprintf(line + strlen(line), sizeof(line) - strlen(line), command ? "  [%s]" : "  %s", s);
    }
    say(e, CE_PLAIN, "%s", line);
}

/* ── changes ────────────────────────────────────────────────────────────── */

static void add_change(changes_t *c, const char *section, const char *key, const char *was, const char *now)
{
    change_t x = {.key = copy(key), .was = was ? copy(was) : NULL, .now = now ? copy(now) : NULL};
    snprintf(x.section, sizeof(x.section), "%s", section);
    config_setting_info_t f;
    x.restart = setting(section, key, &f) && f.restart;
    c->v = xrealloc(c->v, (size_t)(c->n + 1) * sizeof(*c->v));
    c->v[c->n++] = x;
}

static changes_t changes_of(const confedit_t *e)
{
    changes_t c = {0};
    ini_t was = items_of(e->stored), now = items_of(e->text);
    for (int s = -1; s < 0 || config_sections()[s]; s++) {
        const char *section = s < 0 ? "" : config_sections()[s];
        for (int i = 0; i < was.n; i++) {
            const ini_entry_t *x = &was.v[i];
            if (strcmp(x->section, section) == 0) {
                const char *v = value_in(&now, section, x->key);
                if (!same(x->value, v))
                    add_change(&c, section, x->key, x->value, v);
            }
        }
        for (int i = 0; i < now.n; i++)
            if (strcmp(now.v[i].section, section) == 0 && !value_in(&was, section, now.v[i].key))
                add_change(&c, section, now.v[i].key, NULL, now.v[i].value);
    }
    ini_free(&was);
    ini_free(&now);
    return c;
}

static void changes_free(changes_t *c)
{
    for (int i = 0; i < c->n; i++) {
        free(c->v[i].key);
        free(c->v[i].was);
        free(c->v[i].now);
    }
    free(c->v);
    *c = (changes_t){0};
}

static void show_changes(confedit_t *e)
{
    if (!ce_changed(e)) {
        say(e, CE_PLAIN, " no changes");
        return;
    }
    changes_t c = changes_of(e);
    const char *section = NULL;
    for (int i = 0; i < c.n; i++) {
        const change_t *x = &c.v[i];
        if (!section || strcmp(section, x->section) != 0) {
            section = x->section;
            if (section[0])
                say(e, CE_HEAD, "[%s]", section);
        }
        const char *restart = x->restart ? "   (needs a restart)" : "";
        config_setting_info_t f;
        bool is_setting = setting(x->section, x->key, &f);
        const char *def = is_setting && f.def ? f.def : "";
        const char *no_value = def[0] ? " (default)" : "(empty)";
        if (is_setting && strcmp(x->key, "passphrase") != 0)
            say(e, CE_PLAIN, "%3d) %s:  %s%s  ->  %s%s%s", i + 1, x->key, x->was ? x->was : def,
                x->was ? "" : no_value, x->now ? x->now : def, x->now ? "" : no_value, restart);
        else if (is_setting)
            say(e, CE_PLAIN, "%3d) %s:  changed%s", i + 1, x->key, restart);
        else if (!x->was)
            say(e, CE_PLAIN, "%3d) + %s = %s", i + 1, x->key, x->now);
        else if (!x->now)
            say(e, CE_PLAIN, "%3d) - %s = %s", i + 1, x->key, x->was);
        else {
            say(e, CE_PLAIN, "%3d) %s", i + 1, x->key);
            say(e, CE_PLAIN, "     was: %s", x->was);
            say(e, CE_PLAIN, "     now: %s", x->now);
        }
    }
    if (!c.n)
        say(e, CE_PLAIN, " only comments or the sequence of the lines are different");
    if (!e->checked)
        say(e, CE_DIM, " not checked");
    else if (e->problems.errors)
        say(e, CE_ERROR, " checked: %d error%s", e->problems.errors, e->problems.errors == 1 ? "" : "s");
    else
        say(e, CE_DIM, " checked: OK");
    changes_free(&c);
}

static bool check(confedit_t *e)
{
    for (int i = 0; i < e->problems.n; i++)
        say(e, e->problems.v[i].warning ? CE_NOTE : CE_ERROR, " %s%s",
            e->problems.v[i].warning ? "warning: " : "", e->problems.v[i].text);
    e->checked = true;
    if (e->problems.errors)
        say(e, CE_PLAIN, " %d error%s", e->problems.errors, e->problems.errors == 1 ? "" : "s");
    else
        say(e, CE_PLAIN, " OK");
    return !e->problems.errors;
}

/* ── editing one item ───────────────────────────────────────────────────── */

static void to_menu(confedit_t *e)
{
    e->state = ST_MENU;
    free(e->key);
    free(e->fill);
    e->key = e->fill = NULL;
}

static void refill(confedit_t *e, const char *s)
{
    char *t = copy(s);
    free(e->fill);
    e->fill = t;
}

static bool may_edit(confedit_t *e)
{
    if (e->read_only)
        say(e, CE_ERROR, " read only: %s", e->read_only);
    return !e->read_only;
}

static void edit_item(confedit_t *e, const char *key, const char *value)
{
    if (!may_edit(e))
        return;
    config_setting_info_t f;
    if (setting(e->section, key, &f)) {
        char about[400] = "";
        size_t n = 0;
        if (f.choices)
            for (int i = 0; f.choices[i] && n < sizeof(about); i++)
                n += (size_t)snprintf(about + n, sizeof(about) - n, "%s%s", i ? ", " : "", f.choices[i]);
        else if (f.number)
            n = (size_t)snprintf(about, sizeof(about), "%g to %g", f.min, f.max);
        else if (f.message)
            n = (size_t)snprintf(about, sizeof(about), "%s", f.list ? "message names, with commas" : "a message name");
        if (f.def && f.def[0] && n < sizeof(about))
            n += (size_t)snprintf(about + n, sizeof(about) - n, "%sdefault %s", n ? "; " : "", f.def);
        if (f.restart && n < sizeof(about))
            snprintf(about + n, sizeof(about) - n, "%sneeds a restart", n ? "; " : "");
        if (about[0])
            say(e, CE_DIM, " %s: %s", key, about);
        if (!value)
            value = f.def ? f.def : "";
    }
    to_menu(e);
    e->state = ST_EDIT;
    e->key = copy(key);
    refill(e, value ? value : "");
}

/* The value is refused for what is wrong with its own line. What is wrong elsewhere because
 * of it, and names that nothing defines yet, are only shown: other edits may be on the way. */
static void accept(confedit_t *e, const char *value)
{
    char *text = ce_set_item(e->text, e->section, e->key, value);
    ini_t es = items_of(text);
    const ini_entry_t *x = ini_find(&es, e->section, e->key);
    int line = x ? x->line : 0;
    bool kept = x && strcmp(x->value, value) == 0;   /* a '#' after a space starts a comment */
    ini_free(&es);

    problems_t p = check_text(e, text);
    bool refuse = !kept;
    if (!kept)
        say(e, CE_ERROR, " the file can't hold this: a # after a space, quotes, or a name with spaces");
    for (int i = 0; kept && i < p.n; i++)
        if (!p.v[i].warning && !p.v[i].missing && line && p.v[i].line == line) {
            say(e, CE_ERROR, " %s", p.v[i].text);
            refuse = true;
        }
    if (refuse) {
        refill(e, value);
        problems_free(&p);
        p = check_text(e, e->text);   /* cfg back to the working copy */
        problems_free(&p);
        free(text);
        return;
    }
    for (int i = 0; i < p.n; i++)
        if (!known(&e->problems, p.v[i].text))
            say(e, CE_NOTE, " note: %s", p.v[i].text);
    problems_free(&p);
    free(text);
    set_edit(e, e->section, e->key, value);
    to_menu(e);
    build(e);
}

/* ── commands ───────────────────────────────────────────────────────────── */

static const struct { const char *name, *help; } COMMANDS[] = {
    {"up",       "go up one level"},
    {"add",      "add NAME: a new item in this section"},
    {"delete",   "delete N: delete an item; a setting goes back to its default"},
    {"defaults", "show or hide the settings that are not in the file"},
    {"changes",  "show the changes that are not committed"},
    {"undo",     "undo N: cancel change N of that list"},
    {"check",    "examine the whole configuration, with the changes"},
    {"commit",   "check, save, and use it now"},
    {"commit confirmed", "commit confirmed SECONDS: use it, but go back if no commit follows in time"},
    {"revert",   "end commit confirmed now, and go back"},
    {"discard",  "cancel all changes"},
    {"versions", "show the earlier versions"},
    {"rollback", "rollback N: load version N, to commit"},
    {"crx",      "go to the control terminal; the changes wait here"},
    {"exit",     "stop"},
    {"help",     "this list; ? is the same"},
};
#define NCOMMANDS (int)(sizeof(COMMANDS) / sizeof(COMMANDS[0]))

/* The item a command means, by number or by name. */
static bool pick(confedit_t *e, const ini_t *es, const char *arg, const char **key, const char **value)
{
    const char *def;
    char *end;
    long n = strtol(arg, &end, 10);
    if (arg[0] && !*end)
        return n >= 1 && item(e, es, (int)n - 1, key, value, &def);
    for (int i = 0; item(e, es, i, key, value, &def); i++)
        if (strcmp(*key, arg) == 0)
            return true;
    return false;
}

static void when(long long t, char *out, size_t n)
{
    time_t tt = (time_t)t;
    struct tm tm;
    localtime_r(&tt, &tm);
    strftime(out, n, "%Y-%m-%d %H:%M", &tm);
}

static void show_versions(confedit_t *e)
{
    ce_version_t v;
    char t[32];
    const char *now = e->stored;
    ini_t es = items_of(now);
    const char *c = value_in(&es, "", "comment");
    say(e, CE_PLAIN, "  0) in the file now   %s", c ? c : "");
    ini_free(&es);
    int i = 1;
    for (; e->io.version(e->io.arg, i, &v); i++) {
        when(v.time, t, sizeof(t));
        say(e, CE_PLAIN, "%3d) %s  %s", i, t, v.comment);
    }
    if (i == 1)
        say(e, CE_DIM, " no earlier versions");
}

static void rollback(confedit_t *e, const char *arg)
{
    if (!may_edit(e))
        return;
    if (ce_changed(e)) {
        say(e, CE_ERROR, " there are changes: commit or discard them first");
        return;
    }
    char *text = atoi(arg) > 0 ? e->io.version_text(e->io.arg, atoi(arg)) : NULL;
    if (!text) {
        say(e, CE_ERROR, " rollback N: a number from versions");
        return;
    }
    set_start(e, text);
    free(text);
    show_changes(e);
    if (ce_changed(e))
        say(e, CE_PLAIN, " version %d is loaded. To use it: commit", atoi(arg));
}

static void undo(confedit_t *e, const char *arg)
{
    changes_t c = changes_of(e);
    int n = atoi(arg);
    if (n < 1 || n > c.n) {
        say(e, CE_ERROR, " undo N: a number from changes");
    } else {
        const change_t *x = &c.v[n - 1];
        set_edit(e, x->section, x->key, x->was);
        build(e);
        say(e, CE_PLAIN, " %s is as before", x->key);
    }
    changes_free(&c);
}

static void discard(confedit_t *e)
{
    char why[200] = "";
    char *text = e->io.read(e->io.arg, why, sizeof(why));
    if (text) {
        free(e->stored);
        e->stored = text;
    }
    set_start(e, e->stored);
    say(e, CE_PLAIN, " no changes");
}

static void begin_commit(confedit_t *e, const char *arg)
{
    if (!may_edit(e))
        return;
    int seconds = 0;
    if (arg[0]) {
        size_t w = strcspn(arg, " ");
        char *end;
        if (w > 9 || strncmp(arg, "confirmed", w) != 0
            || (seconds = (int)strtol(arg + w, &end, 10)) < CRX_TRY_MIN || seconds > CRX_TRY_MAX || *end) {
            say(e, CE_ERROR, " commit, or commit confirmed SECONDS, %d to %d", CRX_TRY_MIN, CRX_TRY_MAX);
            return;
        }
    }
    if (!ce_changed(e)) {
        say(e, CE_PLAIN, " no changes");
        return;
    }
    if (!check(e))
        return;
    show_changes(e);
    e->try_s = seconds;
    to_menu(e);
    e->state = ST_COMMENT;
    if (e->trial_until) {   /* its comment was given when the trial started */
        ini_t es = items_of(e->text);
        const char *c = value_in(&es, "", "comment");
        refill(e, c ? c : "");
        ini_free(&es);
    }
    say(e, CE_DIM, " Enter %s. Esc: do not.", seconds ? "puts it on trial" : "commits");
}

static void apply(confedit_t *e, ce_apply_t what, int seconds, const char *text)
{
    e->asked = what;
    if (e->io.apply(e->io.arg, what, seconds, text)) {
        e->state = ST_WAIT;
        return;
    }
    if (what == CE_USE)
        say(e, CE_NOTE, " saved. usrp-rc is not running with this file, so nothing else changed");
    else
        say(e, CE_ERROR, " usrp-rc is not running with this file");
}

static void commit(confedit_t *e, const char *comment)
{
    set_edit(e, "", "comment", comment[0] ? comment : NULL);
    char *before = copy(e->text);
    build(e);
    e->checked = true;
    if (e->problems.errors) {   /* only the comment is new */
        for (int i = 0; i < e->problems.n; i++)
            say(e, CE_ERROR, " %s", e->problems.v[i].text);
        free(e->text);
        e->text = before;
        refill(e, comment);
        return;
    }
    free(before);
    to_menu(e);

    if (e->try_s) {
        apply(e, CE_TRY, e->try_s, e->text);
        return;
    }
    char why[300] = "";
    char *now = e->io.read(e->io.arg, why, sizeof(why));
    if (now && strcmp(now, e->stored) != 0) {
        bool on_stored = strcmp(e->start, e->stored) == 0;
        free(e->stored);
        e->stored = now;
        if (on_stored) {
            free(e->start);
            e->start = copy(now);
        }
        build(e);
        say(e, CE_ERROR, " NOT committed: the file was changed by something else since it was read");
        say(e, CE_PLAIN, " your changes are kept, on top of the file as it is now: see changes, then commit");
        return;
    }
    free(now);
    if (!e->io.save(e->io.arg, e->text, why, sizeof(why))) {
        say(e, CE_ERROR, " NOT committed: %s", why);
        return;
    }
    free(e->stored);
    e->stored = copy(e->text);
    set_start(e, e->stored);
    e->checked = true;
    apply(e, CE_USE, 0, NULL);
}

static void go(confedit_t *e, const char *section)
{
    snprintf(e->section, sizeof(e->section), "%s", section);
    show_menu(e);
}

static ce_next_t command(confedit_t *e, char *line)
{
    char *arg = line + strcspn(line, " ");
    if (*arg)
        *arg++ = '\0';
    arg = ini_trim(arg);

    ini_t es = items_of(e->text);
    const char *key, *value;
    if (!line[0]) {
        show_menu(e);
    } else if (!arg[0] && isdigit((unsigned char)line[0])) {
        if (pick(e, &es, line, &key, &value))
            edit_item(e, key, value);
        else
            say(e, CE_ERROR, " no item %s", line);
    } else {
        /* A whole name first, then the start of one, if only one starts so. */
        const char *cmd = NULL, *section = NULL;
        bool is_item = false;
        int hits = 0;
        if (strcmp(line, "?") == 0)
            cmd = "help";
        if (strcmp(line, "..") == 0)
            cmd = "up";
        for (int i = 0; i < NCOMMANDS && !cmd; i++)
            if (strcmp(COMMANDS[i].name, line) == 0)
                cmd = COMMANDS[i].name;
        size_t len = strlen(line);
        if (line[0] == '[' && line[len - 1] == ']') {   /* [crx], as crx is a command */
            line[len - 1] = '\0';
            if (is_section(line + 1))
                section = line + 1;
            else
                line[len - 1] = ']';
        }
        if (!cmd && !section && !arg[0] && is_section(line))
            section = line;
        if (!cmd && !section && !arg[0])
            is_item = pick(e, &es, line, &key, &value);
        if (!cmd && !section && !is_item) {
            size_t n = strlen(line);
            for (int i = 0; i < NCOMMANDS; i++)
                if (!strchr(COMMANDS[i].name, ' ') && strncmp(COMMANDS[i].name, line, n) == 0) {
                    cmd = COMMANDS[i].name;
                    hits++;
                }
            for (int i = 0; !arg[0] && config_sections()[i]; i++)
                if (strcmp(config_sections()[i], "crx") != 0 && strncmp(config_sections()[i], line, n) == 0) {
                    section = config_sections()[i];
                    hits++;
                }
        }

        ce_next_t next = CE_STAY;
        if (hits > 1) {
            say(e, CE_ERROR, " '%s' can be more than one thing: Tab shows them", line);
        } else if (is_item) {
            edit_item(e, key, value);
        } else if (section) {
            go(e, section);
        } else if (!cmd) {
            say(e, CE_ERROR, " '%s': not a command, a section or an item here. ? shows the commands", line);
        } else if (strcmp(cmd, "help") == 0) {
            for (int i = 0; i < NCOMMANDS; i++)
                say(e, CE_PLAIN, "  %-17s %s", COMMANDS[i].name, COMMANDS[i].help);
            say(e, CE_PLAIN, "  %-17s %s", "a section", "go there, from anywhere");
            say(e, CE_PLAIN, "  %-17s %s", "a number", "edit that item; its name does the same");
            say(e, CE_PLAIN, "  %-17s %s", "Enter", "show this menu again");
        } else if (strcmp(cmd, "up") == 0) {
            go(e, "");
        } else if (strcmp(cmd, "defaults") == 0) {
            e->defaults = !e->defaults;
            show_menu(e);
        } else if (strcmp(cmd, "changes") == 0) {
            show_changes(e);
        } else if (strcmp(cmd, "check") == 0) {
            check(e);
        } else if (strcmp(cmd, "commit") == 0) {
            begin_commit(e, arg);
        } else if (strcmp(cmd, "revert") == 0) {
            if (e->trial_until)
                apply(e, CE_REVERT, 0, NULL);
            else
                say(e, CE_ERROR, " nothing is on trial. To cancel changes: discard");
        } else if (strcmp(cmd, "discard") == 0) {
            discard(e);
        } else if (strcmp(cmd, "undo") == 0) {
            undo(e, arg);
        } else if (strcmp(cmd, "versions") == 0) {
            show_versions(e);
        } else if (strcmp(cmd, "rollback") == 0) {
            rollback(e, arg);
        } else if (strcmp(cmd, "crx") == 0) {
            next = CE_CRX;
        } else if (strcmp(cmd, "exit") == 0) {
            if (ce_changed(e) && !e->read_only)
                e->state = ST_EXIT;
            else
                next = CE_EXIT;
        } else if (strcmp(cmd, "add") == 0) {
            if (!arg[0] || strpbrk(arg, " \t=#["))
                say(e, CE_ERROR, " add NAME: one word");
            else if (pick(e, &es, arg, &key, &value) && value)
                say(e, CE_ERROR, " %s is there already", arg);
            else if (!named_items(e->section) && !pick(e, &es, arg, &key, &value))
                say(e, CE_ERROR, " %s", e->section[0] ? "this section has only the settings it shows"
                                                      : "go to a section first");
            else
                edit_item(e, arg, NULL);
        } else if (strcmp(cmd, "delete") == 0) {
            if (!pick(e, &es, arg, &key, &value)) {
                say(e, CE_ERROR, " delete N: a number or a name from this menu");
            } else if (!value) {
                say(e, CE_PLAIN, " %s has its default already", key);
            } else if (may_edit(e)) {
                problems_t was = e->problems;
                e->problems = (problems_t){0};
                set_edit(e, e->section, key, NULL);
                build(e);
                say(e, CE_PLAIN, " %s deleted", key);
                for (int i = 0; i < e->problems.n; i++)
                    if (!known(&was, e->problems.v[i].text))
                        say(e, CE_NOTE, " note: %s", e->problems.v[i].text);
                problems_free(&was);
            }
        }
        ini_free(&es);
        return next;
    }
    ini_free(&es);
    return CE_STAY;
}

static bool yes(const char *s) { return s[0] == 'y' || s[0] == 'Y'; }

ce_next_t ce_enter(confedit_t *e, const char *typed)
{
    char *line_ = copy(typed), *line = ini_trim(line_);
    ce_next_t next = CE_STAY;
    switch (e->state) {
    case ST_MENU:
        next = command(e, line);
        break;
    case ST_EDIT:
        accept(e, line);
        break;
    case ST_COMMENT:
        commit(e, line);
        break;
    case ST_RESTART:
        to_menu(e);
        if (yes(line))
            apply(e, CE_RESTART, 0, NULL);
        else
            say(e, CE_NOTE, " they wait for the next restart");
        break;
    case ST_EXIT:
        to_menu(e);
        next = yes(line) ? CE_EXIT : CE_STAY;
        break;
    case ST_WAIT:
        break;
    }
    free(line_);
    return next;
}

void ce_cancel(confedit_t *e)
{
    if (e->state == ST_MENU || e->state == ST_WAIT)
        return;
    say(e, CE_DIM, e->state == ST_COMMENT ? " not committed" : e->state == ST_EDIT ? " no change" : " no");
    to_menu(e);
}

void ce_prompt(const confedit_t *e, uint64_t now, char *out, size_t n)
{
    char mark[48] = "";
    if (e->read_only)
        snprintf(mark, sizeof(mark), "(RO)");
    else if (e->trial_until) {
        unsigned s = e->trial_until > now ? (unsigned)((e->trial_until - now + 999) / 1000) : 0;
        snprintf(mark, sizeof(mark), "(%sTRIAL %u:%02u)", e->superuser ? "SU " : "", s / 60, s % 60);
    } else if (e->superuser)
        snprintf(mark, sizeof(mark), "(SU)");

    switch (e->state) {
    case ST_EDIT:    snprintf(out, n, " %s = ", e->key); break;
    case ST_COMMENT: snprintf(out, n, " comment: "); break;
    case ST_RESTART: snprintf(out, n, " restart now? y/n "); break;
    case ST_EXIT:    snprintf(out, n, " stop, and lose the changes? y/n "); break;
    case ST_WAIT:    snprintf(out, n, " wait... "); break;
    case ST_MENU:
        snprintf(out, n, "config%s%s%s%s> ", mark, e->section[0] ? " " : "", e->section, ce_changed(e) ? "*" : "");
        break;
    }
}

const char *ce_fill(const confedit_t *e) { return e->fill ? e->fill : ""; }

/* ── completion ─────────────────────────────────────────────────────────── */

typedef struct {
    char       *s;
    const char *group;   /* a heading, or NULL */
    int         order;   /* of the group */
} match_t;

typedef struct {
    const char *prefix;
    size_t      n;
    bool        any_case;
    const char *group;   /* of what is offered next */
    int         order;
    match_t    *v;
    int         count;
} matches_t;

static void group(matches_t *m, const char *name)
{
    m->group = name;
    m->order++;
}

static void offer(matches_t *m, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void offer(matches_t *m, const char *fmt, ...)
{
    char s[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof(s), fmt, ap);
    va_end(ap);
    if ((m->any_case ? strncasecmp(s, m->prefix, m->n) : strncmp(s, m->prefix, m->n)) != 0)
        return;
    for (int i = 0; i < m->count; i++)
        if (strcmp(m->v[i].s, s) == 0)
            return;
    m->v = xrealloc(m->v, (size_t)(m->count + 1) * sizeof(*m->v));
    m->v[m->count++] = (match_t){copy(s), m->group, m->order};
}

static void offer_messages(matches_t *m, const confedit_t *e, const char *before, const char *after)
{
    bool itself = strcmp(e->section, "messages") == 0;
    for (int i = 0; i < e->cfg->nmessages; i++)
        if (!itself || strcmp(e->cfg->messages[i].name, e->key) != 0)
            offer(m, "%s%s%s", before, e->cfg->messages[i].name, after);
}

/* line up to the word, which starts at `at`. Fills m. Returns where the word starts: after
 * a '=' or ',' inside it, where the parts are names of their own. */
static size_t offers(const confedit_t *e, const char *line, size_t at, size_t pos, matches_t *m)
{
#define FROM(start) do { m->prefix = line + (start); m->n = pos - (start); } while (0)
    const char *word = line + at;
    size_t eq = strcspn(word, "="), start = at;
    config_setting_info_t f;

    if (e->state == ST_MENU) {
        FROM(at);
        size_t w = strcspn(line, " ");
        if (at == strspn(line, " ")) {
            for (int i = 0; i < NCOMMANDS; i++)
                if (!strchr(COMMANDS[i].name, ' '))
                    offer(m, "%s", COMMANDS[i].name);
            for (int i = 0; config_sections()[i]; i++)
                offer(m, "%s", config_sections()[i]);
        } else if (strncmp(line, "commit", w) == 0) {
            offer(m, "confirmed");
            return at;
        } else if (strncmp(line, "delete", w) != 0) {
            return at;
        }
        ini_t es = items_of(e->text);
        const char *key, *value, *def;
        for (int i = 0; item(e, &es, i, &key, &value, &def); i++)
            offer(m, "%s", key);
        ini_free(&es);
        return at;
    }
    if (e->state != ST_EDIT)
        return at;

    if (strcmp(e->section, "messages") == 0) {
        size_t seg = at;
        while (seg > 0 && line[seg - 1] != '|')
            seg--;
        while (line[seg] == ' ')
            seg++;
        size_t type = seg + strcspn(line + seg, ":|");
        if (type >= at) {
            FROM(at);
            offer(m, "voice:");
            offer(m, "cw:");
            offer(m, "tone:");
            offer(m, "dtmf:");
        } else if (strncmp(line + seg, "cw:", 3) == 0) {
            FROM(at);
            offer(m, "{call}");
        } else if (strncmp(line + seg, "voice:", 6) == 0) {
            m->any_case = true;
            FROM(at);
            group(m, "variables");
            offer(m, "{call}");
            for (size_t i = 0; config_voice_variable(i); i++)
                offer(m, "%s", config_voice_variable(i));
            for (int i = 0; i < e->cfg->external.nproducers; i++)
                offer(m, "{%s.", e->cfg->external.producers[i].name);
            group(m, "messages");
            offer_messages(m, e, "{msg:", "}");
            group(m, "site clips");
            const char *name;
            for (int i = 0; (name = vocab_site_name(e->vocab, i)); i++)
                offer(m, "%s", name);
            group(m, "stock words");
            for (int i = 0; i < WORDS_N; i++)
                offer(m, "%s", WORDS[i].name);
        }
        return at;
    }

    if (strcmp(e->section, "macros") == 0) {
        if (at + eq >= pos) {
            FROM(at);
            offer(m, "id=");
            offer(m, "link=");
            offer(m, "announce=");
            offer(m, "stats=reset");
            for (size_t i = 0; config_setting_info(i, &f); i++)
                if (f.in_macro)
                    offer(m, "%s=", f.key);
            return at;
        }
        char key[64];
        size_t n = eq;
        while (n && (word[n - 1] == '+' || word[n - 1] == '-'))
            n--;
        snprintf(key, sizeof(key), "%.*s", (int)n, word);
        char *dot = strchr(key, '.');
        start = at + eq + 1;
        for (size_t i = start; i < pos; i++)
            if (line[i] == ',')
                start = i + 1;
        FROM(start);
        if (strcmp(key, "announce") == 0)
            offer_messages(m, e, "", "");
        else if (strcmp(key, "link") == 0)
            for (int i = 0; i < 3; i++)
                offer(m, "%s", config_link_mode_name((link_mode_t)i));
        else
            for (size_t i = 0; config_setting_info(i, &f); i++) {
                if (strcmp(f.key, dot ? dot + 1 : key) != 0 || !f.in_macro)
                    continue;
                for (int k = 0; f.choices && f.choices[k]; k++)
                    offer(m, "%s", f.choices[k]);
                if (f.message)
                    offer_messages(m, e, "", "");
            }
        return start;
    }

    if (strcmp(e->section, "schedule") == 0) {
        if (strncmp(word, "announce=", 9) == 0 && pos >= at + 9) {
            FROM(at + 9);
            offer_messages(m, e, "", "");
            return at + 9;
        }
        FROM(at);
        if (at == strspn(line, " "))
            offer(m, "once");
        if (!strpbrk(line, ":")) {
            static const char *const DAYS[] = {"daily", "weekdays", "weekends", "sun", "mon", "tue", "wed", "thu",
                                               "fri", "sat", "last-day", NULL};
            for (int i = 0; DAYS[i]; i++)
                offer(m, "%s", DAYS[i]);
        }
        for (int i = 0; i < e->cfg->external.nproducers; i++)
            offer(m, "{%s.", e->cfg->external.producers[i].name);
        for (int i = 0; i < e->cfg->nmacros; i++)
            offer(m, "%s", e->cfg->macros[i].name);
        offer(m, "announce=");
        return at;
    }

    bool is_setting = setting(e->section, e->key, &f);
    for (size_t i = at; i < pos; i++)
        if (line[i] == ',')
            start = i + 1;
    FROM(start);
    if (is_setting && f.choices)
        for (int i = 0; f.choices[i]; i++)
            offer(m, "%s", f.choices[i]);
    else if ((is_setting && f.message) || strcmp(e->section, "link_ct") == 0
             || strncmp(e->key, "read_", 5) == 0
             || (strcmp(e->section, "external") == 0 && !is_setting && at > 0))
        offer_messages(m, e, "", "");
    return start;
#undef FROM
}

static int by_text(const void *a, const void *b)
{
    const match_t *x = a, *y = b;
    return x->order != y->order ? x->order - y->order : strcmp(x->s, y->s);
}

/* A group with more than this is only counted, until Tab is pushed again. */
#define SHOW_MOST 120

static void show_matches(confedit_t *e, const matches_t *m, bool all)
{
    bool headings = m->v[0].order != m->v[m->count - 1].order;
    for (int from = 0, to; from < m->count; from = to) {
        size_t width = 0;
        for (to = from; to < m->count && m->v[to].order == m->v[from].order; to++)
            if (strlen(m->v[to].s) > width)
                width = strlen(m->v[to].s);
        const char *name = m->v[from].group ? m->v[from].group : "names";
        if (to - from > SHOW_MOST && !all) {
            say(e, CE_NOTE, " %d %s: type a letter, or push Tab again to list them", to - from, name);
            continue;
        }
        if (headings)
            say(e, CE_HEAD, " %s", name);
        char row[200] = "";
        for (int i = from; i < to; i++) {
            snprintf(row + strlen(row), sizeof(row) - strlen(row), "  %-*s", (int)width, m->v[i].s);
            if (strlen(row) + width + 2 > 76 || i == to - 1) {
                say(e, CE_DIM, "%s", row);
                row[0] = '\0';
            }
        }
    }
}

void ce_complete(confedit_t *e, char *line, size_t cap, size_t *pos)
{
    size_t at = *pos;
    while (at > 0 && line[at - 1] != ' ' && line[at - 1] != '|')
        at--;
    /* A segment's words can touch its type: "voice:HELLO". */
    if (e->state == ST_EDIT && strcmp(e->section, "messages") == 0)
        for (size_t i = at; i < *pos && line[at] != '{'; i++)
            if (line[i] == ':' && i + 1 <= *pos)
                at = i + 1;
    matches_t m = {0};
    size_t start = offers(e, line, at, *pos, &m);
    if (!m.count) {
        if (*pos > start)
            say(e, CE_DIM, " nothing starts with '%.*s'", (int)(*pos - start), line + start);
        return;
    }
    qsort(m.v, (size_t)m.count, sizeof(*m.v), by_text);
    size_t common = strlen(m.v[0].s);
    for (int i = 1; i < m.count; i++) {
        size_t k = 0;
        while (k < common && m.v[i].s[k] == m.v[0].s[k])
            k++;
        common = k;
    }
    char with[180];
    char last = common ? m.v[0].s[common - 1] : 0;
    bool space = m.count == 1 && last != '=' && last != '.' && line[*pos] != ' ';
    snprintf(with, sizeof(with), "%.*s%s", (int)common, m.v[0].s, space ? " " : "");
    size_t typed = *pos - start, len = strlen(line), add = strlen(with);
    if (add >= typed && (add > typed || memcmp(with, line + start, typed) != 0)
        && len - typed + add < cap) {
        memmove(line + start + add, line + *pos, len - *pos + 1);
        memcpy(line + start, with, add);
        *pos = start + add;
    } else if (m.count > 1) {
        show_matches(e, &m, e->tabbed && strcmp(e->tabbed, line) == 0);
        free(e->tabbed);
        e->tabbed = copy(line);
    }
    for (int i = 0; i < m.count; i++)
        free(m.v[i].s);
    free(m.v);
}

/* ── the controller's answers ───────────────────────────────────────────── */

void ce_problem(confedit_t *e, const char *text)
{
    if (e->state == ST_WAIT)
        say(e, CE_ERROR, " usrp-rc: %s", text);
}

bool ce_applied(confedit_t *e, bool ok, const char *waits)
{
    if (e->state != ST_WAIT)
        return false;
    to_menu(e);
    if (!ok) {
        say(e, CE_ERROR, e->asked == CE_USE ? " saved, but usrp-rc did NOT use it: it operates as before"
                                            : " usrp-rc did NOT do it: it operates as before");
        return true;
    }
    switch (e->asked) {
    case CE_USE:
        say(e, CE_NOTE, " saved, and in use");
        if (waits[0]) {
            say(e, CE_PLAIN, " only after a restart: %s", waits);
            say(e, CE_DIM, " a restart takes the repeater off the air for about a second");
            e->state = ST_RESTART;
        }
        break;
    case CE_TRY:
        say(e, CE_NOTE, " ON TRIAL for %d s, and not saved. To keep it: commit. To go back now: revert", e->try_s);
        break;
    case CE_RESTART:
        say(e, CE_NOTE, " usrp-rc starts again");
        break;
    case CE_REVERT:
        e->trial_until = 0;
        say(e, CE_NOTE, " the saved configuration operates again. Your changes are still here");
        break;
    }
    return true;
}

void ce_trial(confedit_t *e, uint64_t until, const char *text)
{
    bool over = e->trial_until && !until;
    e->trial_until = until;
    if (until && text && !ce_changed(e)) {
        set_start(e, text);
        if (ce_changed(e))
            say(e, CE_NOTE, " a configuration is ON TRIAL. It is loaded here: commit keeps it, revert goes back");
    }
    if (over && ce_changed(e) && e->state != ST_WAIT)
        say(e, CE_NOTE, " the trial ended: the saved configuration operates again. Your changes are still here");
}

void ce_gone(confedit_t *e)
{
    if (e->state != ST_WAIT)
        return;
    to_menu(e);
    say(e, CE_ERROR, " no answer from usrp-rc%s", e->asked == CE_USE ? ". The configuration is saved" : "");
}

/* ── lifecycle ──────────────────────────────────────────────────────────── */

int ce_create(confedit_t **out, const ce_io_t *io, vocab_cache_t *vocab, const char *read_only, bool superuser)
{
    char why[300] = "";
    char *text = io->read(io->arg, why, sizeof(why));
    if (!text) {
        io->out(io->arg, CE_ERROR, why);
        return -1;
    }
    confedit_t *e = calloc(1, sizeof(*e));
    config_t *cfg = calloc(1, sizeof(*cfg));
    if (!e || !cfg) {
        free(e);
        free(cfg);
        free(text);
        return -1;
    }
    e->io = *io;
    e->vocab = vocab;
    e->read_only = read_only;
    e->superuser = superuser;
    e->cfg = cfg;
    e->stored = text;
    set_start(e, text);
    if (e->problems.errors)
        say(e, CE_NOTE, " the file has %d error%s: check shows %s", e->problems.errors,
            e->problems.errors == 1 ? "" : "s", e->problems.errors == 1 ? "it" : "them");
    show_menu(e);
    say(e, CE_DIM, " ? shows the commands");
    *out = e;
    return 0;
}

void ce_destroy(confedit_t *e)
{
    if (!e)
        return;
    while (e->nedits)
        drop_edit(e, e->nedits - 1);
    free(e->edit);
    problems_free(&e->problems);
    config_free(e->cfg);
    free(e->cfg);
    free(e->stored);
    free(e->start);
    free(e->text);
    free(e->key);
    free(e->fill);
    free(e->tabbed);
    free(e);
}
