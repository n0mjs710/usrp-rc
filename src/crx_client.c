/* usrp-crx: the control terminal and the configuration editor for usrp-rc.
 *
 *   usrp-crx              a session: the log scrolls above, the state and the entry
 *                         line sit below. "config" changes to the editor, and "crx" back
 *   usrp-crx 123 01       one entry: prints what it caused, and exits 0 if a command
 *                         ran, 1 if none did, 2 if usrp-rc can't be reached
 *
 * Plain ANSI and libc only, for any terminal over any SSH link. The protocol is in
 * src/crx.h. */

#include <ctype.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "confstore.h"
#include "crx.h"    /* the protocol's numbers */
#include "ini.h"
#include "log.h"
#include "util.h"   /* monotonic_ms(): the daemon's clock, which the ID time is on */

#define KEEP           200    /* log lines kept, to redraw after a resize */
#define LINE           256
#define KEEP_CONF      2000   /* rows of the editor kept, to look back at */
#define ENTRY          1400   /* characters in a line of the editor */
#define HISTORY        50
#define RETRY_MS       2000

#define DEFAULT_CONFIG SYSCONFDIR "/usrp-rc/usrp-rc.conf"

static int connect_to(const char *path)
{
    struct sockaddr_un sa = {.sun_family = AF_UNIX};
    if (strlen(path) >= sizeof(sa.sun_path)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    strcpy(sa.sun_path, path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return -1;
    if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        int e = errno;
        close(fd);
        errno = e;
        return -1;
    }
    return fd;
}

static const char *why_not(int e)
{
    if (e == ENOENT || e == ECONNREFUSED)
        return "usrp-rc not running";
    if (e == EACCES || e == EPERM)
        return "permission denied: not in group usrp-rc?";
    return strerror(e);
}

static bool send_line(int fd, const char *text)
{
    char buf[CRX_ENTRY + 2];
    int n = snprintf(buf, sizeof(buf), "%s\n", text);
    return send(fd, buf, (size_t)n, MSG_NOSIGNAL) == n;
}

/* Lines from the daemon, split out of what arrives. */
typedef struct {
    char   buf[4096];
    size_t len;
} reader_t;

/* The next whole line, without its newline, or NULL. A line too long for the buffer
 * comes out in parts. */
static char *next_line(reader_t *r, char *out, size_t n)
{
    char *nl = memchr(r->buf, '\n', r->len);
    size_t take = nl ? (size_t)(nl - r->buf) : r->len == sizeof(r->buf) ? r->len : 0;
    if (!nl && !take)
        return NULL;
    size_t copy = take < n - 1 ? take : n - 1;
    memcpy(out, r->buf, copy);
    out[copy] = '\0';
    size_t used = take + (nl ? 1 : 0);
    memmove(r->buf, r->buf + used, r->len - used);
    r->len -= used;
    return out;
}

/* ── one entry, then exit ──────────────────────────────────────────────── */

static int one_shot(const char *path, const char *entry)
{
    int fd = connect_to(path);
    if (fd < 0) {
        fprintf(stderr, "usrp-crx: %s: %s\n", path, why_not(errno));
        return 2;
    }
    if (!send_line(fd, entry)) {
        fprintf(stderr, "usrp-crx: %s\n", strerror(errno));
        return 2;
    }

    reader_t r = {.len = 0};
    bool live = false;
    uint64_t deadline = monotonic_ms() + 5000;
    for (;;) {
        char line[LINE];
        while (next_line(&r, line, sizeof(line))) {
            if (strcmp(line, "@live") == 0)
                live = true;
            else if (strncmp(line, "@done ", 6) == 0)
                return strcmp(line + 6, "ok") == 0 ? 0 : 1;
            else if (strncmp(line, "@bye ", 5) == 0) {
                fprintf(stderr, "usrp-crx: %s\n", line + 5);
                return 2;
            } else if (line[0] != '@' && live)
                puts(line);
        }
        uint64_t now = monotonic_ms();
        if (now >= deadline)
            break;
        struct pollfd p = {.fd = fd, .events = POLLIN};
        if (poll(&p, 1, (int)(deadline - now)) < 0 && errno != EINTR)
            break;
        ssize_t n = recv(fd, r.buf + r.len, sizeof(r.buf) - r.len, MSG_DONTWAIT);
        if (n == 0)
            break;
        if (n > 0)
            r.len += (size_t)n;
    }
    fprintf(stderr, "usrp-crx: no answer from usrp-rc\n");
    return 2;
}

/* ── the session screen ─────────────────────────────────────────────────── */
/*
 *   rows 1 .. R-4   the log, a scroll region
 *   row  R-3        rule
 *   row  R-2        status
 *   row  R-1        rule
 *   row  R          crx> entry
 *
 * The editor has the same screen, with what it shows in place of the log. Both keep all
 * they have while the other is on the screen.
 */

static struct termios g_saved;
static bool g_raw;
static volatile sig_atomic_t g_winch, g_quit;

static int  R = 24, C = 80;
static bool g_utf8;

static char g_log[KEEP][LINE];
static int  g_nlog, g_loghead;

static bool g_log_on = true;

typedef struct {
    char   s[ENTRY];
    size_t pos;
} entry_t;
static entry_t g_entry;             /* of the control terminal */

static bool        g_conf;          /* the editor is on the screen */
static confedit_t *g_ce;            /* NULL until it is asked for */
static entry_t     g_centry;
static confstore_t g_store;
static const char *g_file = DEFAULT_CONFIG;
static char        g_read_only[400];
static struct { char *text; ce_style_t style; } g_crow[KEEP_CONF];
static int         g_ncrow, g_crowhead;
static int         g_back;          /* rows looked back */
static char       *g_chist[HISTORY];
static int         g_nchist, g_chpos;

static char     g_daemon_file[400]; /* the configuration file usrp-rc uses */
static uint64_t g_trial;
static char     g_trial_path[300];

static char g_hist[HISTORY][CRX_ENTRY + 1];
static int  g_nhist, g_hpos;
static char g_histfile[512];

static const char *g_path;
static int      g_sock = -1;
static reader_t g_rd;
static bool     g_backlog;          /* before @live: recent lines, maybe already shown */
static enum { CONNECTED, RETRYING, TAKEN } g_conn = RETRYING;
static char     g_why[128] = "connecting";
static uint64_t g_next_try;

static struct {
    bool have;
    char call[32], rep[32], link[32], tx[32], rx[32], id[32];
} g_st;

static void on_signal(int sig)
{
    if (sig == SIGWINCH)
        g_winch = 1;
    else
        g_quit = 1;
}

static void out(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stdout, fmt, ap);
    va_end(ap);
}

