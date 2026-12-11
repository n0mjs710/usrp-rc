/* Usage statistics: counting, reset, persistence, and damaged files. */
#include "../src/stats.h"
#include "../src/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static int s_fail;

static void check(const char *what, int ok)
{
    printf("  %s - %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        s_fail++;
}

static int is(const stats_t *s, long local, double local_s, long link, double link_s)
{
    return stats_keyups(s, false) == local && stats_seconds(s, false) == local_s
        && stats_keyups(s, true) == link && stats_seconds(s, true) == link_s;
}

static void write_file(const char *path, const char *text)
{
    FILE *fp = fopen(path, "w");
    fputs(text, fp);
    fclose(fp);
}

int main(void)
{
    log_set_level("error");

    char path[] = "/tmp/usrp_rc_stats_test_XXXXXX";
    close(mkstemp(path));
    unlink(path);

    stats_t *s;
    stats_create(&s, path);
    check("a missing file is a fresh start", is(s, 0, 0, 0, 0));
    check("nothing changed, nothing to save", stats_save(s) == 0 && access(path, F_OK) != 0);

    stats_record(s, false, 60.0);
    stats_record(s, false, 30.0);
    stats_record(s, true, 15.0);
    check("local and link count separately", is(s, 2, 90, 1, 15));
    check("save succeeds", stats_save(s) == 0);
    stats_destroy(s);

    stats_create(&s, path);
    check("figures survive a restart", is(s, 2, 90, 1, 15));
    stats_reset(s);
    check("a reset zeroes everything", is(s, 0, 0, 0, 0));
    stats_destroy(s);   /* no save: the reset made its own */

    stats_create(&s, path);
    check("a reset is saved at once", is(s, 0, 0, 0, 0));
    stats_destroy(s);

    stats_create(&s, path);
    stats_record(s, true, 7.0);
    stats_save_async(s);
    stats_record(s, true, 3.0);
    stats_save_async(s);   /* while the first may still be writing */
    stats_destroy(s);      /* waits for the writer */
    stats_create(&s, path);
    check("saves on the writer thread land, the last one last", is(s, 0, 0, 2, 10));
    stats_destroy(s);

    write_file(path, "garbage\nlocal -1 5\nlink 4 20.5\nlocal x\n");
    stats_create(&s, path);
    check("a damaged file keeps what it can", is(s, 0, 0, 4, 20.5));
    stats_destroy(s);

    write_file(path, "# usrp-rc usage: hour-since-epoch keyups seconds\n498279 3 2.4\n");
    stats_create(&s, path);
    check("a 1.2 hourly file is a fresh start", is(s, 0, 0, 0, 0));
    stats_destroy(s);
    unlink(path);

    stats_create(&s, "");
    stats_record(s, false, 60.0);
    check("no file: works in memory", is(s, 1, 60, 0, 0) && stats_save(s) == 0);
    stats_destroy(s);

    stats_create(&s, "/nonexistent-dir/stats");
    stats_record(s, false, 60.0);
    check("an unwritable file fails the save but keeps counting",
          stats_save(s) != 0 && is(s, 1, 60, 0, 0));
    stats_save_async(s);
    check("a failed save on the writer is tried again at the next save", stats_save(s) != 0);
    stats_destroy(s);

    printf(s_fail ? "stats_test: FAIL (%d)\n" : "stats_test: PASS\n", s_fail);
    return s_fail != 0;
}
