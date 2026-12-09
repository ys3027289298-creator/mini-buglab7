#include "readahead.h"
void ra_init(ra_t *r) { r->last = -1; r->step = 0; r->n = 0; }
long ra_next(ra_t *r, long blk) {
    /* 步长用差值算但没判正负，倒退访问时预读往前，越来越远 */
    if (r->last >= 0) r->step = blk - r->last;
    r->last = blk;
    r->n++;
    return blk + r->step * 4;
}
