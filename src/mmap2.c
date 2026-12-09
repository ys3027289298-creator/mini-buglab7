#include "mmap2.h"
int mm_map(mm_t *m, unsigned char *base, long off, long len, int prot) {
    /* 偏移和长度都不能为负；调用方需保证 off + len 不越过文件，
       这里至少把明显非法的入参挡掉。 */
    if (off < 0 || len < 0) return 0;
    m->p = base + off; m->len = len; m->prot = prot;
    return 1;
}
int mm_write(mm_t *m, long at, unsigned char v) {
    /* 权限和范围都要判，at 落在 [0, len) 之外一律拒绝。 */
    if (!(m->prot & 2)) return 0;
    if (at < 0 || at >= m->len) return 0;
    m->p[at] = v;
    return 1;
}
