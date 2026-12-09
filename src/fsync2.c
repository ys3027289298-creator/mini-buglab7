#include "fsync2.h"
void fs2_init(fs2_t *f) { for (int i = 0; i < FS2; i++) f->dirty[i] = 0; f->n = 0; }
void fs2_mark(fs2_t *f, int blk) {
    /* 越界块拒绝；同一块重复标记不重复计数 */
    if (blk < 0 || blk >= FS2) return;
    if (f->dirty[blk]) return;
    f->dirty[blk] = 1;
    f->n++;
}
int fs2_flush(fs2_t *f) {
    int c = 0;
    for (int i = 0; i < FS2; i++) if (f->dirty[i]) { f->dirty[i] = 0; c++; }
    /* 刷完后脏块计数归零 */
    f->n = 0;
    return c;
}
int fs2_dirty(const fs2_t *f) { return f->n; }