static void at(int row) { out("\033[%d;1H\033[2K", row); }

static int log_rows(void) { return R - 4 > 1 ? R - 4 : 1; }

/* At most `width` columns of text, control characters shown as '?'. UTF-8 sequences
 * count one column and are never cut. A tag shows in reverse, which ends with
 * the text also when the text is cut. Returns the columns used. */
static int put_cols(const char *s, int width)
{
    int cols = 0;
    bool tag = false;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if ((*p & 0xC0) != 0x80) {
            if (cols == width)
                break;
            cols++;
        }
        if (*p == CE_TAG_ON[0] || *p == CE_TAG_OFF[0]) {
            tag = *p == CE_TAG_ON[0];
            fputs(tag ? "\033[7m" : "\033[27m", stdout);
            cols--;
            continue;
        }
        fputc(*p < 0x20 || *p == 0x7F ? '?' : *p, stdout);
    }
    if (tag)
        fputs("\033[27m", stdout);
    return cols;
}

static void rule(int row)
{
    at(row);
    for (int i = 0; i < C; i++)
        fputs(g_utf8 ? "─" : "-", stdout);
}

/* The entry line: as much of the entry as fits, with the cursor on it. */
static void draw_prompt(void)
{
    char prompt[80] = "crx> ";
    const entry_t *e = g_conf ? &g_centry : &g_entry;
    if (g_conf)
        ce_prompt(g_ce, monotonic_ms(), prompt, sizeof(prompt));
    int plen = (int)strlen(prompt), room = C - plen - 1;
    if (room < 10)
        room = 10;
    size_t from = e->pos > (size_t)room ? e->pos - (size_t)room : 0;
    at(R);
    fputs(prompt, stdout);
    put_cols(e->s + from, room);
    out("\033[%d;%dH", R, plen + (int)(e->pos - from) + 1);
}

static const char *dot(void) { return g_utf8 ? "·" : "-"; }

