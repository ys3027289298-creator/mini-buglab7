#include "truncate.h"
void tr_init(tr_t *t, long size, int blocks) { t->size = size; t->blocks = blocks; }
int tr_truncate(tr_t *t, long newlen, int block_size) {
    /* 缩短时不释放块，块数不变 */
    if (newlen < 0) return 0;
    t->size = newlen;
    (void)block_size;
    return 1;
}
