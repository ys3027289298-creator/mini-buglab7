#include "fallocate.h"
int fa_blocks(long len, int block_size) {
    if (len <= 0 || block_size <= 0) return 0;
    /* 向上取整：不足一块的尾巴也要占一块 */
    return (int)((len + (long)block_size - 1) / block_size);
}
int fa_ok(long len, int block_size, int blocks) {
    return blocks >= fa_blocks(len, block_size);
}
