#include "mmap2.h"
int mm_map(mm_t *m, unsigned char *base, long off, long len, int prot) {
    /* 偏移与长度都必须非负，基址不能凭空造出视图 */
    if (!m || !base || off < 0 || len < 0 || len > 0x7fffffffL) return 0;
    m->p = base + off; m->len = len; m->prot = prot;
    return 1;
}
int mm_write(mm_t *m, long at, unsigned char v) {
    /* 写点必须在 [0, len) 内，且映射可写 */
    if (!m || !(m->prot & 2) || at < 0 || at >= m->len) return 0;
    m->p[at] = v;
    return 1;
}
