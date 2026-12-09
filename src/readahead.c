#include "readahead.h"
void ra_init(ra_t *r) { r->last = -1; r->step = 0; r->n = 0; }
long ra_next(ra_t *r, long blk) {
    /* 步长保留方向但限制幅度：倒退访问只向回预读一格，
       不能把一个负差值无限放大成越跑越远的预读。 */
    if (r->last >= 0) {
        long d = blk - r->last;
        if (d >= 0) r->step = (d > 1) ? 1 : d;
        else        r->step = -1;
    }
    r->last = blk;
    r->n++;
    return blk + r->step;
}
