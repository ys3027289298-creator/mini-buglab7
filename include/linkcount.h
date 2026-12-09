#ifndef LINKCOUNT_H
#define LINKCOUNT_H
#include <stddef.h>
/* 硬链接计数：加一减一，归零删节点。 */
typedef struct { int nlink; int alive; } link_t;
void lk_init(link_t *l);
void lk_inc(link_t *l);
int  lk_dec(link_t *l);
int  lk_alive(const link_t *l);

#endif
