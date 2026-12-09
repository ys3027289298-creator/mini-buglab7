#include <stddef.h>
/* 异步 IO 请求：提交与完成的状态机。
 *   0 空闲（可提交）  1 已提交  2 已完成  3 已取消
 * 状态一旦离开空闲就不能回到空闲；已提交/已完成/已取消的请求不能再提交。
 * 完成以请求长度为上限，且每个请求最多完成一次。 */
enum {
    AIO_IDLE      = 0,
    AIO_SUBMITTED = 1,
    AIO_COMPLETED = 2,
    AIO_CANCELLED = 3
};
typedef struct { int state; int fd; unsigned long off; unsigned len; } aio_req_t;
void aio_init(aio_req_t *r);
int  aio_submit(aio_req_t *r, int fd, unsigned long off, unsigned len);
int  aio_finish(aio_req_t *r, unsigned done);
int  aio_cancel(aio_req_t *r);
int  aio_state(const aio_req_t *r);
