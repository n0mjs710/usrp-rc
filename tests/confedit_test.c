/* The configuration editor: what it does to the text, what it accepts, commit and trial,
 * and the store with its versions. */
#include "../src/confedit.h"
#include "../src/confstore.h"
#include "test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Shows only what is wrong: what the editor said can be long. */
#define CHECK(ok, ...) ((ok) ? (void)n_ok++ : (void)check(false, __VA_ARGS__))
static int n_ok;

/* ── one line of the text ──────────────────────────────────────────────── */

static bool set_is(const char *text, const char *section, const char *key, const char *value, const char *want)
{
    char *got = ce_set_item(text, section, key, value);
    bool ok = strcmp(got, want) == 0;
    if (!ok)
        printf("got:\n%s---- want:\n%s----\n", got, want);
    free(got);
    return ok;
}

static void test_text(void)
{
    CHECK(set_is("[a]\nx = 1  # why\ny=2\n", "a", "x", "30", "[a]\nx = 30  # why\ny=2\n"), "the comment stays");
    CHECK(set_is("[a]\nx = 1\ny=2\n", "a", "y", "3", "[a]\nx = 1\ny=3\n"), "no space at the =");
    CHECK(set_is("[a]\nx =\n", "a", "x", "3", "[a]\nx = 3\n"), "an empty value");
    CHECK(set_is("[a]\nx =   # none\n", "a", "x", "3", "[a]\nx = 3      # none\n"), "an empty value with a comment");
    CHECK(set_is("[a]\n# x = 5\nx = 1\n[b]\nx = 2\n", "a", "x", NULL, "[a]\n# x = 5\n[b]\nx = 2\n"), "delete");
    CHECK(set_is("[a]\nx = 1\n\n# about b\n[b]\ny = 2\n", "a", "z", "9",
                 "[a]\nx = 1\nz = 9\n\n# about b\n[b]\ny = 2\n"), "new, ahead of the next header's comment");
    CHECK(set_is("[a]\nx = 1\n# the last\n\n\n[b]\n", "a", "z", "9", "[a]\nx = 1\n# the last\nz = 9\n\n\n[b]\n"),
          "new, after the last comment");
    CHECK(set_is("[a]\nlong_name = 1\n", "a", "z", "9", "[a]\nlong_name = 1\nz         = 9\n"), "the = in line");
    CHECK(set_is("[a]\nx = 1", "a", "z", "9", "[a]\nx = 1\nz = 9\n"), "no newline at the end");
    CHECK(set_is("c = 1\n", "b", "y", "2", "c = 1\n\n[b]\ny = 2\n"), "a new section");
    CHECK(set_is("c = 1\n\n[a]\nx = 1\n", "", "d", "2", "c = 1\nd = 2\n\n[a]\nx = 1\n"), "new at the top level");
    CHECK(set_is("[a]\r\nx = 1\r\n", "a", "x", "2", "[a]\r\nx = 2\r\n"), "a file from Windows");
    CHECK(set_is("", "a", "x", "2", "[a]\nx = 2\n"), "an empty file");
}

/* ── a session on a text in memory, as with flash ──────────────────────── */

static char *mem, *old[8];
static int   nold;
static char  said[65536];
static int   asked = -1, asked_s;
static char *tried;
static bool  there = true;

static void out(void *arg, ce_style_t style, const char *line)
{
    (void)arg; (void)style;
    size_t n = strlen(said);
    snprintf(said + n, sizeof(said) - n, "%s\n", line);
}
static char *rd(void *arg, char *why, size_t n) { (void)arg; (void)why; (void)n; return strdup(mem); }
static bool save(void *arg, const char *text, char *why, size_t n)
{
    (void)arg; (void)why; (void)n;
    memmove(&old[1], &old[0], sizeof(old) - sizeof(old[0]));
    old[0] = mem;
    nold++;
    mem = strdup(text);
    return true;
}
static bool version(void *arg, int i, ce_version_t *v)
{
    (void)arg;
    if (i > nold)
        return false;
    *v = (ce_version_t){.time = 1000000000 + i, .comment = "why"};
    return true;
}
static char *version_text(void *arg, int i) { (void)arg; return i <= nold ? strdup(old[i - 1]) : NULL; }
static bool apply(void *arg, ce_apply_t what, int seconds, const char *text)
{
    (void)arg;
    asked = what;
    asked_s = seconds;
    free(tried);
    tried = text ? strdup(text) : NULL;
    return there;
}

