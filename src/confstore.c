#include "confstore.h"
#include "config.h"
#include "ini.h"
#include "log.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int confstore_open(confstore_t *s, const char *path)
{
    char *full = realpath(path, NULL);
    if (!full)
        return -1;
    char *slash = strrchr(full, '/');
    if (strlen(full) >= sizeof(s->path) || strlen(slash + 1) >= sizeof(s->base)) {
        free(full);
        errno = ENAMETOOLONG;
        return -1;
    }
    strcpy(s->path, full);
    strcpy(s->base, slash + 1);
    snprintf(s->dir, sizeof(s->dir), "%.*s", slash == full ? 1 : (int)(slash - full), full);
    free(full);
    return 0;
}

bool confstore_writable(const confstore_t *s, char *why, size_t n)
{
    /* The file is replaced, not written in place, so the directory decides. */
    if (faccessat(AT_FDCWD, s->dir, W_OK | X_OK, AT_EACCESS) == 0)
        return true;
    struct stat st = {0};
    stat(s->dir, &st);
    struct passwd *me = getpwuid(geteuid());
    char user[64], owner[64], group[64];
    snprintf(user, sizeof(user), "%s", me ? me->pw_name : "?");
    struct passwd *pw = getpwuid(st.st_uid);
    snprintf(owner, sizeof(owner), "%s", pw ? pw->pw_name : "?");
    struct group *gr = getgrgid(st.st_gid);
    snprintf(group, sizeof(group), "%s", gr ? gr->gr_name : "?");
    snprintf(why, n, "user %s cannot write in %s (owner %s, group %s, mode %03o)", user, s->dir, owner, group,
             (unsigned)st.st_mode & 0777);
    return false;
}

char *confstore_read(const confstore_t *s, char *why, size_t n)
{
    char *text = ini_read_file(s->path);
    if (!text)
        snprintf(why, n, "can't read %s: %s", s->path, strerror(errno));
    return text;
}

/* ── versions ───────────────────────────────────────────────────────────── */

static int newest_first(const struct dirent **a, const struct dirent **b)
{
    return strcmp((*b)->d_name, (*a)->d_name);
}

/* The names in versions/ that are of this file, newest first. */
static int list(const confstore_t *s, char *dir, size_t n, struct dirent ***out)
{
    snprintf(dir, n, "%s/versions", s->dir);
    int count = scandir(dir, out, NULL, newest_first), kept = 0;
    size_t len = strlen(s->base);
    for (int i = 0; i < count; i++) {
        struct dirent *d = (*out)[i];
        if (strncmp(d->d_name, s->base, len) == 0 && d->d_name[len] == '.' && d->d_name[len + 1] >= '0'
            && d->d_name[len + 1] <= '9')
            (*out)[kept++] = d;
        else
            free(d);
    }
    if (count < 0)
        *out = NULL;
    return kept;
}

static bool nth(const confstore_t *s, int i, char *path, size_t n)
{
    char dir[420];
    struct dirent **v;
    int count = list(s, dir, sizeof(dir), &v);
    bool ok = i >= 1 && i <= count;
    if (ok)
        snprintf(path, n, "%s/%s", dir, v[i - 1]->d_name);
    for (int k = 0; k < count; k++)
        free(v[k]);
    free(v);
    return ok;
}

static void quiet(void *arg, log_level_t level, const char *text)
{
    (void)arg;
    (void)level;
    (void)text;
}

bool confstore_version(const confstore_t *s, int i, ce_version_t *out)
{
    char path[700];
    struct stat st;
    if (!nth(s, i, path, sizeof(path)) || stat(path, &st) != 0)
        return false;
    out->time = st.st_mtime;
    out->comment[0] = '\0';
    char *text = ini_read_file(path);
    if (!text) {
        snprintf(out->comment, sizeof(out->comment), "(can't read it: %s)", strerror(errno));
        return true;
    }
    ini_t es = {0};
    log_capture(quiet, NULL);
    ini_parse(text, config_sections(), &es);
    log_capture(NULL, NULL);
    const ini_entry_t *c = ini_find(&es, "", "comment");
    if (c)
        snprintf(out->comment, sizeof(out->comment), "%s", c->value);
    ini_free(&es);
    free(text);
    return true;
}

