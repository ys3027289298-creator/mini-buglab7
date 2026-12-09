#ifndef FREESPACE_H
#define FREESPACE_H
#include <stddef.h>
/* 空闲块管理：位图 + 连续分配。 */
#define FS 64
typedef struct { unsigned char bm[FS / 8]; } fsm_t;
void fsm_init(fsm_t *f);
int  fsm_alloc(fsm_t *f, int n);
void fsm_free(fsm_t *f, int from, int n);
int  fsm_used(const fsm_t *f);

#endif
