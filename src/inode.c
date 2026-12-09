#include "inode.h"
void ino_init(itab_t *i) {
    for (int k = 0; k < IN; k++) i->t[k].used = 0;
    i->nfree = IN;
}
int ino_avail(const itab_t *i) { return i->nfree; }
int ino_alloc(itab_t *i) {
    for (int k = 0; k < IN; k++) if (!i->t[k].used) {
        i->t[k].used = 1; i->t[k].mode = 0644; i->t[k].size = 0;
        i->nfree--;
        return k;
    }
    return -1;
}
int ino_free(itab_t *i, int no) {
    /* 释放同样先判号范围，重复释放不重复计数 */
    if (no < 0 || no >= IN) return 0;
    if (!i->t[no].used) return 0;
    i->t[no].used = 0;
    i->nfree++;
    return 1;
}
int ino_alloc_n(itab_t *i, int n, int *out) {
    if (n <= 0 || n > i->nfree) return 0;
    int got = 0;
    for (int k = 0; k < IN && got < n; k++) {
        if (i->t[k].used) continue;
        i->t[k].used = 1; i->t[k].mode = 0644; i->t[k].size = 0;
        i->nfree--;
        out[got++] = k;
    }
    if (got < n) {
        /* 中途失败：把本次已占的号全部还回去，可用号数恢复到分配前 */
        for (int k = 0; k < got; k++) {
            i->t[out[k]].used = 0;
            i->nfree++;
        }
        return 0;
    }
    return 1;
}
int ino_size(const itab_t *i, int no, long *out) {
    /* 先判号范围：负数与超过 IN 的号一律失败，绝不直接下标 */
    if (no < 0 || no >= IN) return 0;
    if (!i->t[no].used) return 0;
    *out = i->t[no].size;
    return 1;
}
