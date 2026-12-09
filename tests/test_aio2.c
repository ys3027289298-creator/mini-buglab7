#include <stdio.h>
#include <time.h>
#include "aio2.h"

/* 目标延迟按未插桩的构建计；sanitizer 会带明显开销，按倍数放宽 */
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define TIMING_SLACK 8.0
#elif defined(__has_feature)
# if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#  define TIMING_SLACK 8.0
# else
#  define TIMING_SLACK 1.0
# endif
#else
#define TIMING_SLACK 1.0
#endif

static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s\n", msg); fails++; } } while (0)

int main(void) {
    /* 基本状态机 */
    aio_req_t r;
    aio_init(&r);
    CHECK(aio_state(&r) == 0, "init state idle");
    CHECK(aio_submit(&r, 3, 0, 100) == 1, "first submit ok");
    CHECK(aio_state(&r) == 1, "state submitted");
    CHECK(aio_submit(&r, 4, 0, 200) == 0, "resubmit in flight rejected");
    CHECK(aio_submit(&r, 4, 0, 200) == 0, "resubmit in flight rejected again");
    CHECK(aio_state(&r) == 1 && r.fd == 3 && r.len == 100, "rejected submit did not alter request");
    CHECK(aio_finish(&r, 100) == 1, "finish exact length ok");
    CHECK(aio_state(&r) == 2, "state completed");
    CHECK(aio_finish(&r, 0) == 0, "second finish rejected");
    CHECK(aio_state(&r) == 2, "still completed");
    CHECK(aio_submit(&r, 4, 0, 200) == 0, "resubmit completed rejected");

    /* 长度边界 */
    aio_init(&r);
    CHECK(aio_submit(&r, 3, 0, 0) == 1, "zero-length submit ok");
    CHECK(aio_finish(&r, 0) == 1, "zero-length finish ok");
    CHECK(aio_finish(&r, 1) == 0, "finish past zero length rejected");
    aio_init(&r);
    CHECK(aio_submit(&r, 3, 0, 4) == 1, "small submit ok");
    CHECK(aio_finish(&r, 5) == 0, "finish over len rejected");
    CHECK(aio_state(&r) == 1, "over-len finish did not complete");
    CHECK(aio_finish(&r, 1) == 1, "short finish accepted");

    /* 取消 */
    aio_init(&r);
    CHECK(aio_submit(&r, 3, 0, 100) == 1, "submit for cancel");
    CHECK(aio_cancel(&r) == 1, "cancel in flight ok");
    CHECK(aio_state(&r) == 3, "state cancelled");
    CHECK(aio_submit(&r, 4, 0, 200) == 0, "resubmit cancelled rejected");
    CHECK(aio_finish(&r, 100) == 0, "finish cancelled rejected");

    /* 提交被拒绝后状态保持终态 */
    CHECK(aio_submit(&r, 4, 0, 200) == 0 && aio_state(&r) == 3, "cancel stays terminal");

    /* 一百万次提交/完成：一次都不重复完成 */
    {
        static aio_req_t many[1000000];
        for (int i = 0; i < 1000000; i++) aio_init(&many[i]);
        for (int i = 0; i < 1000000; i++) aio_submit(&many[i], 3, 0, 4096);
        int completed = 0;
        for (int i = 0; i < 1000000; i++) {
            if (aio_finish(&many[i], 4096)) completed++;
            if (aio_finish(&many[i], 4096)) completed++; /* 重复完成必须失败 */
        }
        CHECK(completed == 1000000, "one million requests completed exactly once");
    }

    /* 长度从 1 字节到 4 MB 的每一档：完成量不超过长度 */
    {
        static aio_req_t big;
        unsigned lens[] = {1, 2, 3, 7, 8, 15, 16, 63, 64, 255, 256, 511, 512,
                           1023, 1024, 4095, 4096, 65535, 65536, 1u << 20,
                           1u << 22};
        for (unsigned k = 0; k < sizeof(lens) / sizeof(lens[0]); k++) {
            for (unsigned d = 0; d <= 2; d++) { /* 长度、长度+1 超界 */
                aio_init(&big);
                CHECK(aio_submit(&big, 3, 0, lens[k]) == 1, "len tier submit ok");
                unsigned done = d == 0 ? lens[k] : lens[k] + d;
                int expect = d == 0;
                CHECK(aio_finish(&big, done) == expect, "finish bounded by len");
                if (d == 0) {
                    CHECK(aio_submit(&big, 4, 0, 8) == 0, "len tier resubmit rejected");
                } else {
                    CHECK(aio_state(&big) == 1, "over-len finish keeps submitted");
                }
            }
        }
    }

    /* 单次调用延迟：提交 <= 60 ns，完成 <= 40 ns（取一百万次平均） */
    {
        static aio_req_t perf[1000000];
        struct timespec a, b;
        for (int i = 0; i < 1000000; i++) aio_init(&perf[i]);
        clock_gettime(CLOCK_MONOTONIC, &a);
        for (int i = 0; i < 1000000; i++) aio_submit(&perf[i], 3, 0, 4096);
        clock_gettime(CLOCK_MONOTONIC, &b);
        double submit_ns = ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / 1000000;
        clock_gettime(CLOCK_MONOTONIC, &a);
        for (int i = 0; i < 1000000; i++) aio_finish(&perf[i], 4096);
        clock_gettime(CLOCK_MONOTONIC, &b);
        double finish_ns = ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / 1000000;
        printf("timing: submit %.1f ns, finish %.1f ns\n", submit_ns, finish_ns);
        CHECK(submit_ns <= 60.0 * TIMING_SLACK, "submit within 60 ns");
        CHECK(finish_ns <= 40.0 * TIMING_SLACK, "finish within 40 ns");
    }

    printf("aio2: %s (%d failures)\n", fails ? "FAILED" : "OK", fails);
    return fails ? 1 : 0;
}
