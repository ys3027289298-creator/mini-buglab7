#ifndef INODE_H
#define INODE_H
#include <stddef.h>
/* 索引节点：按号取，号范围固定。 */
#define IN 32
typedef struct { int used; int mode; long size; } ino_t2;
typedef struct { ino_t2 t[IN]; } itab_t;
void ino_init(itab_t *i);
int  ino_alloc(itab_t *i);
int  ino_size(const itab_t *i, int no, long *out);

#endif