static confedit_t *e;
static const char *enter(const char *line)
{
    said[0] = '\0';
    ce_enter(e, line);
    return said;
}
#define SAYS(line, what) CHECK(strstr(enter(line), what), "%s: %s", line, said)
static const char *prompt(uint64_t now)
{
    static char p[80];
    ce_prompt(e, now, p, sizeof(p));
    return p;
}
static const char *tab(const char *line)
{
    static char l[200];
    snprintf(l, sizeof(l), "%s", line);
    size_t pos = strlen(l);
    said[0] = '\0';
    ce_complete(e, l, sizeof(l), &pos);
    return l;
}
#define TAB(line, want) CHECK(strcmp(tab(line), want) == 0, "'%s' gives '%s'", line, tab(line))

static void test_session(void)
{
    vocab_cache_t *vocab = NULL;
    vocab_cache_create(&vocab, NULL, 0);
    mem = strdup("callsign = W1XYZ\n\n[events]\nimpolite_id = id\nmandatory_ids = id\n\n"
                 "[link]\nenabled = false\n\n[messages]\nid = cw: {call}   # mine\n");
    const ce_io_t io = {.out = out, .read = rd, .save = save, .version = version,
                        .version_text = version_text, .apply = apply};
    CHECK(ce_create(&e, &io, vocab, NULL, false) == 0, "create");
    CHECK(strcmp(prompt(0), "config> ") == 0, "prompt %s", prompt(0));
    CHECK(!ce_changed(e), "no changes at the start");

    /* What is wrong with the value itself is refused; the rest is a note. */
    enter("messages");
    enter("id");
    CHECK(strcmp(ce_fill(e), "cw: {call}") == 0, "the value to edit: %s", ce_fill(e));
    SAYS("voice: NOSUCHWORD", "NOSUCHWORD");
    CHECK(!ce_changed(e) && strcmp(ce_fill(e), "voice: NOSUCHWORD") == 0, "refused, and still there to edit");
    SAYS("cw: HI # you", "can't hold");
    enter("voice: HELLO {call}");
    CHECK(strcmp(prompt(0), "config messages*> ") == 0, "prompt %s", prompt(0));
    enter("schedule");
    enter("add net");
    SAYS("daily 19:00-20:00 net", "note: ");
    SAYS("check", "no macro named 'net'");
    SAYS("commit", "1 error");
    CHECK(nold == 0, "not saved");
    enter("macros");
    enter("add net");
    SAYS("hang=nosuch", "hang");
    CHECK(strstr(ce_fill(e), "nosuch"), "refused");
    CHECK(!strstr(enter("hang=5 announce=hello"), "macro named"), "the entry has its macro now: %s", said);
    enter("messages");
    enter("add hello");
    enter("tone: 800:100");
    SAYS("changes", "+ hello = tone: 800:100");
    SAYS("check", "OK");

    SAYS("undo 9", "undo N");
    enter("audio");
    CHECK(!ce_defaults(e) && !strstr(enter(""), "voice_level"), "the defaults are hidden at the start");
    SAYS("", "settings at their defaults, not in the file: defaults shows them");
    SAYS("defaults", "voice_level           " CE_TAG_ON "default" CE_TAG_OFF "  0.9");
    CHECK(ce_defaults(e) && !strstr(said, "not in the file"), "all shown");
    CHECK(!strstr(enter("defaults"), "voice_level") && !ce_defaults(e), "and hidden again");
    enter("voice_level");
    SAYS("9", "voice_level");
    ce_cancel(e);
    enter("voice_level");
    enter("0.5");
    SAYS("changes", "0.9 (default)  ->  0.5");
    {
        char hidden[80] = "", all[80] = "";
        sscanf(strstr(enter(""), "voice_level") ? strstr(said, "[audio]") + 7 : "", " %79[^)]", hidden);
        const char *at = strstr(enter("defaults"), "voice_level");
        while (at && at > said && at[-1] != '\n')
            at--;
        sscanf(at ? at : "", " %79[^)]", all);
        CHECK(hidden[0] && strcmp(hidden, all) == 0, "the same number, hidden '%s' or shown '%s'", hidden, all);
        enter("defaults");
    }
    enter("delete voice_level");
    CHECK(!strstr(enter("changes"), "voice_level"), "back to the default");

    enter("commit");
    enter("the net");
    CHECK(nold == 1 && asked == CE_USE, "saved and used");
    CHECK(strcmp(mem, "callsign = W1XYZ\ncomment  = the net\n\n[events]\nimpolite_id = id\nmandatory_ids = id\n\n"
                      "[link]\nenabled = false\n\n[messages]\nid = voice: HELLO {call}   # mine\nhello = tone: 800:100\n\n"
                      "[schedule]\nnet = daily 19:00-20:00 net\n\n[macros]\nnet = hang=5 announce=hello\n") == 0,
          "the file:\n%s", mem);
    ce_applied(e, true, "mmdvm.local_port");
    CHECK(strstr(prompt(0), "restart now"), "%s", prompt(0));
    enter("y");
    CHECK(asked == CE_RESTART, "restart");
    ce_applied(e, true, "");
    CHECK(!ce_changed(e) && strcmp(prompt(0), "config audio> ") == 0, "%s", prompt(0));

    /* Something else changes the file: not lost, and our change is on top of it. */
    enter("hang_ms");
    enter("timers");
    enter("hang");
    enter("4");
    char *other = malloc(strlen(mem) + 100);
    sprintf(other, "%s# by nano\n", mem);
    free(mem);
    mem = other;
    enter("commit");
    SAYS("hang", "NOT committed");
    CHECK(nold == 1 && strstr(mem, "by nano"), "not saved");
    enter("commit");
    enter("hang");
    CHECK(nold == 2 && strstr(mem, "by nano") && strstr(mem, "hang = 4"), "both: %s", mem);
    ce_applied(e, true, "");

    /* On trial, the file does not change until it is confirmed. */
    SAYS("commit confirmed 5", "10 to 3600");
    enter("hang");
    enter("6");
    SAYS("commit confirmed", "SECONDS");
    enter("commit confirmed 60");
    enter("try");
    CHECK(asked == CE_TRY && asked_s == 60 && tried && strstr(tried, "hang = 6") && nold == 2, "tried, not saved");
    ce_applied(e, true, "");
    ce_trial(e, 60000, NULL);
    CHECK(strcmp(prompt(0), "config(TRIAL 1:00) timers*> ") == 0, "%s", prompt(0));
    enter("revert");
    CHECK(asked == CE_REVERT, "revert");
    ce_applied(e, true, "");
    ce_trial(e, 0, NULL);
    CHECK(ce_changed(e) && nold == 2, "the change is still in the editor");
    enter("commit confirmed 60");
    enter("try");
    ce_applied(e, true, "");
    ce_trial(e, 60000, NULL);
    enter("commit");
    CHECK(strcmp(ce_fill(e), "try") == 0, "its comment");
    enter("try");
    CHECK(asked == CE_USE && nold == 3 && strstr(mem, "hang = 6"), "confirmed");
    ce_applied(e, true, "");
    ce_trial(e, 0, NULL);

    /* An earlier version. */
    SAYS("versions", "1) ");
    SAYS("rollback 1", "6  ->  4");
    SAYS("rollback 1", "there are changes");
    enter("commit");
    enter("back");
    CHECK(nold == 4 && strstr(mem, "hang = 4") && strstr(mem, "comment  = back"), "%s", mem);

    /* usrp-rc goes away while we wait, or is not there. */
    ce_gone(e);
    CHECK(strcmp(prompt(0), "config timers> ") == 0, "%s", prompt(0));
    there = false;
    enter("hang");
    enter("7");
    enter("commit");
    SAYS("", "saved");
    CHECK(!strstr(mem, "comment"), "no comment: %s", mem);

    enter("hang");
    enter("8");
    CHECK(ce_enter(e, "exit") == CE_STAY && ce_enter(e, "n") == CE_STAY && ce_enter(e, "exit") == CE_STAY
          && ce_enter(e, "y") == CE_EXIT, "exit asks");
    CHECK(ce_enter(e, "crx") == CE_CRX, "to the control terminal");
    enter("discard");
    CHECK(!ce_changed(e), "discard");

    /* Tab. */
    TAB("mess", "messages ");
    TAB("commit c", "commit confirmed ");
    enter("messages");
    enter("add x");
    TAB("vo", "voice: ");
    TAB("cw: {", "cw: {call} ");
    TAB("cw: ID | voice: hell", "cw: ID | voice: HELLO ");
    TAB("voice:HELL", "voice:HELLO ");
    TAB("voice: {msg:hel", "voice: {msg:hello} ");
    tab("voice: ");
    CHECK(strstr(said, "{msg:hello}") && strstr(said, "stock words: type a letter") && !strstr(said, "ZULU"),
          "the first Tab: %s", said);
    tab("voice: ");
    CHECK(strstr(said, "ZULU"), "Tab again lists the words");
    ce_cancel(e);
    enter("macros");
    enter("add y");
    TAB("announ", "announce=");
    TAB("announce=hel", "announce=hello ");
    TAB("link=t", "link=tx ");
    TAB("mandatory_ids=id,hel", "mandatory_ids=id,hello ");
    ce_cancel(e);
    enter("schedule");
    enter("add z");
    TAB("weekd", "weekdays ");
    TAB("daily 10:00-11:00 ne", "daily 10:00-11:00 net ");
    ce_cancel(e);
    enter("events");
    enter("mandatory_ids");
    TAB("id,he", "id,hello ");
    ce_cancel(e);
    ce_destroy(e);

    CHECK(ce_create(&e, &io, vocab, "not yours", false) == 0, "create read only");
    CHECK(strcmp(prompt(0), "config(RO)> ") == 0, "%s", prompt(0));
    SAYS("callsign", "not yours");
    SAYS("delete callsign", "not yours");
    SAYS("check", "OK");
    CHECK(!ce_changed(e), "nothing changed");
    ce_destroy(e);
    vocab_cache_destroy(vocab);
    free(mem);
    free(tried);
    for (int i = 0; i < 8; i++)
        free(old[i]);
}

