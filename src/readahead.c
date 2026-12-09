#include "readahead.h"
void ra_init(ra_t *r) { r->last = -1; r->step = 0; r->n = 0; }
long ra_next(ra_t *r, long blk) {
    if (r->last >= 0) {
        long d = blk - r->last;
        /* 方向反转时丢掉旧步长，不能沿旧方向越跑越远 */
        if ((d > 0 && r->step < 0) || (d < 0 && r->step > 0)) r->step = 0;
        r->step = d;
    }
    r->last = blk;
    r->n++;
    /* 首访或方向刚切换时步长可能为 0，预读退化为当前块，方向始终与访问方向一致 */
    return blk + r->step * 4;
}
