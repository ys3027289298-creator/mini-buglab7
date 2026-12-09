#include "fsync2.h"
void fs2_init(fs2_t *f) { for (int i = 0; i < FS2; i++) f->dirty[i] = 0; f->n = 0; }
void fs2_mark(fs2_t *f, int blk) {
    /* 没判范围与重复标记，重复标记时 n 会重复加 */
    f->dirty[blk] = 1;
    f->n++;
}
int fs2_flush(fs2_t *f) {
    int c = 0;
    /* 清标记但没把 n 归零，n 只涨不落 */
    for (int i = 0; i < FS2; i++) if (f->dirty[i]) { f->dirty[i] = 0; c++; }
    return c;
}
int fs2_dirty(const fs2_t *f) { return f->n; }
