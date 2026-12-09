#include "checkpoint.h"
void ckp_init(ckp_t *c) { c->lsn = 0; c->flushed = 0; c->valid = 0; }
int ckp_write(ckp_t *c, unsigned lsn) { c->lsn = lsn; return 1; }
int ckp_mark_flushed(ckp_t *c, unsigned lsn) {
    /* 已落盘位置只能单调推进：比当前位置小的 lsn 说明有数据还没真正落盘，
       不能反向覆盖，否则崩溃恢复会从错误的位置开始丢数据。 */
    if (c->valid && lsn < c->flushed) return 0;
    c->flushed = lsn;
    c->valid = 1;
    return 1;
}
unsigned ckp_resume(const ckp_t *c) { return c->valid ? c->flushed : 0; }
