#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "fallocate.h"

#define BS 4096
#define MAXLEN (4 * 1024 * 1024)

static int failures = 0;

#define CHECK(cond, ...) do { \
    if (!(cond)) { printf("FAIL: " __VA_ARGS__); putchar('\n'); failures++; } \
} while (0)

/* 模拟写满再读回：按块数开缓冲区，写 len 个字节，读回应等于 len */
static long roundtrip(long len, int block_size) {
    int blocks = fa_blocks(len, block_size);
    size_t cap = (size_t)blocks * (size_t)block_size;
    if (cap < (size_t)len) return -1; /* 越界：写不下 */
    unsigned char *buf = malloc(cap ? cap : 1);
    memset(buf, 0xA5, (size_t)len);
    long got = 0;
    for (long i = 0; i < len; i++)
        got += (buf[i] == 0xA5);
    free(buf);
    return got;
}

int main(void) {
    /* 指标 1/2：非整数倍要向上取整 */
    CHECK(fa_blocks(4097, BS) == 2, "4097 -> %d blocks, expect 2", fa_blocks(4097, BS));
    CHECK(fa_blocks(100, BS) == 1, "100 -> %d blocks, expect 1", fa_blocks(100, BS));
    /* 指标 3：长度为零不占块 */
    CHECK(fa_blocks(0, BS) == 0, "0 -> %d blocks, expect 0", fa_blocks(0, BS));
    /* 指标 4：整数倍不多不少 */
    CHECK(fa_blocks(8192, BS) == 2, "8192 -> %d blocks, expect 2", fa_blocks(8192, BS));
    CHECK(fa_blocks(BS, BS) == 1, "4096 -> %d blocks, expect 1", fa_blocks(BS, BS));
    /* fa_ok 与块数一致 */
    CHECK(!fa_ok(4097, BS, 1), "fa_ok(4097, 1 block) should be 0");
    CHECK(fa_ok(4097, BS, 2), "fa_ok(4097, 2 blocks) should be 1");

    /* 指标 5/6/7：0 到 4MiB 抽样——写满读回长度相等，块数不少于所需 */
    for (long len = 0; len <= MAXLEN; len += 1 + (len % 997)) {
        int blocks = fa_blocks(len, BS);
        long need = (len + BS - 1) / BS;
        CHECK(blocks >= need, "len=%ld blocks=%d < need=%ld", len, blocks, need);
        if (len % BS == 0)
            CHECK(blocks == len / BS, "len=%ld exact multiple, blocks=%d", len, blocks);
        long got = roundtrip(len, BS);
        CHECK(got == len, "len=%ld roundtrip got %ld", len, got);
        if (failures > 20) { printf("too many failures, stop\n"); return 1; }
    }

    /* 指标 8：单次预分配不超过 50us */
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    volatile long acc = 0;
    for (long len = 0; len <= MAXLEN; len++)
        acc += fa_blocks(len, BS);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double per_call_us = ((t1.tv_sec - t0.tv_sec) * 1e6 + (t1.tv_nsec - t0.tv_nsec) / 1e3)
                         / (MAXLEN + 1);
    printf("avg fa_blocks: %.4f us/call (limit 50)\n", per_call_us);
    CHECK(per_call_us < 50.0, "per-call %.4f us exceeds 50 us", per_call_us);

    if (failures) { printf("fallocate: %d FAILURES\n", failures); return 1; }
    printf("fallocate: all checks passed\n");
    return 0;
}
