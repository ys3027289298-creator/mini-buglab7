#include "truncate.h"
void tr_init(tr_t *t, long size, int blocks) { t->size = size; t->blocks = blocks; }

static int blocks_for(long len, int block_size) {
    if (len <= 0 || block_size <= 0) return 0;
    long nb = len / block_size;
    if (len % block_size) nb++;
    if (nb > 0x7fffffffL) return -1;
    return (int)nb;
}

int tr_truncate(tr_t *t, long newlen, int block_size) {
    if (newlen < 0 || block_size <= 0) return 0;
    int need = blocks_for(newlen, block_size);
    if (need < 0) return 0;
    t->size = newlen;
    /* 缩短要释放多出来的块，加长按新长度补齐块数 */
    t->blocks = need;
    return 1;
}