/* The connection, or the state of the repeater. Returns the columns used. */
static int put_status(void)
{
    char text[256];
    if (g_conn == TAKEN) {
        snprintf(text, sizeof(text), " %s %s press Enter to take control back", g_why, dot());
        return put_cols(text, C);
    }
    if (g_conn == CONNECTED && !g_st.have) {
        return put_cols(" connected", C);
    }
    if (g_conn == RETRYING) {
        snprintf(text, sizeof(text), " %s %s retrying every %d s", g_why, dot(), RETRY_MS / 1000);
        return put_cols(text, C);
    }

    char id[32];
    if (strcmp(g_st.id, "-") == 0) {
        snprintf(id, sizeof(id), "no ID pending");
    } else {
        unsigned long long due = strtoull(g_st.id, NULL, 10);
        uint64_t now = monotonic_ms();
        if (due == 0)
            snprintf(id, sizeof(id), "ID pending");
        else if (due <= now)
            snprintf(id, sizeof(id), "ID due");
        else {
            unsigned s = (unsigned)((due - now + 999) / 1000);
            snprintf(id, sizeof(id), "ID pending %u:%02u", s / 60, s % 60);
        }
    }

    bool alarm = strcmp(g_st.rep, "UP") != 0;
    const char *rep = strcmp(g_st.rep, "TIMEOUT") == 0 ? "TIMED OUT" : g_st.rep;
    char rx[48];
    snprintf(rx, sizeof(rx), "%s", strcmp(g_st.rx, "none") == 0 ? (g_utf8 ? "—" : "-")
                                   : strcmp(g_st.rx, "both") == 0 ? "local+link" : g_st.rx);
    char link[48] = "";
    if (strcmp(g_st.link, "none") != 0)
        snprintf(link, sizeof(link), "link %s   ", g_st.link);

    int used = 0;
    if (strcmp(g_st.call, "-") != 0) {
        snprintf(text, sizeof(text), " %s  ", g_st.call);
        used += put_cols(text, C - used);
    } else {
        used += put_cols(" ", C - used);
    }
    if (alarm)
        fputs("\033[7m", stdout);
    used += put_cols(rep, C - used);
    if (alarm)
        fputs("\033[0m", stdout);
    snprintf(text, sizeof(text), "   %sTX %s   RX %s   %s", link,
             strcmp(g_st.tx, "ON") == 0 ? "ON" : "off", rx, id);
    return used + put_cols(text, C - used);
}

/* In the editor, what its menus show goes at the right, if there is room. */
static void draw_status(void)
{
    enum { WIDTH = sizeof("Defaults: Displayed") - 1 };
    at(R - 2);
    int used = put_status();
    if (!g_conf || !g_ce || used + 2 + WIDTH > C)
        return;
    out("\033[%d;%dH", R - 2, C - WIDTH + 1);
    put_cols(ce_defaults(g_ce) ? "Defaults: " CE_TAG_ON "Displayed" CE_TAG_OFF : "Defaults: Hidden", WIDTH);
}

static const char *style_on(ce_style_t s)
{
    return s == CE_HEAD ? "\033[1m" : s == CE_DIM ? "\033[2m" : s == CE_NOTE || s == CE_SET ? "\033[1m" : s == CE_ERROR ? "\033[7m" : "";
}

/* A line into the scroll region: it enters at the bottom and the rest move up. */
static void show_line(const char *text, ce_style_t style)
{
    out("\033[%d;1H\n%s", log_rows(), style_on(style));
    put_cols(text, C);
    if (style != CE_PLAIN)
        fputs("\033[0m", stdout);
}

static void add_line(const char *text)
{
    snprintf(g_log[g_loghead], LINE, "%s", text);
    g_loghead = (g_loghead + 1) % KEEP;
    if (g_nlog < KEEP)
        g_nlog++;
    if (!g_conf && g_log_on)
        show_line(text, CE_PLAIN);
}

/* A row of the editor. */
static void add_row(const char *text, size_t n, ce_style_t style)
{
    char *t = malloc(n + 1);
    if (!t)
        return;
    memcpy(t, text, n);
    t[n] = '\0';
    free(g_crow[g_crowhead].text);
    g_crow[g_crowhead].text = t;
    g_crow[g_crowhead].style = style;
    g_crowhead = (g_crowhead + 1) % KEEP_CONF;
    if (g_ncrow < KEEP_CONF)
        g_ncrow++;
    if (g_conf) {
        if (g_back)
            g_winch = 1;   /* back to the end */
        g_back = 0;
        show_line(t, style);
    }
}

/* A line of the editor, in rows as wide as the screen, cut at spaces. */
static void on_editor(void *arg, ce_style_t style, const char *line)
{
    (void)arg;
    size_t width = (size_t)C, indent = 0;
    char row[600];
    if (width > sizeof(row) - 1)
        width = sizeof(row) - 1;
    for (;;) {
        while (indent && *line == ' ')
            line++;
        size_t n = strlen(line), room = width - indent;
        if (n > room) {
            n = room;
            while (n > room / 2 && line[n] != ' ')
                n--;
            if (n == room / 2)
                n = room;
            while (n < strlen(line) && ((unsigned char)line[n] & 0xC0) == 0x80)
                n--;   /* not inside a character */
        }
        memset(row, ' ', indent);
        memcpy(row + indent, line, n);
        add_row(row, indent + n, style);
        line += n;
        if (!*line)
            return;
        indent = 6;
    }
}

