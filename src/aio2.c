#include "aio2.h"
int aio_submit(aio_req_t *r, int fd, unsigned long off, unsigned len) {
    /* 只有空闲(0)的请求可提交；已完成(2)或在途(1)的重复提交一律拒绝，
       否则会覆盖掉一个还没被取走结果的请求。 */
    if (r->state != 0) return 0;
    r->fd = fd; r->off = off; r->len = len;
    r->state = 1;
    return 1;
}
int aio_finish(aio_req_t *r, unsigned done) {
    /* 必须在途、且完成量不能超过请求长度，否则返回错误而不是悄悄吞掉。 */
    if (r->state != 1 || done > r->len) return 0;
    r->state = 2;
    return 1;
}
int aio_state(const aio_req_t *r) { return r->state; }
