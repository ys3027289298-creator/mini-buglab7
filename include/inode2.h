#ifndef INODE2_H
#define INODE2_H
#include <stddef.h>
#include "dirent.h"
/* 节点表：按名字哈希到桶，桶内链表。 */
#define I2B 8
#define I2N 64
typedef struct { char name[NAME_SZ]; int ino; int next; } i2ent_t;
typedef struct { i2ent_t e[I2N]; int head[I2B]; int used; } i2tab_t;
void i2_init(i2tab_t *t);
int  i2_add(i2tab_t *t, const char *name, int ino);
int  i2_find(const i2tab_t *t, const char *name);
int  i2_remove(i2tab_t *t, const char *name);

#endif
