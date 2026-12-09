#include "aio2.h"
int aio_submit(aio_req_t *r, int fd, unsigned long off, unsigned len) {
    /* 提交时不判当前状态，重复提交会覆盖已完成的请求 */
    r->state = 1; r->fd = fd; r->off = off; r->len = len;
    return 1;
}
int aio_finish(aio_req_t *r, unsigned done) {
    /* 完成量超过请求长度也接受 */
    (void)done;
    r->state = 2;
    return 1;
}
int aio_state(const aio_req_t *r) { return r->state; }
