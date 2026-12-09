#include "aio2.h"
int aio_submit(aio_req_t *r, int fd, unsigned long off, unsigned len) {
    /* 只有空闲态(0)才能提交，进行中(1)或已完成(2)的请求拒绝重复提交 */
    if (r->state != 0) return 0;
    r->fd = fd; r->off = off; r->len = len;
    r->state = 1;
    return 1;
}
int aio_finish(aio_req_t *r, unsigned done) {
    /* 只有进行中的请求能完成，完成量不得超过请求长度 */
    if (r->state != 1) return 0;
    if (done > r->len) return 0;
    r->state = 2;
    return 1;
}
int aio_state(const aio_req_t *r) { return r->state; }
