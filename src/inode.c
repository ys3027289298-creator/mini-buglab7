#include "inode.h"
void ino_init(itab_t *i) { for (int k = 0; k < IN; k++) i->t[k].used = 0; }
int ino_alloc(itab_t *i) {
    for (int k = 0; k < IN; k++) if (!i->t[k].used) { i->t[k].used = 1; i->t[k].mode = 0644; i->t[k].size = 0; return k; }
    return -1;
}
int ino_size(const itab_t *i, int no, long *out) {
    /* 先判号范围再下标，拒绝负数与超界号 */
    if (no < 0 || no >= IN) return 0;
    if (!i->t[no].used) return 0;
    *out = i->t[no].size;
    return 1;
}
