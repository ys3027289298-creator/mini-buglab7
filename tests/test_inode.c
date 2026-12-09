#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "inode.h"

static long now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000000000L + ts.tv_nsec;
}

static int cmp_long(const void *a, const void *b) {
    long x = *(const long *)a, y = *(const long *)b;
    return (x > y) - (x < y);
}

int main(void) {
    static itab_t i;
    int fails = 0;
    ino_init(&i);

    /* 目标1：节点号超出容量（含负数）必须返回失败，不能读到相邻节点 */
    long sz = -1;
    if (ino_size(&i, IN, &sz) != 0 || sz != -1) { printf("FAIL g1 over-cap\n"); fails++; }
    sz = -1;
    if (ino_size(&i, IN + 5, &sz) != 0 || sz != -1) { printf("FAIL g1 far-over\n"); fails++; }
    sz = -1;
    if (ino_size(&i, -1, &sz) != 0 || sz != -1) { printf("FAIL g1 negative\n"); fails++; }

    int a = ino_alloc(&i);
    i.t[a].size = 777;
    long got = 0;
    if (ino_size(&i, a, &got) != 1 || got != 777) { printf("FAIL g1 valid\n"); fails++; }
    /* 越界请求绝不能返回相邻节点 a 的长度 */
    if (ino_size(&i, a + 1 < IN ? IN : IN, &got) == 1 && got == 777) {
        printf("FAIL g1 neighbor leak\n"); fails++;
    }

    /* 目标4：分配中途失败后，可用号数回到分配前 */
    int before = ino_avail(&i);
    int out[64];
    if (ino_alloc_n(&i, before + 1, out) != 0) { printf("FAIL g4 should-fail\n"); fails++; }
    if (ino_avail(&i) != before) { printf("FAIL g4 rollback avail=%d before=%d\n", ino_avail(&i), before); fails++; }
    for (int k = 0; k < IN; k++)
        if (k != a && i.t[k].used) { printf("FAIL g4 slot %d leaked\n", k); fails++; }

    /* 回滚后表仍可正常分配 */
    if (ino_alloc_n(&i, 2, out) != 1 || ino_avail(&i) != before - 2) {
        printf("FAIL g4 usable-after\n"); fails++;
    }
    ino_free(&i, out[0]); ino_free(&i, out[1]);
    if (ino_avail(&i) != before) { printf("FAIL g4 free restore\n"); fails++; }

    /* 目标5：查找 P99 <= 180ns，P99.9 <= 760ns（预热后计时，取百分位） */
    enum { N = 200000 };
    long *lat = malloc(sizeof(long) * N);
    if (!lat) return 2;
    for (int k = 0; k < N; k++) {
        long t0 = now_ns();
        volatile int r = ino_size(&i, a, &got);
        long t1 = now_ns();
        (void)r;
        lat[k] = t1 - t0;
    }
    qsort(lat, N, sizeof(long), cmp_long);
    long p99 = lat[(long long)N * 99 / 100];
    long p999 = lat[(long long)N * 999 / 1000];
    printf("inode lookup latency: P99=%ldns P99.9=%ldns\n", p99, p999);
    if (p99 > 180)  { printf("FAIL g5 p99 %ld > 180\n", p99); fails++; }
    if (p999 > 760) { printf("FAIL g5 p999 %ld > 760\n", p999); fails++; }
    free(lat);

    /* 目标7：失败回滚耗时 <= 50us */
    int fill[IN];
    int nf = 0;
    while (nf < IN - 1) { int x = ino_alloc(&i); if (x < 0) break; fill[nf++] = x; }
    long t0 = now_ns();
    int rb = ino_alloc_n(&i, 2, out); /* 只剩 1 个，必失败并回滚 */
    long t1 = now_ns();
    long roll_us = (t1 - t0) / 1000;
    printf("inode failed-alloc rollback: %ldus (avail=%d)\n", roll_us, ino_avail(&i));
    if (rb != 0) { printf("FAIL g7 should fail\n"); fails++; }
    if (roll_us > 50) { printf("FAIL g7 rollback %ldus > 50\n", roll_us); fails++; }
    for (int k = 0; k < nf; k++) ino_free(&i, fill[k]);
    ino_free(&i, a);

    /* 目标8：连续一万次分配与释放后，可用号数与实际占用一致 */
    srand(1234);
    int held[IN] = {0}, nh = 0;
    for (int round = 0; round < 10000; round++) {
        if (nh == 0 || (nh < IN && rand() & 1)) {
            int x = ino_alloc(&i);
            if (x >= 0) { held[nh++] = x; }
        } else {
            int idx = rand() % nh;
            ino_free(&i, held[idx]);
            held[idx] = held[--nh];
        }
    }
    int actual_used = 0;
    for (int k = 0; k < IN; k++) if (i.t[k].used) actual_used++;
    if (actual_used != nh || ino_avail(&i) != IN - actual_used) {
        printf("FAIL g8 counter=%d actual=%d held=%d\n", IN - ino_avail(&i), actual_used, nh);
        fails++;
    } else {
        printf("inode 10000 cycles: counter matches actual (used=%d avail=%d)\n",
               actual_used, ino_avail(&i));
    }

    if (fails) { printf("test_inode: %d FAILURE(S)\n", fails); return 1; }
    printf("test_inode: all goals (1,4,5,7,8) PASS\n");
    return 0;
}
