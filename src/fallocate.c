#include "fallocate.h"
int fa_blocks(long len, int block_size) {
    /* 除法向下取整，尾巴那块没算 */
    return (int)(len / block_size);
}
int fa_ok(long len, int block_size, int blocks) {
    return blocks >= fa_blocks(len, block_size);
}
