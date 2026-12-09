#ifndef BLOCKMAP_H
#define BLOCKMAP_H
#include <stddef.h>
/* 逻辑块到物理块的映射。 */
#define BM 32
typedef struct { int phys[BM]; } bmap2_t;
void bm2_init(bmap2_t *b);
int  bm2_set(bmap2_t *b, int logic, int phys);
int  bm2_get(const bmap2_t *b, int logic, int *phys);

#endif
