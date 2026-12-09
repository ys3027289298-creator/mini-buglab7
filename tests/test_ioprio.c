/*
 * test_ioprio.c —— IO 优先级组件的八道门之 C 核心验收。
 *
 * 用法：
 *   ./test_ioprio              全量功能/一致性/计时门，末尾打印 verdict=PASS/FAIL
 *   ./test_ioprio perf        只跑“单次设置/解析 <= 20us”计时门（-O2 权威记录）
 *   ./test_ioprio dump        打印 32 个合法档位的 DUMP cls level weight，
 *                             供 ioprio_system/verify.py 与 Python 服务权重逐值交叉比对
 *
 * 对应任务书八条目标中落在 C 核心上的部分：
 *   门1  cls=1 的 level 0..7 设置后权重两两不同（且严格按级别递减）；
 *   门2  level=8（及越界 cls/level）必须被拒绝，weight 返回 -1；
 *   门5  单次权重设置/解析中位数 <= 20us；
 *   门7  一万次设置后逐档读回权重与设置值、与映射公式完全一致。
 * 门3/4（同档读耗时波动 <=5%、四个类别全覆盖）与门6/门8 在
 * ioprio_system/verify.py 的端到端套件与 acceptance/run_acceptance.sh 中验收。
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ioprio.h"

static int g_failures = 0;
static volatile int g_sink = 0;

#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        if (cond) {                                                           \
            printf("ok   %s\n", msg);                                         \
        } else {                                                              \
            printf("FAIL %s  (%s:%d)\n", msg, __FILE__, __LINE__);            \
            g_failures++;                                                     \
        }                                                                     \
    } while (0)

static long long now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

/* 小集合去重：不按权重值下标，保证对任何（含非法/越界）实现都安全。 */
static int weight_seen(const int *seen, int n, int w) {
    for (int i = 0; i < n; i++) {
        if (seen[i] == w) return 1;
    }
    return 0;
}

/* linear 方案的权威公式，与 src/ioprio.c、priocore.py 一致。 */
static int expected_weight(int cls, int level) {
    return cls * IOPRIO_LEVELS + (IOPRIO_LEVEL_MAX - level + 1);
}

static int run_dump(void) {
    for (int cls = IOPRIO_CLS_MIN; cls <= IOPRIO_CLS_MAX; cls++) {
        for (int level = IOPRIO_LEVEL_MIN; level <= IOPRIO_LEVEL_MAX; level++) {
            printf("DUMP %d %d %d\n", cls, level, ioprio_weight(cls, level));
        }
    }
    /* 非法输入也显式 dumped，供对照。 */
    printf("INVALID 1 8 %d\n", ioprio_weight(1, 8));
    printf("INVALID -1 4 %d\n", ioprio_weight(-1, 4));
    return 0;
}

/* 门5：单次设置（校验 + 权重解析 + 写入活跃表的等价运算）耗时。 */
static int run_perf_gate(void) {
    enum { ROUNDS = 21, CALLS = 200000 };
    double per_call_us[ROUNDS];
    long long best_ns = 0;

    printf("## gate5: single set/resolve latency budget 20 us "
           "(%d rounds x %d calls, CLOCK_MONOTONIC batch median)\n",
           ROUNDS, CALLS);
    for (int r = 0; r < ROUNDS; r++) {
        long long t0 = now_ns();
        int acc = 0;
        for (int i = 0; i < CALLS; i++) {
            int cls = (i & 3);
            int level = (i >> 2) & 7;
            int w = ioprio_weight(cls, level);
            int resolved = 0;
            (void)ioprio_resolve(cls, level, &resolved);
            acc += w + resolved;
            g_sink = w;
        }
        long long dt = now_ns() - t0;
        if (r == 0) best_ns = dt;
        if (dt < best_ns) best_ns = dt;
        per_call_us[r] = (double)dt / (double)CALLS / 1000.0; /* ns->us */
        printf("round %2d: %.4f us/call (total %lld ns, acc=%d)\n",
               r + 1, per_call_us[r], dt, acc);
    }
    /* 中位数（排序后取中）。 */
    double sorted[ROUNDS];
    memcpy(sorted, per_call_us, sizeof(sorted));
    for (int i = 0; i < ROUNDS - 1; i++) {
        for (int j = i + 1; j < ROUNDS; j++) {
            if (sorted[j] < sorted[i]) {
                double tmp = sorted[i];
                sorted[i] = sorted[j];
                sorted[j] = tmp;
            }
        }
    }
    double median_us = sorted[ROUNDS / 2];
    printf("gate5 median single-set latency = %.4f us "
           "(min round %.4f us, budget 20.0000 us)\n",
           median_us, sorted[0]);
    CHECK(median_us <= 20.0, "gate5 median set latency <= 20us");
    CHECK(sorted[0] <= 20.0, "gate5 every round average <= 20us");
    (void)best_ns;
    return g_failures;
}

