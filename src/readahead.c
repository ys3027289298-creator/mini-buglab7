#include "readahead.h"
void ra_init(ra_t *r) { r->last = -1; r->step = 0; r->n = 0; }
long ra_next(ra_t *r, long blk) {
    if (!r) return 0;
    if (r->last >= 0) {
        long step = blk - r->last;
        /* 倒退访问不预读，避免越退越远 */
        if (step < 0) step = 0;
        r->step = step;
    }
    r->last = blk;
    r->n++;
    return blk + r->step * 4;
}
