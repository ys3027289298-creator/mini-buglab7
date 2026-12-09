#include "aio2.h"

/* 状态迁移只允许：
 *   IDLE -> CLAIMED -> SUBMITTED -> COMPLETED
 *                              \-> CANCELLED
 * 任何离开 IDLE 的状态都不能再提交；COMPLETED / CANCELLED 是终态，
 * 重新提交会被拒绝。提交、完成、取消都用原子的比较交换抢占状态，
 * 并发的调用者中只有一个能成功，因此每个请求最多被完成一次。
 *
 * CLAIMED 是提交者的短暂独占态：先抢占状态再写 fd/off/len，
 * 这样并发的重复提交不会覆盖已提交请求的字段。
 */
enum { AIO_CLAIMED = 4 };

void aio_init(aio_req_t *r) {
    r->fd = 0; r->off = 0; r->len = 0;
    __atomic_store_n(&r->state, AIO_IDLE, __ATOMIC_RELEASE);
}

int aio_submit(aio_req_t *r, int fd, unsigned long off, unsigned len) {
    int expected = AIO_IDLE;
    if (!__atomic_compare_exchange_n(&r->state, &expected, AIO_CLAIMED, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return 0; /* 已在飞、已完成或已取消：拒绝重复提交 */
    r->fd = fd;
    r->off = off;
    r->len = len;
    __atomic_store_n(&r->state, AIO_SUBMITTED, __ATOMIC_RELEASE);
    return 1;
}

int aio_finish(aio_req_t *r, unsigned done) {
    if (__atomic_load_n(&r->state, __ATOMIC_ACQUIRE) != AIO_SUBMITTED)
        return 0; /* 未提交、已完成或已取消：拒绝，避免二次完成通知 */
    if (done > r->len)
        return 0; /* 完成量不能超过请求长度 */
    int expected = AIO_SUBMITTED;
    if (!__atomic_compare_exchange_n(&r->state, &expected, AIO_COMPLETED, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return 0; /* 并发完成或取消抢先把状态改走，本次失败 */
    return 1;
}

int aio_cancel(aio_req_t *r) {
    int expected = AIO_SUBMITTED;
    if (!__atomic_compare_exchange_n(&r->state, &expected, AIO_CANCELLED, 0,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return 0;
    return 1;
}

int aio_state(const aio_req_t *r) {
    int s = __atomic_load_n(&r->state, __ATOMIC_ACQUIRE);
    /* CLAIMED 只是提交过程中的内部独占态，对外按“已提交”显示 */
    return s == AIO_CLAIMED ? AIO_SUBMITTED : s;
}
