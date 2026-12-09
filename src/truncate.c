#include "truncate.h"
void tr_init(tr_t *t, long size, int blocks) { t->size = size; t->blocks = blocks; }
int tr_truncate(tr_t *t, long newlen, int block_size) {
    if (newlen < 0 || block_size <= 0) return 0;
    t->size = newlen;
    /* 缩短时按新长度重新计算块数，多出来的块释放；扩张时块数只增不减 */
    int need = (int)((newlen + block_size - 1) / block_size);
    if (need < t->blocks) t->blocks = need;
    return 1;
}