/* ── the file and its versions ─────────────────────────────────────────── */

static void test_store(void)
{
    char dir[] = "/tmp/confstore.XXXXXX", path[100], link_[100], why[300] = "", cmd[200];
    CHECK(mkdtemp(dir), "a directory");
    snprintf(path, sizeof(path), "%s/real.conf", dir);
    snprintf(link_, sizeof(link_), "%s/link.conf", dir);
    FILE *f = fopen(path, "w");
    fputs("comment = zero\n", f);
    fclose(f);
    chmod(path, 0640);
    CHECK(symlink("real.conf", link_) == 0, "a link");

    confstore_t s;
    CHECK(confstore_open(&s, link_) == 0 && strcmp(s.path, path) == 0, "links are followed: %s", s.path);
    CHECK(confstore_writable(&s, why, sizeof(why)), "%s", why);
    for (int i = 1; i <= CONFSTORE_VERSIONS + 3; i++) {   /* many in one second */
        char text[40];
        snprintf(text, sizeof(text), "comment = v%d\n", i);
        CHECK(confstore_save(&s, text, why, sizeof(why)), "save %d: %s", i, why);
    }
    ce_version_t v;
    CHECK(confstore_version(&s, 1, &v) && strcmp(v.comment, "v22") == 0, "the last before: %s", v.comment);
    CHECK(confstore_version(&s, CONFSTORE_VERSIONS, &v) && !confstore_version(&s, CONFSTORE_VERSIONS + 1, &v),
          "%d are kept", CONFSTORE_VERSIONS);
    CHECK(!confstore_version(&s, 0, &v) && !confstore_version_text(&s, -1), "no version 0");
    char *t = confstore_version_text(&s, 2);
    CHECK(t && strcmp(t, "comment = v21\n") == 0, "its text: %s", t);
    free(t);
    struct stat st;
    CHECK(stat(path, &st) == 0 && (st.st_mode & 0777) == 0640, "the mode stays");
    CHECK(lstat(link_, &st) == 0 && S_ISLNK(st.st_mode), "the link stays");

    char swap[120];
    snprintf(swap, sizeof(swap), "%s/.real.conf.swp", dir);
    fclose(fopen(swap, "w"));
    CHECK(!confstore_save(&s, "x = 1\n", why, sizeof(why)) && strstr(why, "text editor"), "%s", why);
    unlink(swap);
    if (geteuid() != 0) {
        chmod(dir, 0555);
        CHECK(!confstore_writable(&s, why, sizeof(why)) && strstr(why, "mode 555"), "%s", why);
        CHECK(!confstore_save(&s, "x = 1\n", why, sizeof(why)), "read only");
        chmod(dir, 0755);
        t = confstore_read(&s, why, sizeof(why));
        CHECK(t && strcmp(t, "comment = v23\n") == 0, "as it was: %s", t);
        free(t);
    }
    snprintf(cmd, sizeof(cmd), "rm -r %s", dir);
    CHECK(system(cmd) == 0, "clean up");
}

int main(void)
{
    test_text();
    test_session();
    test_store();
    check(n_ok > 0, "%d checks", n_ok);
    return test_done("confedit_test");
}
