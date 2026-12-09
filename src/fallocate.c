#include "fallocate.h"
int fa_blocks(long len, int block_size) {
    /* 向上取整：不足一块也要占一块；len 为 0 时不占块 */
    if (len <= 0)
        return 0;
    return (int)((len + block_size - 1) / block_size);
}
int fa_ok(long len, int block_size, int blocks) {
    return blocks >= fa_blocks(len, block_size);
}
