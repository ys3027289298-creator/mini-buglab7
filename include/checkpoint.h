#ifndef CHECKPOINT_H
#define CHECKPOINT_H
#include <stddef.h>
/* 检查点：记下已落盘的位置，重启从这里恢复。 */
typedef struct { unsigned lsn; unsigned flushed; int valid; } ckp_t;
void ckp_init(ckp_t *c);
int  ckp_write(ckp_t *c, unsigned lsn);
int  ckp_mark_flushed(ckp_t *c, unsigned lsn);
unsigned ckp_resume(const ckp_t *c);

#endif
