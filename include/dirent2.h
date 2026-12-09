#ifndef DIRENT2_H
#define DIRENT2_H
#include <stddef.h>
/* 目录遍历：按序号取第 n 项。 */
#define DE2 16
typedef struct { int ino[DE2]; int n; } dtab2_t;
void de2_init(dtab2_t *d);
int  de2_add(dtab2_t *d, int ino);
int  de2_at(const dtab2_t *d, int i, int *ino);

#endif
