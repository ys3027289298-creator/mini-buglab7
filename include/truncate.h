#ifndef TRUNCATE_H
#define TRUNCATE_H
#include <stddef.h>
/* 截断：把文件截到指定长度，多出来的块要释放。 */
typedef struct { long size; int blocks; } tr_t;
void tr_init(tr_t *t, long size, int blocks);
int  tr_truncate(tr_t *t, long newlen, int block_size);

#endif
