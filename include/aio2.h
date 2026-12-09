#ifndef AIO2_H
#define AIO2_H
#include <stddef.h>
/* 异步 IO 请求：提交与完成的状态机。 */
typedef struct { int state; int fd; unsigned long off; unsigned len; } aio_req_t;
int  aio_submit(aio_req_t *r, int fd, unsigned long off, unsigned len);
int  aio_finish(aio_req_t *r, unsigned done);
int  aio_state(const aio_req_t *r);

#endif
