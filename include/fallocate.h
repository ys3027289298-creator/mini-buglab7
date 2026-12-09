#ifndef FALLOCATE_H
#define FALLOCATE_H
#include <stddef.h>
/* 预分配：给定长度与块大小，返回需要的块数。 */
int fa_blocks(long len, int block_size);
/* 判断预分配是否够 */
int fa_ok(long len, int block_size, int blocks);

#endif