char *confstore_version_text(const confstore_t *s, int i)
{
    char path[700];
    return nth(s, i, path, sizeof(path)) ? ini_read_file(path) : NULL;
}

/* ── saving ─────────────────────────────────────────────────────────────── */

/* A new file with the text, all of it on the disk, and the owner, group and mode of like,
 * as far as this user may give them. */
static bool write_new(const char *path, const char *text, const struct stat *like)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0)
        return false;
    if (fchown(fd, like->st_uid, like->st_gid) != 0 && fchown(fd, (uid_t)-1, like->st_gid) != 0) {}
    size_t n = strlen(text), done = 0;
    while (done < n) {
        ssize_t w = write(fd, text + done, n - done);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            break;
        done += (size_t)w;
    }
    bool ok = done == n && fchmod(fd, like->st_mode & 07777) == 0 && fsync(fd) == 0;
    int e = errno;
    ok = close(fd) == 0 && ok;
    if (!ok) {
        unlink(path);
        errno = e;
    }
    return ok;
}

static bool keep_version(const confstore_t *s, const char *text, const struct stat *st)
{
    char dir[420], path[700], t[32];
    snprintf(dir, sizeof(dir), "%s/versions", s->dir);
    struct stat ds;
    if (mkdir(dir, 0775) == 0 && stat(s->dir, &ds) == 0) {
        if (chown(dir, (uid_t)-1, ds.st_gid) != 0) {}
        chmod(dir, ds.st_mode & 07777);
    } else if (errno != EEXIST) {
        return false;
    }
    struct tm tm;
    localtime_r(&st->st_mtime, &tm);
    strftime(t, sizeof(t), "%Y%m%d-%H%M%S", &tm);
    /* Those of one second have a number. After the last: the first may be gone again. */
    int i = 99;
    for (; i > 0; i--) {
        snprintf(path, sizeof(path), "%s/%s.%s-%02d", dir, s->base, t, i - 1);
        if (access(path, F_OK) == 0)
            break;
    }
    snprintf(path, sizeof(path), "%s/%s.%s-%02d", dir, s->base, t, i);
    if (!write_new(path, text, st))
        return false;
    struct timespec times[2] = {st->st_atim, st->st_mtim};
    utimensat(AT_FDCWD, path, times, 0);

    struct dirent **v;
    int n = list(s, dir, sizeof(dir), &v);
    for (i = 0; i < n; i++) {
        if (i >= CONFSTORE_VERSIONS) {
            snprintf(path, sizeof(path), "%s/%s", dir, v[i]->d_name);
            unlink(path);
        }
        free(v[i]);
    }
    free(v);
    return true;
}

bool confstore_save(const confstore_t *s, const char *text, char *why, size_t n)
{
    int dir = open(s->dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir < 0) {
        snprintf(why, n, "%s: %s", s->dir, strerror(errno));
        return false;
    }
    char swap[540], temp[540];
    snprintf(swap, sizeof(swap), "%s/.%s.swp", s->dir, s->base);
    snprintf(temp, sizeof(temp), "%s/.%s.new", s->dir, s->base);
    struct stat st;
    char *old = NULL;
    bool ok = false;
    if (flock(dir, LOCK_EX | LOCK_NB) != 0) {
        snprintf(why, n, "another session saves the file now");
    } else if (access(swap, F_OK) == 0) {
        snprintf(why, n, "a text editor has the file open. If none has, delete %s", swap);
    } else if (stat(s->path, &st) != 0 || !(old = ini_read_file(s->path))) {
        snprintf(why, n, "can't read %s: %s", s->path, strerror(errno));
    } else if (!keep_version(s, old, &st)) {
        snprintf(why, n, "can't keep the version before in %s/versions: %s", s->dir, strerror(errno));
    } else {
        unlink(temp);   /* from a save that was cut off */
        ok = write_new(temp, text, &st) && rename(temp, s->path) == 0;
        if (!ok) {
            snprintf(why, n, "can't write %s: %s", s->path, strerror(errno));
            unlink(temp);
        }
        fsync(dir);
    }
    free(old);
    close(dir);
    return ok;
}
