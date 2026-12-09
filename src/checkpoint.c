#include "checkpoint.h"
void ckp_init(ckp_t *c) { c->lsn = 0; c->flushed = 0; c->valid = 0; }
int ckp_write(ckp_t *c, unsigned lsn) { c->lsn = lsn; return 1; }
int ckp_mark_flushed(ckp_t *c, unsigned lsn) {
    /* 已落盘位置只能单调前进：回退的 lsn 说明这一批还没真正落盘，拒绝 */
    if (c->valid && lsn < c->flushed) return 0;
    if (lsn < c->lsn) return 0;
    c->flushed = lsn;
    c->valid = 1;
    return 1;
}
unsigned ckp_resume(const ckp_t *c) { return c->valid ? c->flushed : 0; }
