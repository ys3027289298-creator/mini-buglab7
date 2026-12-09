#include "inode.h"
void ino_init(itab_t *i) { for (int k = 0; k < IN; k++) i->t[k].used = 0; }
int ino_alloc(itab_t *i) {
    for (int k = 0; k < IN; k++) if (!i->t[k].used) { i->t[k].used = 1; i->t[k].mode = 0644; i->t[k].size = 0; return k; }
    return -1;
}
int ino_size(const itab_t *i, int no, long *out) {
    /* 号必须在 [0, IN) 内，越界号是无效查询而不是读数组外 */
    if (!i || !out || no < 0 || no >= IN) return 0;
    if (!i->t[no].used) return 0;
    *out = i->t[no].size;
    return 1;
}
