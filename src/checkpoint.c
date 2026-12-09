#include "checkpoint.h"
void ckp_init(ckp_t *c) { c->lsn = 0; c->flushed = 0; c->valid = 0; }
int ckp_write(ckp_t *c, unsigned lsn) {
    /* 写入点只能前进，不回退检查点 */
    if (!c) return 0;
    if (lsn < c->lsn) return 0;
    c->lsn = lsn;
    return 1;
}
int ckp_mark_flushed(ckp_t *c, unsigned lsn) {
    /* 已落盘位置不能超过写入点，也不能倒退 */
    if (!c || lsn > c->lsn) return 0;
    if (c->valid && lsn < c->flushed) return 0;
    c->flushed = lsn;
    c->valid = 1;
    return 1;
}
unsigned ckp_resume(const ckp_t *c) { return c && c->valid ? c->flushed : 0; }
