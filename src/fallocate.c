#include "fallocate.h"
int fa_blocks(long len, int block_size) {
    /* 按块向上取整：末尾不满一块也占一块；空文件零块 */
    if (len <= 0 || block_size <= 0) return 0;
    long nb = len / block_size;
    if (len % block_size) nb++;
    if (nb > 0x7fffffffL) return -1; /* 溢出不静默回绕 */
    return (int)nb;
}
int fa_ok(long len, int block_size, int blocks) {
    int need = fa_blocks(len, block_size);
    if (need < 0) return 0;
    return blocks >= need;
}
