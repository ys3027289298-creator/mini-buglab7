#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "dirent2.h"

static int failures;
#define CHECK(cond) do { \
    if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } \
} while (0)

/* 任一规模下：有几条就能按 0 基和 1 基各取到几条，越界一律失败，两套约定取到同一批条目 */
static void check_size(int count) {
    dtab2_t d;
    de2_init(&d);
    for (int k = 0; k < count; k++) CHECK(de2_add(&d, 1000 + k) == 1);
    CHECK(d.n == count);

    int v0 = -1, v1 = -1;
    /* 0 基合法区间 [0, n-1]，逐条取值且内容正确 */
    int got0 = 0;
    for (int i = 0; de2_at(&d, i, &v0) == 1; i++) {
        CHECK(v0 == 1000 + i);
        got0++;
    }
    CHECK(got0 == count);

    /* 1 基合法区间 [1, n]，取到的是同一批条目 */
    int got1 = 0;
    for (int n = 1; de2_nth(&d, n, &v1) == 1; n++) {
        CHECK(v1 == 1000 + (n - 1));
        (void)de2_at(&d, n - 1, &v0);
        CHECK(v0 == v1);
        got1++;
    }
    CHECK(got1 == count);

    /* 下标超出范围返回失败：两套约定各自的越界点都要失败 */
    CHECK(de2_at(&d, count, &v0) == 0);       /* 0 基第一个越界下标 */
    CHECK(de2_at(&d, -1, &v0) == 0);
    CHECK(de2_nth(&d, count + 1, &v1) == 0);  /* 1 基第一个越界序号 */
    CHECK(de2_nth(&d, 0, &v1) == 0);
    de2_free(&d);
}

int main(void) {
    /* 空目录：两套约定下任何下标都失败，看起来为空但不是出错 */
    dtab2_t empty;
    int v = 12345;
    de2_init(&empty);
    CHECK(de2_at(&empty, 0, &v) == 0);
    CHECK(de2_nth(&empty, 1, &v) == 0);
    CHECK(de2_nth(&empty, 0, &v) == 0);
    de2_free(&empty);

    /* 从零条到十万条，覆盖初始容量与每次倍增边界，每一档前三条验收都成立 */
    int sizes[] = {0, 1, 2, 3, 15, 16, 17, 31, 32, 33, 63, 64, 65,
                   999, 1000, 99999, 100000};
    for (size_t s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++)
        check_size(sizes[s]);

    /* 连续遍历一万个目录，每个目录的每一条都要被取到，且两遍拿到同一批条目 */
    enum { ND = 10000 };
    dtab2_t *dirs = (dtab2_t *)malloc((size_t)ND * sizeof(dtab2_t));
    CHECK(dirs != NULL);
    long total = 0;
    for (int k = 0; k < ND; k++) {
        de2_init(&dirs[k]);
        int cnt = (k % 20) + 1;  /* 每个目录 1..20 条 */
        for (int j = 0; j < cnt; j++)
            CHECK(de2_add(&dirs[k], (k % 100000) * 20 + j) == 1);
        total += cnt;
    }
    /* 每个目录第一遍取到的条目数与值，第二遍逐一比对 */
    int *first_cnt = (int *)calloc((size_t)ND, sizeof(int));
    int *first_val = (int *)malloc((size_t)20 * ND * sizeof(int));
    CHECK(first_cnt != NULL && first_val != NULL);
    long seen_first = 0, seen_second = 0;
    for (int pass = 0; pass < 2; pass++) {
        long seen = 0;
        for (int k = 0; k < ND; k++) {
            int i = 0;
            for (; de2_at(&dirs[k], i, &v) == 1; i++) {
                CHECK(v == (k % 100000) * 20 + i);
                if (pass == 0) {
                    first_cnt[k]++;
                    first_val[k * 20 + i] = v;
                } else {
                    CHECK(i < first_cnt[k] && first_val[k * 20 + i] == v);
                }
                seen++;
            }
            if (pass == 1) CHECK(i == first_cnt[k]); /* 两遍条目数一致 */
        }
        if (pass == 0) seen_first = seen; else seen_second = seen;
    }
    CHECK(seen_first == total);
    CHECK(seen_second == total);
    free(first_val);
    free(first_cnt);
    for (int k = 0; k < ND; k++) de2_free(&dirs[k]);
    free(dirs);

    /* 单次取值耗时基准：十万条目录上热路径平均不超过 25ns */
    dtab2_t big;
    de2_init(&big);
    for (int k = 0; k < 100000; k++) CHECK(de2_add(&big, k) == 1);
    struct timespec t0, t1;
    enum { REPS = 2000000 };
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int sink = 0;
    for (int r = 0; r < REPS; r++) {
        de2_at(&big, r % 100000, &v);
        sink = (sink + v) % 1000000007;  /* 防止累加溢出，同时保持结果被使用 */
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ns = ((t1.tv_sec - t0.tv_sec) * 1e9 + (t1.tv_nsec - t0.tv_nsec)) / REPS;
    printf("dirent2: de2_at avg %.2f ns/call (limit 25), sink=%d\n", ns, sink);
    CHECK(ns <= 25.0);
    de2_free(&big);

    if (failures) { printf("dirent2: %d FAILURE(S)\n", failures); return 1; }
    printf("dirent2: all checks passed (empty..100000, 0-based and 1-based, 10000 dirs x2)\n");
    return 0;
}
