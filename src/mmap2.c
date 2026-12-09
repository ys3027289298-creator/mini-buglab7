#include "mmap2.h"
int mm_map(mm_t *m, unsigned char *base, long off, long len, int prot) {
    /* 偏移与长度必须非负，视图起点合法 */
    if (off < 0 || len < 0 || base == 0) return 0;
    m->p = base + off; m->len = len; m->prot = prot;
    return 1;
}
int mm_write(mm_t *m, long at, unsigned char v) {
    /* 既要可写权限，也要落在视图长度内 */
    if (!(m->prot & 2)) return 0;
    if (at < 0 || at >= m->len) return 0;
    m->p[at] = v;
    return 1;
}