static bool recently_shown(const char *text)
{
    for (int i = 0; i < g_nlog && i < CRX_RECENT; i++)
        if (strcmp(g_log[(g_loghead - 1 - i + KEEP) % KEEP], text) == 0)
            return true;
    return false;
}

static void get_size(void)
{
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_row && ws.ws_col) {
        R = ws.ws_row;
        C = ws.ws_col;
    }
    if (R < 6)
        R = 6;
    if (C < 20)
        C = 20;
}

static void draw_all(void)
{
    get_size();
    out("\033[r\033[2J\033[1;%dr", log_rows());
    int rows = log_rows();
    if (g_conf) {
        int n = g_ncrow - g_back < rows ? g_ncrow - g_back : rows;
        for (int i = 0; i < n; i++) {
            int k = (g_crowhead - g_back - n + i + 2 * KEEP_CONF) % KEEP_CONF;
            at(rows - n + 1 + i);
            fputs(style_on(g_crow[k].style), stdout);
            put_cols(g_crow[k].text, C);
            fputs("\033[0m", stdout);
        }
    } else if (!g_log_on) {
        at(rows);
        put_cols(" the log is off: type log to show it", C);
    } else {
        int n = g_nlog < rows ? g_nlog : rows;
        for (int i = 0; i < n; i++) {
            at(rows - n + 1 + i);
            put_cols(g_log[(g_loghead - n + i + KEEP) % KEEP], C);
        }
    }
    rule(R - 3);
    draw_status();
    rule(R - 1);
    draw_prompt();
}

static void term_restore(void)
{
    if (!g_raw)
        return;
    g_raw = false;
    fputs("\033[r\033[?1049l", stdout);
    fflush(stdout);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_saved);
}

static bool term_raw(void)
{
    if (tcgetattr(STDIN_FILENO, &g_saved) != 0)
        return false;
    struct termios t = g_saved;
    t.c_lflag &= ~(tcflag_t)(ICANON | ECHO | ISIG | IEXTEN);
    t.c_iflag &= ~(tcflag_t)(IXON | ICRNL | INLCR);
    t.c_cc[VMIN] = 1;
    t.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &t) != 0)
        return false;
    g_raw = true;
    atexit(term_restore);
    fputs("\033[?1049h", stdout);   /* the alternate screen: the shell's comes back at exit */
    return true;
}

/* ── history ─────────────────────────────────────────────────────────────── */

static void hist_add(const char *e, bool save)
{
    if (g_nhist && strcmp(g_hist[g_nhist - 1], e) == 0)
        return;
    if (g_nhist == HISTORY) {
        memmove(g_hist[0], g_hist[1], sizeof(g_hist[0]) * (HISTORY - 1));
        g_nhist--;
    }
    snprintf(g_hist[g_nhist++], CRX_ENTRY + 1, "%s", e);
    if (save && g_histfile[0]) {
        FILE *f = fopen(g_histfile, "a");
        if (f) {
            fprintf(f, "%s\n", e);
            fclose(f);
        }
    }
}

/* The file keeps growing, but only the last HISTORY entries are read back; it is
 * rewritten short when it has grown four times over. */
static void hist_load(void)
{
    const char *home = getenv("HOME");
    if (!home)
        return;
    snprintf(g_histfile, sizeof(g_histfile), "%s/.usrp-crx_history", home);
    FILE *f = fopen(g_histfile, "r");
    if (!f)
        return;
    char line[128];
    int lines = 0;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0]) {
            hist_add(line, false);
            lines++;
        }
    }
    fclose(f);
    if (lines > 4 * HISTORY && (f = fopen(g_histfile, "w"))) {
        for (int i = 0; i < g_nhist; i++)
            fprintf(f, "%s\n", g_hist[i]);
        fclose(f);
    }
}

/* ── the connection ──────────────────────────────────────────────────────── */

static void disconnect(int conn, const char *why)
{
    if (g_sock >= 0)
        close(g_sock);
    g_sock = -1;
    g_conn = conn;
    g_st.have = false;
    snprintf(g_why, sizeof(g_why), "%s", why);
    g_next_try = monotonic_ms() + RETRY_MS;
    if (g_ce)
        ce_gone(g_ce);
}