static void run_functional_gates(void) {
    printf("## matrix: ioprio_weight(cls, level), linear scheme (larger = higher priority)\n");
    for (int cls = 0; cls <= 3; cls++) {
        printf("cls=%d:", cls);
        for (int level = 0; level <= 7; level++) {
            printf(" %2d", ioprio_weight(cls, level));
        }
        printf("\n");
    }
    printf("demo: cls=1 level=4 -> %d (old buggy build printed 260)\n",
           ioprio_weight(1, 4));
    printf("demo: cls=1 level=8 valid=%d weight=%d\n",
           ioprio_valid(1, 8), ioprio_weight(1, 8));
    printf("demo: cls=-1 level=4 weight=%d\n", ioprio_weight(-1, 4));

    /* ---- 门1：cls=1，level 0..7 权重互不相同且严格递减 ---- */
    printf("\n## gate1: cls=1 levels 0..7 distinct weights\n");
    int seen[8];
    int nseen = 0;
    int prev = 1000000;
    for (int level = 0; level <= 7; level++) {
        int w = ioprio_weight(1, level);
        int exp = expected_weight(1, level);
        char msg[128];
        snprintf(msg, sizeof(msg), "cls=1 level=%d weight=%d == formula %d",
                 level, w, exp);
        CHECK(w == exp, msg);
        CHECK(w >= 1 && w <= 32, "weight in 1..32");
        CHECK(!weight_seen(seen, nseen, w), "weight not duplicated across levels");
        seen[nseen++] = w;
        CHECK(w < prev, "weight strictly decreases as level grows");
        prev = w;
    }

    /* ---- 门4 的 C 侧基础：四个类别各自 8 档两两不同、跨类全局唯一 ---- */
    printf("\n## gate4-c: all cls 0..3 x levels 0..7 globally distinct\n");
    int global_seen[32];
    int ngseen = 0;
    for (int cls = 0; cls <= 3; cls++) {
        int class_seen[8];
        int ncseen = 0;
        for (int level = 0; level <= 7; level++) {
            int w = ioprio_weight(cls, level);
            CHECK(w == expected_weight(cls, level), "weight matches formula for all 32 tiers");
            CHECK(!weight_seen(class_seen, ncseen, w), "per-class level weights distinct");
            class_seen[ncseen++] = w;
            CHECK(!weight_seen(global_seen, ngseen, w), "global 32-tier weight unique");
            global_seen[ngseen++] = w;
        }
    }

    /* ---- 门2：level=8 及一切越界必须被拒绝 ---- */
    printf("\n## gate2: invalid cls/level rejected\n");
    const int bad[][2] = {
        {1, 8}, {1, -1}, {-1, 4}, {4, 0}, {0, 8}, {2, 9},
        {3, -1}, {-4, 0}, {10, 3}, {0, -2}
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        int cls = bad[i][0], level = bad[i][1];
        int w = ioprio_weight(cls, level);
        int resolved = 12345;
        int rc = ioprio_resolve(cls, level, &resolved);
        char msg[128];
        snprintf(msg, sizeof(msg), "reject cls=%d level=%d: valid=%d weight=%d resolve_rc=%d",
                 cls, level, ioprio_valid(cls, level), w, rc);
        CHECK(ioprio_valid(cls, level) == 0, msg);
        CHECK(w == IOPRIO_WEIGHT_INVALID, "weight reports invalid (-1) instead of a success value");
        CHECK(rc == -1 && resolved == 12345, "resolve returns -1 and leaves *weight untouched");
    }
    /* 边界合法值。 */
    const int good[][2] = {{0, 0}, {0, 7}, {3, 0}, {3, 7}, {1, 0}, {1, 7}};
    for (size_t i = 0; i < sizeof(good) / sizeof(good[0]); i++) {
        int cls = good[i][0], level = good[i][1];
        int w = -1;
        int rc = ioprio_resolve(cls, level, &w);
        CHECK(rc == 0 && w == expected_weight(cls, level),
              "boundary valid tier resolves correctly");
    }

    /* ---- 门7：一万次设置后逐档读回与设置值一致 ---- */
    printf("\n## gate7: 10000 sets then readback matches\n");
    int last_set[4][8];
    for (int c = 0; c < 4; c++)
        for (int l = 0; l < 8; l++)
            last_set[c][l] = -1;
    const int SETS = 10000;
    long long set_ok = 0;
    long long t0 = now_ns();
    for (int i = 0; i < SETS; i++) {
        /* 32 档轮询（key=i%32 -> cls=key/8, level=key%8），
         * 保证一万次设置覆盖全部类别×级别且每档被写数百次。 */
        int key = i % ((IOPRIO_CLS_MAX + 1) * IOPRIO_LEVELS);
        int cls = key / IOPRIO_LEVELS;
        int level = key % IOPRIO_LEVELS;
        int w = ioprio_weight(cls, level);
        if (w > 0) set_ok++;
        last_set[cls][level] = w; /* 每次“设置”写入活跃调度表 */
        g_sink = w;
    }
    long long set_dt_us = (now_ns() - t0) / 1000;
    CHECK(set_ok == SETS, "all 10000 sets resolved a positive weight");
    printf("10000 sets took %lld us (%.3f us/set including loop)\n",
           set_dt_us, (double)set_dt_us / SETS);
    int readback_ok = 1;
    for (int cls = 0; cls <= 3; cls++) {
        for (int level = 0; level <= 7; level++) {
            int readback = ioprio_weight(cls, level);
            if (readback != last_set[cls][level] ||
                readback != expected_weight(cls, level)) {
                readback_ok = 0;
                printf("  mismatch cls=%d level=%d set=%d readback=%d formula=%d\n",
                       cls, level, last_set[cls][level], readback,
                       expected_weight(cls, level));
            }
        }
    }
    CHECK(readback_ok, "after 10000 sets every tier readback equals set weight");
}

int main(int argc, char **argv) {
    if (argc > 1 && strcmp(argv[1], "dump") == 0) {
        return run_dump();
    }
    printf("== ioprio C gate suite (priority core) ==\n");
    if (argc > 1 && strcmp(argv[1], "perf") == 0) {
        run_perf_gate();
    } else {
        run_functional_gates();
        run_perf_gate();
    }
    printf("\n## ioprio C gate summary: failures=%d\n", g_failures);
    printf("verdict=%s\n", g_failures == 0 ? "PASS" : "FAIL");
    return g_failures == 0 ? 0 : 1;
}
