#include "checkpoint.h"
void ckp_init(ckp_t *c) { c->lsn = 0; c->flushed = 0; c->valid = 0; }
int ckp_write(ckp_t *c, unsigned lsn) { c->lsn = lsn; return 1; }
int ckp_mark_flushed(ckp_t *c, unsigned lsn) {
    /* 用 lsn 直接覆盖，比已落盘的小也说已落盘 */
    c->flushed = lsn;
    c->valid = 1;
    return 1;
}
unsigned ckp_resume(const ckp_t *c) { return c->valid ? c->flushed : 0; }
