#include "fsync2.h"
void fs2_init(fs2_t *f) { for (int i = 0; i < FS2; i++) f->dirty[i] = 0; f->n = 0; }
void fs2_mark(fs2_t *f, int blk) {
    /* 块号在表内；重复标记同一块不再累加脏块数 */
    if (!f || blk < 0 || blk >= FS2) return;
    if (!f->dirty[blk]) { f->dirty[blk] = 1; f->n++; }
}
int fs2_flush(fs2_t *f) {
    int c = 0;
    for (int i = 0; i < FS2; i++) if (f->dirty[i]) { f->dirty[i] = 0; c++; }
    /* 脏块刷完后计数一并归零，而不是只涨不落 */
    f->n = 0;
    return c;
}
int fs2_dirty(const fs2_t *f) { return f ? f->n : 0; }