static void try_connect(void)
{
    g_sock = connect_to(g_path);
    if (g_sock < 0) {
        char why[128];
        snprintf(why, sizeof(why), "disconnected: %s", why_not(errno));
        disconnect(RETRYING, why);
        return;
    }
    g_conn = CONNECTED;
    g_rd.len = 0;
    g_backlog = true;
}

static void parse_status(char *s)
{
    g_st.have = true;
    for (char *tok = strtok(s, " "); tok; tok = strtok(NULL, " ")) {
        char *v = strchr(tok, '=');
        if (!v)
            continue;
        *v++ = '\0';
        char *dst = strcmp(tok, "call") == 0 ? g_st.call : strcmp(tok, "rep") == 0 ? g_st.rep
                  : strcmp(tok, "link") == 0 ? g_st.link : strcmp(tok, "tx") == 0 ? g_st.tx
                  : strcmp(tok, "rx") == 0 ? g_st.rx : strcmp(tok, "id") == 0 ? g_st.id : NULL;
        if (dst)
            snprintf(dst, sizeof(g_st.call), "%s", v);   /* every field is this size */
    }
}

static void set_entry(entry_t *e, const char *text);

static void tell_trial(void)
{
    char *text = g_trial ? ini_read_file(g_trial_path) : NULL;
    ce_trial(g_ce, g_trial, text);
    free(text);
}

/* A line about the configuration. */
static void on_config_line(const char *line)
{
    unsigned long long until = 0;
    if (strncmp(line, "@config ", 8) == 0) {
        snprintf(g_daemon_file, sizeof(g_daemon_file), "%.*s", (int)sizeof(g_daemon_file) - 1, line + 8);
    } else if (sscanf(line, "@trial %llu %299s", &until, g_trial_path) >= 1) {
        g_trial = until;
        if (g_ce && strcmp(g_daemon_file, g_store.path) == 0)
            tell_trial();
    } else if (g_ce && strncmp(line, "@error ", 7) == 0) {
        ce_problem(g_ce, line + 7);
    } else if (g_ce && strncmp(line, "@reload ok", 10) == 0) {
        if (ce_applied(g_ce, true, line[10] ? line + 11 : ""))
            set_entry(&g_centry, ce_fill(g_ce));
    } else if (g_ce && strcmp(line, "@reload fail") == 0) {
        ce_applied(g_ce, false, "");
    }
}

static void on_socket(void)
{
    ssize_t n = recv(g_sock, g_rd.buf + g_rd.len, sizeof(g_rd.buf) - g_rd.len, MSG_DONTWAIT);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
        disconnect(RETRYING, "disconnected: connection lost");
        return;
    }
    if (n > 0)
        g_rd.len += (size_t)n;

    char line[1100];
    while (g_sock >= 0 && next_line(&g_rd, line, sizeof(line))) {
        if (strcmp(line, "@live") == 0) {
            g_backlog = false;
        } else if (strncmp(line, "@status ", 8) == 0) {
            parse_status(line + 8);
        } else if (strncmp(line, "@bye ", 5) == 0) {
            bool taken = strncmp(line + 5, "taken over", 10) == 0;
            disconnect(taken ? TAKEN : RETRYING, line + 5);
        } else if (line[0] == '@') {
            on_config_line(line);   /* the rest: @done, and whatever a later daemon adds */
        } else if (!(g_backlog && recently_shown(line))) {
            add_line(line);
        }
    }
}

/* ── keys ────────────────────────────────────────────────────────────────── */

static void set_entry(entry_t *e, const char *text)
{
    snprintf(e->s, sizeof(e->s), "%s", text);
    e->pos = strlen(e->s);
}

/* What can be typed in the control terminal besides DTMF keys. */
static const char *const WORDS_[] = {"config", "log", NULL};

static bool dtmf_key(char k) { return k && strchr("0123456789*#ABCDabcd ", k); }

/* The word that text starts, if text can't be DTMF. */
static const char *word_of(const char *text)
{
    bool dtmf = true;
    for (const char *p = text; *p; p++)
        dtmf &= dtmf_key(*p);
    for (int i = 0; !dtmf && WORDS_[i]; i++)
        if (strncasecmp(WORDS_[i], text, strlen(text)) == 0)
            return WORDS_[i];
    return NULL;
}

/* ── the editor ────────────────────────────────────────────────────────── */

static char *store_read(void *arg, char *why, size_t n) { return confstore_read(arg, why, n); }
static bool store_save(void *arg, const char *t, char *why, size_t n) { return confstore_save(arg, t, why, n); }
static bool store_version(void *arg, int i, ce_version_t *v) { return confstore_version(arg, i, v); }
static char *store_text(void *arg, int i) { return confstore_version_text(arg, i); }

