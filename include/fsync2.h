#ifndef FSYNC2_H
#define FSYNC2_H
#include <stddef.h>
/* 落盘：记脏块，刷的时候清标记。 */
#define FS2 32
typedef struct { unsigned char dirty[FS2]; int n; } fs2_t;
void fs2_init(fs2_t *f);
void fs2_mark(fs2_t *f, int blk);
int  fs2_flush(fs2_t *f);
int  fs2_dirty(const fs2_t *f);

#endif
