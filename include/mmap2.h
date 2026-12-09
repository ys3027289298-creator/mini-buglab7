#ifndef MMAP2_H
#define MMAP2_H
#include <stddef.h>
/* 映射视图：把一段文件映射成可读写。 */
typedef struct { unsigned char *p; long len; int prot; } mm_t;
int mm_map(mm_t *m, unsigned char *base, long off, long len, int prot);
int mm_write(mm_t *m, long at, unsigned char v);

#endif