static bool send_all(const char *s, size_t n)
{
    while (n) {
        ssize_t w = send(g_sock, s, n, MSG_NOSIGNAL);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            return false;
        s += w;
        n -= (size_t)w;
    }
    return true;
}

static bool to_daemon(void *arg, ce_apply_t what, int seconds, const char *text)
{
    (void)arg;
    if (g_conn != CONNECTED || strcmp(g_daemon_file, g_store.path) != 0)
        return false;
    char line[64];
    snprintf(line, sizeof(line), what == CE_USE ? "@reload\n" : what == CE_RESTART ? "@restart\n"
             : what == CE_REVERT ? "@revert\n" : "@try %d %zu\n", seconds, text ? strlen(text) : 0);
    return send_all(line, strlen(line)) && (what != CE_TRY || send_all(text, strlen(text)));
}

static void no_log(void *arg, log_level_t level, const char *text)
{
    (void)arg;
    (void)level;
    (void)text;
}

static void open_editor(void)
{
    g_conf = true;
    g_winch = 1;
    if (g_ce)
        return;
    if (confstore_open(&g_store, g_file) != 0) {
        char why[500];
        snprintf(why, sizeof(why), "config: %s: %s", g_file, strerror(errno));
        g_conf = false;
        add_line(why);
        return;
    }
    char line[500];
    snprintf(line, sizeof(line), " %s", g_store.path);
    on_editor(NULL, CE_HEAD, line);
    bool su = geteuid() == 0;
    if (!confstore_writable(&g_store, g_read_only, sizeof(g_read_only))) {
        snprintf(line, sizeof(line), " READ ONLY: %s", g_read_only);
        on_editor(NULL, CE_ERROR, line);
    }
    if (su) {
        on_editor(NULL, CE_ERROR, " THE USER IS root: an error in this program could damage the whole system.");
        on_editor(NULL, CE_ERROR, " Use a member of the group usrp-rc.");
    }
    vocab_cache_t *vocab = NULL;
    const char *dirs[] = {"user_8k", DATADIR "/user_8k"};
    log_capture(no_log, NULL);
    vocab_cache_create(&vocab, dirs, 2);
    log_capture(NULL, NULL);
    const ce_io_t io = {
        .arg = &g_store, .out = on_editor, .read = store_read, .save = store_save,
        .version = store_version, .version_text = store_text, .apply = to_daemon,
    };
    if (ce_create(&g_ce, &io, vocab, g_read_only[0] ? g_read_only : NULL, su) != 0) {
        g_conf = false;
        vocab_cache_destroy(vocab);
        snprintf(line, sizeof(line), "config: can't open %s", g_store.path);
        add_line(line);
        return;
    }
    if (g_trial && strcmp(g_daemon_file, g_store.path) == 0)
        tell_trial();
}

static void editor_enter(const char *typed)
{
    char prompt[80];
    ce_prompt(g_ce, monotonic_ms(), prompt, sizeof(prompt));
    bool secret = strncmp(prompt, " passphrase", 11) == 0;
    char line[ENTRY + 100];
    snprintf(line, sizeof(line), "%s%s", prompt, secret ? "(set)" : typed);
    on_editor(NULL, CE_PLAIN, line);

    if (strncmp(prompt, "config", 6) == 0 && typed[0]
        && !(g_nchist && strcmp(g_chist[g_nchist - 1], typed) == 0)) {
        if (g_nchist == HISTORY) {
            free(g_chist[0]);
            memmove(g_chist, g_chist + 1, sizeof(g_chist[0]) * (HISTORY - 1));
            g_nchist--;
        }
        g_chist[g_nchist++] = strdup(typed);
    }
    g_chpos = g_nchist;

    switch (ce_enter(g_ce, typed)) {
    case CE_STAY:
        break;
    case CE_CRX:
        g_conf = false;
        g_winch = 1;
        break;
    case CE_EXIT:
        g_quit = 1;
        break;
    }
    set_entry(&g_centry, ce_fill(g_ce));
}

/* ── the entry line ────────────────────────────────────────────────────── */

static void enter(void)
{
    if (g_conf) {
        char typed[ENTRY];
        strcpy(typed, g_centry.s);
        editor_enter(typed);
        return;
    }
    const char *word = word_of(g_entry.s);
    if (word) {
        set_entry(&g_entry, "");
        if (strcmp(word, "config") == 0) {
            open_editor();
        } else {
            g_log_on = !g_log_on;
            g_winch = 1;
        }
        return;
    }
    if (g_conn == TAKEN) {
        try_connect();
        return;
    }
    if (!g_entry.s[0])
        return;
    if (g_conn != CONNECTED) {
        fputc('\a', stdout);   /* kept on the line, to send once connected */
        return;
    }
    if (!send_line(g_sock, g_entry.s)) {
        disconnect(RETRYING, "disconnected: connection lost");
        return;
    }
    hist_add(g_entry.s, true);
    g_hpos = g_nhist;
    set_entry(&g_entry, "");
}

