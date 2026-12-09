#include "truncate.h"
void tr_init(tr_t *t, long size, int blocks) { t->size = size; t->blocks = blocks; }
int tr_truncate(tr_t *t, long newlen, int block_size) {
    if (newlen < 0 || block_size <= 0) return 0;
    t->size = newlen;
    /* 缩短时按新长度重算块数，多出来的块要释放；
       增长时按向上取整补到所需块数。 */
    long need = newlen == 0 ? 0 : (newlen + block_size - 1) / block_size;
    t->blocks = (int)need;
    return 1;
}
