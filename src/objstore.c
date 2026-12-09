#include "objstore.h"

#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/syscall.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>

/* 项目自带 include/dirent.h 会遮蔽系统头，这里直接走 getdents64 系统调用。 */
struct linux_dirent64 {
    ino64_t        d_ino;
    off64_t        d_off;
    unsigned short d_reclen;
    unsigned char  d_type;
    char           d_name[];
};

static int getdents64_wrap(int fd, void *buf, size_t n) {
    long r = syscall(SYS_getdents64, fd, buf, n);
    return (int)r;
}

/* key 只允许安全字符，杜绝路径穿越（".."、"/" 等一律拒绝）。 */
static int key_ok(const char *key) {
    if (!key || !*key || strlen(key) >= 64) return 0;
    for (const char *p = key; *p; p++) {
        char c = *p;
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                 (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        if (!ok) return 0;
        if (c == '.' && (p[1] == '.' || p == key)) {
            /* 拒绝 "." 开头和 ".." 序列 */
            if (p == key) return 0;
        }
    }
    return strstr(key, "..") == NULL;
}

static int join_path(char *out, size_t cap, const char *dir, const char *name) {
    int n = snprintf(out, cap, "%s/%s", dir, name);
    return n > 0 && (size_t)n < cap ? 0 : -1;
}

int os_open(const char *dir, objstore_t *os) {
    if (mkdir(dir, 0755) && errno != EEXIST) return -1;
    int fd = open(dir, O_RDONLY | O_DIRECTORY);
    if (fd < 0) return -1;
    if (strlen(dir) >= sizeof(os->dir)) { close(fd); return -1; }
    strcpy(os->dir, dir);
    os->dirfd = fd;
    return 0;
}

void os_close(objstore_t *os) {
    if (os && os->dirfd >= 0) { close(os->dirfd); os->dirfd = -1; }
}

int os_put(objstore_t *os, const char *key, const void *data, size_t len) {
    if (!key_ok(key)) return -1;
    char path[320], tmp[400];
    if (join_path(path, sizeof(path), os->dir, key)) return -1;
    /* 临时名带 key，避免同进程连续 put 撞名；O_EXCL 再兜一层。 */
    if (snprintf(tmp, sizeof(tmp), "%s.tmp.%ld.%s", path, (long)getpid(), key) <= 0)
        return -1;

    /* O_EXCL：对象不可变，同名 key 必须拒绝而不是覆盖。 */
    int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_TRUNC, 0644);
    if (fd < 0) return -1;
    const unsigned char *p = data;
    size_t left = len;
    int ok = 1;
    while (left) {
        ssize_t n = write(fd, p, left);
        if (n < 0) { if (errno == EINTR) continue; ok = 0; break; }
        p += n; left -= (size_t)n;
    }
    if (ok && fsync(fd)) ok = 0;
    if (close(fd) && ok) ok = 0;
    if (!ok) { unlink(tmp); return -1; }
    /* 原子发布且禁止覆盖：RENAME_NOREPLACE 保证目标存在时失败，
     * 没有 access/rename 之间的 TOCTOU 窗口；老内核回退普通 rename。 */
#if defined(SYS_renameat2) && defined(RENAME_NOREPLACE)
    if (syscall(SYS_renameat2, AT_FDCWD, tmp, AT_FDCWD, path,
                RENAME_NOREPLACE) == 0)
        return 0;
    if (errno != ENOSYS) { unlink(tmp); return -1; }
#endif
    if (access(path, F_OK) == 0) { unlink(tmp); return -1; }
    if (rename(tmp, path)) { unlink(tmp); return -1; }
    return 0;
}

int os_get(objstore_t *os, const char *key, void *buf, size_t cap, size_t *len) {
    if (!key_ok(key)) return -1;
    char path[320];
    if (join_path(path, sizeof(path), os->dir, key)) return -1;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st)) { close(fd); return -1; }
    if ((uint64_t)st.st_size > cap) { close(fd); return -1; }
    size_t total = 0;
    unsigned char *p = buf;
    size_t left = (size_t)st.st_size;
    while (left) {
        ssize_t n = read(fd, p, left);
        if (n < 0) { if (errno == EINTR) continue; close(fd); return -1; }
        if (n == 0) break;
        p += n; total += (size_t)n; left -= (size_t)n;
    }
    close(fd);
    if (len) *len = total;
    return 0;
}

static int str_cmp(const void *a, const void *b) {
    return strcmp((const char *)a, (const char *)b);
}

int os_list(objstore_t *os, char keys[][64], int cap) {
    int fd = dup(os->dirfd);
    if (fd < 0) return -1;
    off_t pos = lseek(fd, 0, SEEK_SET);
    if (pos == (off_t)-1) { close(fd); return -1; }

    char buf[8192];
    int n = 0;
    for (;;) {
        int r = getdents64_wrap(fd, buf, sizeof(buf));
        if (r < 0) { if (errno == EINTR) continue; close(fd); return -1; }
        if (r == 0) break;
        for (int bpos = 0; bpos < r;) {
            struct linux_dirent64 *e = (void *)(buf + bpos);
            const char *name = e->d_name;
            bpos += e->d_reclen;
            if (name[0] == '.') continue;
            if (strstr(name, ".tmp.")) continue; /* 未落定的临时对象 */
            if (n >= cap) { close(fd); return -1; }
            strncpy(keys[n], name, 63);
            keys[n][63] = '\0';
            n++;
        }
    }
    close(fd);
    qsort(keys, (size_t)n, 64, str_cmp);
    return n;
}