static void recall(int step)
{
    if (g_conf) {
        char prompt[80];
        ce_prompt(g_ce, 0, prompt, sizeof(prompt));
        int pos = g_chpos + step;
        if (strncmp(prompt, "config", 6) != 0 || pos < 0 || pos > g_nchist)
            return;
        g_chpos = pos;
        set_entry(&g_centry, pos < g_nchist ? g_chist[pos] : "");
        return;
    }
    int pos = g_hpos + step;
    if (pos < 0 || pos > g_nhist)
        return;
    g_hpos = pos;
    set_entry(&g_entry, pos < g_nhist ? g_hist[pos] : "");
}

static void type_key(entry_t *e, char k)
{
    size_t n = strlen(e->s), most = g_conf ? sizeof(e->s) - 1 : CRX_ENTRY;
    if (n >= most || (unsigned char)k < 0x20) {
        fputc('\a', stdout);
        return;
    }
    memmove(e->s + e->pos + 1, e->s + e->pos, n - e->pos + 1);
    e->s[e->pos++] = k;
    if (g_conf)
        return;
    /* Only DTMF keys, or the start of a word. */
    bool dtmf = true;
    for (char *p = e->s; *p; p++)
        dtmf &= dtmf_key(*p);
    if (!dtmf && !word_of(e->s)) {
        memmove(e->s + e->pos - 1, e->s + e->pos, n - e->pos + 2);
        e->pos--;
        fputc('\a', stdout);
        return;
    }
    for (char *p = e->s; *p; p++)
        *p = (char)(dtmf ? toupper((unsigned char)*p) : tolower((unsigned char)*p));
}

static void look_back(int rows)
{
    if (!g_conf)
        return;
    int most = g_ncrow - log_rows();
    g_back += rows;
    if (g_back > most)
        g_back = most;
    if (g_back < 0)
        g_back = 0;
    g_winch = 1;
}

static int g_esc;   /* 0 none, 1 after ESC, 2 after ESC [ */

static void escape_key(void)
{
    g_esc = 0;
    if (g_conf) {
        ce_cancel(g_ce);
        set_entry(&g_centry, "");
    }
}

static void on_keys(void)
{
    static int  param;
    unsigned char buf[256];
    ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
    if (n <= 0) {
        if (n == 0 || errno != EINTR)
            g_quit = 1;   /* the terminal is gone */
        return;
    }
    for (ssize_t i = 0; i < n; i++) {
        unsigned char k = buf[i];
        entry_t *e = g_conf ? &g_centry : &g_entry;
        size_t len = strlen(e->s);
        if (g_esc == 1) {
            if (k == '[' || k == 'O') {
                g_esc = 2;
                param = 0;
                continue;
            }
            escape_key();
            if (k == 0x1B)
                continue;
            e = g_conf ? &g_centry : &g_entry;
            len = strlen(e->s);
        }
        if (g_esc == 2) {
            if (k >= '0' && k <= '9')
                param = param * 10 % 1000 + (k - '0');
            if (k < 0x40 || k > 0x7E)
                continue;
            g_esc = 0;
            if (k == 'A')
                recall(-1);
            else if (k == 'B')
                recall(+1);
            else if (k == 'C' && e->pos < len)
                e->pos++;
            else if (k == 'D' && e->pos)
                e->pos--;
            else if (k == 'H' || (k == '~' && (param == 1 || param == 7)))
                e->pos = 0;
            else if (k == 'F' || (k == '~' && (param == 4 || param == 8)))
                e->pos = len;
            else if (k == '~' && param == 3 && e->pos < len)
                memmove(e->s + e->pos, e->s + e->pos + 1, len - e->pos);
            else if (k == '~' && param == 5)
                look_back(log_rows() - 1);
            else if (k == '~' && param == 6)
                look_back(1 - log_rows());
            continue;
        }
        if (k == 0x1B) {
            g_esc = 1;
        } else if (k == '\r' || k == '\n') {
            enter();
        } else if (k == 0x03 || (k == 0x04 && !len)) {
            char prompt[80] = "";
            if (g_conf)
                ce_prompt(g_ce, 0, prompt, sizeof(prompt));
            if (!g_conf && g_ce && ce_changed(g_ce) && !g_read_only[0]) {
                g_conf = true;   /* there are changes: the editor asks */
                g_winch = 1;
                editor_enter("exit");
            } else if (g_conf && strncmp(prompt, "config", 6) == 0) {
                editor_enter("exit");
            } else if (g_conf && strncmp(prompt, " stop", 5) != 0 && strncmp(prompt, " wait", 5) != 0) {
                escape_key();
            } else {
                g_quit = 1;
            }
        } else if (k == 0x7F || k == 0x08) {
            if (e->pos) {
                memmove(e->s + e->pos - 1, e->s + e->pos, len - e->pos + 1);
                e->pos--;
            }
        } else if (k == 0x01) {
            e->pos = 0;
        } else if (k == 0x05) {
            e->pos = len;
        } else if (k == 0x15) {
            set_entry(e, "");
        } else if (k == 0x17) {          /* Ctrl+W: the word before the cursor */
            size_t to = e->pos;
            while (to && e->s[to - 1] == ' ') to--;
            while (to && e->s[to - 1] != ' ') to--;
            memmove(e->s + to, e->s + e->pos, len - e->pos + 1);
            e->pos = to;
        } else if (k == 0x0C) {
            g_winch = 1;
        } else if (k == '\t' && g_conf) {
            ce_complete(g_ce, e->s, sizeof(e->s), &e->pos);
        } else {
            type_key(e, (char)k);
        }
    }
}

