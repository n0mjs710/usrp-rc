/* Usage statistics: counting, reset, persistence, and damaged files. */
#include "test.h"
#include "../src/stats.h"
#include "../src/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>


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
    check(is(s, 0, 0, 0, 0), "a missing file is a fresh start");
    check(stats_save(s) == 0 && access(path, F_OK) != 0, "nothing changed, nothing to save");

    stats_record(s, false, 60.0);
    stats_record(s, false, 30.0);
    stats_record(s, true, 15.0);
    check(is(s, 2, 90, 1, 15), "local and link count separately");
    check(stats_save(s) == 0, "save succeeds");
    stats_destroy(s);

    stats_create(&s, path);
    check(is(s, 2, 90, 1, 15), "figures survive a restart");
    stats_reset(s);
    check(is(s, 0, 0, 0, 0), "a reset zeroes everything");
    stats_destroy(s);   /* no save: the reset made its own */

    stats_create(&s, path);
    check(is(s, 0, 0, 0, 0), "a reset is saved at once");
    stats_destroy(s);

    stats_create(&s, path);
    stats_record(s, true, 7.0);
    stats_save_async(s);
    stats_record(s, true, 3.0);
    stats_save_async(s);   /* while the first may still be writing */
    stats_destroy(s);      /* waits for the writer */
    stats_create(&s, path);
    check(is(s, 0, 0, 2, 10), "saves on the writer thread land, the last one last");
    stats_destroy(s);

    write_file(path, "garbage\nlocal -1 5\nlink 4 20.5\nlocal x\n");
    stats_create(&s, path);
    check(is(s, 0, 0, 4, 20.5), "a damaged file keeps what it can");
    stats_destroy(s);

    write_file(path, "# usrp-rc usage: hour-since-epoch keyups seconds\n498279 3 2.4\n");
    stats_create(&s, path);
    check(is(s, 0, 0, 0, 0), "a 1.2 hourly file is a fresh start");
    stats_destroy(s);
    unlink(path);

    stats_create(&s, "");
    stats_record(s, false, 60.0);
    check(is(s, 1, 60, 0, 0) && stats_save(s) == 0, "no file: works in memory");
    stats_destroy(s);

    stats_create(&s, "/nonexistent-dir/stats");
    stats_record(s, false, 60.0);
    check(stats_save(s) != 0 && is(s, 1, 60, 0, 0),
          "an unwritable file fails the save but keeps counting");
    stats_save_async(s);
    check(stats_save(s) != 0, "a failed save on the writer is tried again at the next save");
    stats_destroy(s);

    return test_done("stats_test");
}
