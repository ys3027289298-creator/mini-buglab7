#include "mmap2.h"
#include <limits.h>

/* 映射记录落库的“映射表”：哪段文件被映射过、映射了几次。
 * 生产上这张表在数据库里，这里用进程内的定长表做同样的记账。 */
#define MM_TRACK 8
static struct {
    const unsigned char *base;
    long off, len, count;
} mm_track[MM_TRACK];
static int mm_track_n;

static void mm_count(const unsigned char *base, long off, long len) {
    int i;
    for (i = 0; i < mm_track_n; i++)
        if (mm_track[i].base == base && mm_track[i].off == off && mm_track[i].len == len) {
            mm_track[i].count++;
            return;
        }
    if (mm_track_n == MM_TRACK) return; /* 表满只丢记账，不影响映射 */
    mm_track[i].base = base; mm_track[i].off = off; mm_track[i].len = len;
    mm_track[i].count = 1;
    mm_track_n++;
}

long mm_map_count(const unsigned char *base, long off, long len) {
    int i;
    for (i = 0; i < mm_track_n; i++)
        if (mm_track[i].base == base && mm_track[i].off == off && mm_track[i].len == len)
            return mm_track[i].count;
    return 0;
}

/* 视图起点就是文件段起点：偏移不必按页对齐，视图长度恰为申请长度，
 * 视图之外没有可写字节。同一段文件重复映射时视图指向同一片字节，
 * 因此一处写入另一处立即可见。 */
int mm_map(mm_t *m, unsigned char *base, long off, long len, int prot) {
    m->p = NULL; m->len = 0; m->prot = 0;
    if (!base || prot <= 0 || (prot & ~3)) return 0;
    if (off < 0 || len < 0) return 0;
    if (len > 0 && off > LONG_MAX - len) return 0;

    m->p = base + off;
    m->len = len;
    m->prot = prot;
    mm_count(base, off, len);
    return 1;
}

int mm_write(mm_t *m, long at, unsigned char v) {
    if (!(m->prot & 2) || !m->p) return 0;
    if (at < 0 || at >= m->len) return 0; /* 越界写不落盘，返回失败 */
    m->p[at] = v;
    return 1;
}