static int session(void)
{
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fprintf(stderr, "usrp-crx: a session needs a terminal; for a script, give the keys "
                        "as arguments\n");
        return 2;
    }
    const char *lang = getenv("LC_ALL");
    if (!lang || !*lang) lang = getenv("LC_CTYPE");
    if (!lang || !*lang) lang = getenv("LANG");
    g_utf8 = lang && (strstr(lang, "UTF-8") || strstr(lang, "utf8") || strstr(lang, "UTF8")
                      || strstr(lang, "utf-8"));

    struct sigaction sa = {.sa_handler = on_signal};
    sigaction(SIGWINCH, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    hist_load();
    g_hpos = g_nhist;
    if (!term_raw()) {
        fprintf(stderr, "usrp-crx: can't set up the terminal\n");
        return 2;
    }
    try_connect();
    draw_all();

    while (!g_quit) {
        if (g_winch) {
            g_winch = 0;
            draw_all();
        }
        if (g_conn == RETRYING && monotonic_ms() >= g_next_try)
            try_connect();
        draw_status();
        draw_prompt();
        if (fflush(stdout) != 0)
            break;   /* the terminal is gone */

        struct pollfd p[2] = {{.fd = STDIN_FILENO, .events = POLLIN},
                              {.fd = g_sock, .events = POLLIN}};
        int np = g_sock >= 0 ? 2 : 1;
        int ready = poll(p, (nfds_t)np, g_esc == 1 ? 50 : 1000);
        if (ready < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (ready == 0 && g_esc == 1)
            escape_key();   /* nothing came after it: the key itself */
        if (p[0].revents & (POLLIN | POLLHUP | POLLERR))
            on_keys();
        if (np == 2 && g_sock >= 0 && (p[1].revents & (POLLIN | POLLHUP | POLLERR)))
            on_socket();
    }
    term_restore();
    return 0;
}

int main(int argc, char **argv)
{
    g_path = CRX_SOCKET;
    bool here = false;
    int i = 1;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
            g_path = argv[++i];
            here = true;
        } else if (strcmp(argv[i], "-f") == 0 && i + 1 < argc) {
            g_file = argv[++i];
            here = true;
        } else {
            fprintf(stderr,
                    "usage: usrp-crx [-s socket] [-f file]  a session; file: the configuration to edit\n"
                    "       usrp-crx [-s socket] KEYS ...   one entry, for example: usrp-crx 123 01\n"
                    "exit status of one entry: 0 a command ran, 1 none did, 2 no connection\n");
            return strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0 ? 0 : 2;
        }
    }
    if (i == argc) {
        /* As the service: not the clips and tones of a source directory. */
        if (!here && chdir("/") != 0) {}
        return session();
    }

    char entry[CRX_ENTRY + 1] = "";
    for (; i < argc; i++) {
        if (strlen(entry) + strlen(argv[i]) + 1 > CRX_ENTRY) {
            fprintf(stderr, "usrp-crx: over %d keys\n", CRX_ENTRY);
            return 2;
        }
        strcat(entry, argv[i]);
    }
    return one_shot(g_path, entry);
}
