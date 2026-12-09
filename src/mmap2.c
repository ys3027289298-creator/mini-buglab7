#include "mmap2.h"
int mm_map(mm_t *m, unsigned char *base, long off, long len, int prot) {
    /* off 没有按页对齐，也没判 off + len 是否越过文件 */
    m->p = base + off; m->len = len; m->prot = prot;
    return 1;
}
int mm_write(mm_t *m, long at, unsigned char v) {
    /* 只判了 prot 没判 at 范围 */
    if (!(m->prot & 2)) return 0;
    m->p[at] = v;
    return 1;
}
