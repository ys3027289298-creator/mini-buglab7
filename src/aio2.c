#include "aio2.h"
int aio_submit(aio_req_t *r, int fd, unsigned long off, unsigned len) {
    /* 已完成的请求不能重复提交；提交前先做基本参数检查 */
    if (!r || r->state == 2 || fd < 0) return 0;
    r->state = 1; r->fd = fd; r->off = off; r->len = len;
    return 1;
}
int aio_finish(aio_req_t *r, unsigned done) {
    /* 只有已提交的请求能完成，且完成量不超过请求长度 */
    if (!r || r->state != 1 || done > r->len) return 0;
    r->state = 2;
    return 1;
}
int aio_state(const aio_req_t *r) { return r ? r->state : 0; }
