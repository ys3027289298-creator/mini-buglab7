/*
 * test_node_accept.c —— 节点表（inode2）八条验收项的独立探针。
 *
 * 用法：
 *   ./test_node_accept            # 跑全部验收项（Makefile 构建时无参数）
 *   ./test_node_accept func       # 只跑功能项（不含百万规模与耗时）
 *   ./test_node_accept latency    # 只跑 0..64 长度档的 60ns 延迟矩阵
 *   ./test_node_accept million    # 只跑一百万随机名字规模项
 *
 * 严格的 60ns 判定在 -O2 无消毒构建下生效（与验证脚本编译探针的方式一致：
 *   gcc -O2 -D_POSIX_C_SOURCE=200809L -Iinclude \
 *       tests/test_node_accept.c src/inode2.c -o /tmp/node_accept
 * Makefile 的 -O0 / sanitizer 构建按倍数放宽，避免把插桩开销误判为回归。
 * 任何一项失败都返回非零退出码。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

#include "inode2.h"

static int g_fail = 0;
static int g_checks = 0;
#define CHECK(cond, msg) do { \
    ++g_checks; \
    if (!(cond)) { printf("  [FAIL] %s (line %d)\n", msg, __LINE__); ++g_fail; } \
} while (0)

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define LAT_LIMIT_NS 960.0
#elif defined(__has_feature)
# if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#  define LAT_LIMIT_NS 960.0
# else
#  define LAT_LIMIT_NS 60.0
# endif
#elif defined(__OPTIMIZE__)
#define LAT_LIMIT_NS 60.0
#else
#define LAT_LIMIT_NS 200.0
#endif

static double now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static uint64_t splitmix64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

/* 确定性生成第 i 个随机名字：长度 8..64，前 8 字节为唯一序号。 */
static size_t gen_name(uint64_t i, unsigned char *buf) {
    uint64_t r = splitmix64(i ^ 0x5eed1234ULL);
    size_t len = 8 + (size_t)(r % 57);
    memcpy(buf, &i, sizeof(i));
    uint64_t s = splitmix64(i ^ 0xabcdefULL);
    for (size_t j = 8; j < len; ++j) {
        s = splitmix64(s);
        buf[j] = (unsigned char)(s >> 56);
    }
    return len;
}

/* 一批 iters 次查询的平均纳秒数。 */
static double batch_avg_ns(const i2tab_t *t, const unsigned char *k, size_t len,
                          long iters) {
    int64_t id = 0, sink = 0;
    double t0 = now_ns();
    for (long i = 0; i < iters; ++i) {
        i2_find_len(t, k, len, &id);
        sink += id;
    }
    double t1 = now_ns();
    (void)sink; /* 累加查询结果，阻止死代码消除 */
    return (t1 - t0) / (double)iters;
}

static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

/* 多次批平均的中位数（另返回最小值），抗调度抖动。 */
static double median_ns(const i2tab_t *t, const unsigned char *k, size_t len,
                        long iters, int reps, double *best_out) {
    double v[16];
    if (reps > 16) reps = 16;
    int64_t id = 0;
    for (int i = 0; i < 20000; ++i)
        i2_find_len(t, k, len, &id); /* 预热，使哈希/桶/节点进入缓存 */
    double best = 1e18;
    for (int r = 0; r < reps; ++r) {
        v[r] = batch_avg_ns(t, k, len, iters);
        if (v[r] < best) best = v[r];
    }
    qsort(v, (size_t)reps, sizeof(double), cmp_double);
    if (best_out) *best_out = best;
    return v[reps / 2];
}

/* ============ 需求 1：哈希覆盖全部字节（逐字节翻转都改变哈希） ============ */
static void check_hash_covers_all_bytes(void) {
    printf("[group] req1 hash covers every byte\n");
    for (int L = 0; L <= I2_NAME_MAX; ++L) {
        unsigned char base[I2_NAME_MAX];
        for (int i = 0; i < L; ++i)
            base[i] = (unsigned char)((i * 131 + L * 17 + 0x5a) & 0xff);
        uint64_t h0 = i2_hash_bytes(base, (size_t)L);
        CHECK(i2_hash_bytes(base, (size_t)L) == h0, "hash deterministic");
        for (int pos = 0; pos < L; ++pos) {
            unsigned char mut[I2_NAME_MAX];
            memcpy(mut, base, (size_t)L);
            mut[pos] ^= (unsigned char)0xff;
            CHECK(i2_hash_bytes(mut, (size_t)L) != h0,
                  "flipping any byte changes hash");
        }
    }
}

/* ============ 缺陷报告回放：39 字符 / 前 20 字符相同 / 10 字符 ============ */
static void check_story(void) {
    printf("[group] story replay (39-char names, shared 20-char prefix)\n");
    i2tab_t t;
    i2_init(&t);
    char q[40];
    memset(q, 'q', 39);
    q[39] = 0;
    CHECK(i2_add(&t, q, 1) == 1, "39 q-name add");
    CHECK(i2_find(&t, q) == 1, "39 q-name -> 1");

    char n1[40], n2[40];
    memcpy(n1, "0123456789abcdefghij", 20);
    memcpy(n2, "0123456789abcdefghij", 20);
    memset(n1 + 20, 'A', 19);
    memset(n2 + 20, 'B', 19);
    n1[39] = n2[39] = 0;
    CHECK(i2_add(&t, n1, 101) == 1, "story n1 add");
    CHECK(i2_add(&t, n2, 102) == 1, "story n2 add");
    CHECK(i2_find(&t, n1) == 101, "story n1 -> 101");
    CHECK(i2_find(&t, n2) == 102, "story n2 -> 102");
    CHECK(i2_add(&t, "ten-chars!", 7) == 1, "10-char add");
    CHECK(i2_find(&t, "ten-chars!") == 7, "10-char -> 7");
    i2_free(&t);
}

/* ============ 需求 2 + 6：长度 0..64 往返；任意位置零字节 ============ */
static void check_lengths_and_nuls(void) {
    printf("[group] req2/req6 lengths 0..64 and embedded NUL at every position\n");
    i2tab_t t;
    i2_init_buckets(&t, I2B);
    for (int L = 0; L <= I2_NAME_MAX; ++L) {
        unsigned char k[I2_NAME_MAX + 1];
        for (int i = 0; i < L; ++i)
            k[i] = (unsigned char)(0x41 + ((i * 37 + L * 13) % 26));
        k[L] = 0;
        int64_t want = 1000 + L;
        CHECK(i2_add_len(&t, k, (size_t)L, want, NULL) == 1, "length tier add");
        int64_t got = 0;
        CHECK(i2_find_len(&t, k, (size_t)L, &got) == 1 && got == want,
              "length tier roundtrip");
        CHECK(i2_find(&t, (char *)k) == (int)want, "length tier C API");
    }
    CHECK(i2_count(&t) == I2_NAME_MAX + 1, "65 tiers present");
    i2_free(&t);

    /* 每个长度、每个零字节位置：独立表，键互不干扰。 */
    for (int L = 1; L <= I2_NAME_MAX; ++L) {
        for (int pos = 0; pos < L; ++pos) {
            i2tab_t z;
            i2_init(&z);
            unsigned char k[I2_NAME_MAX];
            for (int i = 0; i < L; ++i)
                k[i] = (unsigned char)('A' + (i % 26));
            k[pos] = 0;
            int64_t id = (int64_t)(L * 100 + pos);
            CHECK(i2_add_len(&z, k, (size_t)L, id, NULL) == 1, "NUL case add");
            int64_t got = -1;
            CHECK(i2_find_len(&z, k, (size_t)L, &got) == 1 && got == id,
                  "NUL case roundtrip");
            if (pos + 1 < L) {
                unsigned char k2[I2_NAME_MAX];
                memcpy(k2, k, (size_t)L);
                k2[pos] = (unsigned char)('A' + (pos % 26));
                k2[pos + 1] = 0;
                CHECK(i2_add_len(&z, k2, (size_t)L, id + 1, NULL) == 1,
                      "adjacent NUL add");
                int64_t g1 = 0, g2 = 0;
                CHECK(i2_find_len(&z, k, (size_t)L, &g1) == 1 && g1 == id,
                      "NUL pos p id");
                CHECK(i2_find_len(&z, k2, (size_t)L, &g2) == 1 && g2 == id + 1,
                      "NUL pos p+1 id");
                CHECK(g1 != g2, "adjacent NUL distinguished");
            }
            i2_free(&z);
        }
    }
}

/* ============ 需求 3：同名两次 -> 同一个号 ============ */
static void check_dedup(void) {
    printf("[group] req3 idempotent duplicate insert\n");
    i2tab_t t;
    i2_init(&t);
    int64_t ex = -1;
    CHECK(i2_add_len(&t, "same-name", 9, 4242, &ex) == 1, "first insert");
    CHECK(ex == 4242 && i2_count(&t) == 1, "first id/count");
    CHECK(i2_add_len(&t, "same-name", 9, 9999, &ex) == 1, "second insert");
    CHECK(ex == 4242, "duplicate returns original number");
    CHECK(i2_count(&t) == 1, "no duplicate record");
    int64_t got = 0;
    CHECK(i2_find_len(&t, "same-name", 9, &got) == 1 && got == 4242,
          "query after twice returns same number");
    CHECK(i2_add(&t, "c-name", 7) == 1 && i2_add(&t, "c-name", 8) == 1,
          "C API duplicate");
    CHECK(i2_find(&t, "c-name") == 7, "C duplicate keeps first number");
    CHECK(i2_count(&t) == 2, "count across two names");
    i2_free(&t);
}

/* ============ 需求 8：仅末字节不同 ============ */
static void check_last_byte(void) {
    printf("[group] req8 last-byte-only pairs for every length\n");
    i2tab_t t;
    i2_init(&t);
    for (int L = 1; L <= I2_NAME_MAX; ++L) {
        unsigned char a[I2_NAME_MAX], b[I2_NAME_MAX];
        for (int i = 0; i < L - 1; ++i)
            a[i] = b[i] = (unsigned char)('A' + (i % 26));
        a[L - 1] = 0x01;
        b[L - 1] = 0x02;
        int64_t ida = (int64_t)L * 2, idb = ida + 1;
        CHECK(i2_add_len(&t, a, (size_t)L, ida, NULL) == 1, "pair A add");
        CHECK(i2_add_len(&t, b, (size_t)L, idb, NULL) == 1, "pair B add");
        int64_t ga = -1, gb = -1;
        CHECK(i2_find_len(&t, a, (size_t)L, &ga) == 1 && ga == ida, "A id");
        CHECK(i2_find_len(&t, b, (size_t)L, &gb) == 1 && gb == idb, "B id");
        CHECK(ga != gb && ga != idb && gb != ida, "no cross for last-byte pair");

        /* 末字节 0x00 vs 0x01（其中一个以零结尾）。用独立表，
         * 避免 L=1 时单字节 0x01 与上一组的 a(L=1) 键相同。 */
        {
            i2tab_t tz;
            i2_init(&tz);
            unsigned char c[I2_NAME_MAX], d[I2_NAME_MAX];
            for (int i = 0; i < L - 1; ++i) c[i] = d[i] = (unsigned char)('z');
            c[L - 1] = 0x00;
            d[L - 1] = 0x01;
            int64_t idc = 10000 + L, idd = idc + 1;
            CHECK(i2_add_len(&tz, c, (size_t)L, idc, NULL) == 1, "zero-last A");
            CHECK(i2_add_len(&tz, d, (size_t)L, idd, NULL) == 1, "one-last B");
            int64_t gc = -1, gd = -1;
            CHECK(i2_find_len(&tz, c, (size_t)L, &gc) == 1 && gc == idc, "zero-last id");
            CHECK(i2_find_len(&tz, d, (size_t)L, &gd) == 1 && gd == idd, "one-last id");
            CHECK(gc != gd, "last byte 0 vs 1 distinguished");
            i2_free(&tz);
        }
    }
    i2_free(&t);
}

/* ============ 需求 7：桶数 8..2048 各档 + 非 2 的幂 ============ */
static void check_buckets(void) {
    printf("[group] req7 bucket counts 8..2048 (and non-power-of-two)\n");
    const size_t tiers[] = {8, 16, 32, 64, 128, 256, 512, 1024, 2048,
                            7, 9, 13, 31, 100, 999, 1000, 2047};
    for (unsigned ti = 0; ti < sizeof(tiers) / sizeof(tiers[0]); ++ti) {
        size_t B = tiers[ti];
        i2tab_t t;
        CHECK(i2_init_buckets(&t, B) == 1, "init tier");
        CHECK(i2_bucket_count(&t) == B, "exact requested bucket count");
        CHECK(i2_add_len(&t, "", 0, 1, NULL) == 1, "tier empty");
        CHECK(i2_add_len(&t, "\0", 1, 2, NULL) == 1, "tier nul");
        unsigned char k64[64];
        memset(k64, 0x5a, 64);
        CHECK(i2_add_len(&t, k64, 64, 3, NULL) == 1, "tier 64");
        CHECK(i2_bucket_count(&t) == B, "small set keeps requested buckets");

        enum { N = 500 };
        unsigned char keys[N][64];
        size_t lens[N];
        for (int i = 0; i < N; ++i) {
            lens[i] = gen_name((uint64_t)(0x90000 + ti * 10000 + i), keys[i]);
            CHECK(i2_add_len(&t, keys[i], lens[i], (int64_t)i + 10, NULL) == 1,
                  "tier random add");
        }
        int bad = 0;
        for (int i = 0; i < N; ++i) {
            int64_t got = -1;
            if (!i2_find_len(&t, keys[i], lens[i], &got) || got != (int64_t)i + 10)
                ++bad;
        }
        CHECK(bad == 0, "tier all names exact");
        for (int i = 0; i < 50; ++i) {
            int64_t ex = -1;
            i2_add_len(&t, keys[i], lens[i], 424242, &ex);
            if (ex != (int64_t)i + 10) ++bad;
        }
        CHECK(bad == 0 && i2_count(&t) == (uint64_t)(N + 3), "tier dedup");
        printf("  B=%4zu max_chain=%3zu OK\n", B, i2_max_chain(&t));
        i2_free(&t);
    }
}

/* ============ 需求 4 + 6：每长度档单次查询 <= 60ns（中位数判定） ============ */
static void check_latency(void) {
    printf("[group] req4 latency <= 60ns per length tier (limit=%.0f ns)\n",
           LAT_LIMIT_NS);
    double worst_med = 0.0;
    for (int L = 0; L <= I2_NAME_MAX; ++L) {
        i2tab_t t;
        i2_init_buckets(&t, I2B);
        unsigned char k[I2_NAME_MAX + 1];
        for (int i = 0; i < L; ++i)
            k[i] = (unsigned char)(0x41 + ((i * 37 + L * 13) % 26));
        i2_add_len(&t, k, (size_t)L, 1, NULL);
        double best = 0.0;
        double med = median_ns(&t, k, (size_t)L, 300000, 5, &best);
        if (med > worst_med) worst_med = med;
        if (L <= 8 || L == 20 || L == 39 || L == 64 || med > LAT_LIMIT_NS)
            printf("  L=%2d median=%6.2f best=%6.2f ns\n", L, med, best);
        CHECK(med <= LAT_LIMIT_NS, "median query within latency bound");
        CHECK(best <= LAT_LIMIT_NS, "best batch within latency bound");
        i2_free(&t);
    }
    printf("  worst median across tiers = %.2f ns\n", worst_med);

    /* 较大的热表（1 万条 32 字节名）抽样延迟，仅作信息与防退化宽限。 */
    i2tab_t big;
    i2_init_buckets(&big, 2048);
    static unsigned char ks[10000][32];
    for (int i = 0; i < 10000; ++i) {
        for (int j = 0; j < 32; ++j)
            ks[i][j] = (unsigned char)((i * 31 + j * 7 + i * j) & 0xff);
        i2_add_len(&big, ks[i], 32, (int64_t)i + 1, NULL);
    }
    double wmed = 0;
    int sample[] = {0, 1, 17, 100, 999, 5000, 9999};
    for (unsigned z = 0; z < sizeof(sample) / sizeof(sample[0]); ++z) {
        double best = 0;
        double med = median_ns(&big, ks[sample[z]], 32, 200000, 3, &best);
        if (med > wmed) wmed = med;
        printf("  hot-10k key=%5d median=%6.2f best=%6.2f ns chain(max=%zu)\n",
               sample[z], med, best, i2_max_chain(&big));
    }
    CHECK(wmed <= LAT_LIMIT_NS * 4.0, "hot 10k table stays in latency ballpark");
    i2_free(&big);
}

/* ============ 需求 5：一百万随机名字全查得到、不串 ============ */
static void check_million(void) {
    enum { N = 1000000 };
    printf("[group] req5 one million random names\n");
    i2tab_t t;
    i2_init(&t);
    CHECK(i2_reserve(&t, (uint64_t)N) == 1, "reserve");
    unsigned char buf[64];
    double t0 = now_ns();
    for (uint64_t i = 0; i < (uint64_t)N; ++i) {
        size_t len = gen_name(i, buf);
        if (!i2_add_len(&t, buf, len, (int64_t)i + 1, NULL)) {
            CHECK(0, "million add");
            break;
        }
    }
    double add_s = (now_ns() - t0) / 1e9;
    CHECK(i2_count(&t) == (uint64_t)N, "million count");

    t0 = now_ns();
    long bad = 0;
    for (uint64_t i = 0; i < (uint64_t)N; ++i) {
        size_t len = gen_name(i, buf);
        int64_t got = -1;
        if (!i2_find_len(&t, buf, len, &got) || got != (int64_t)i + 1) {
            if (bad < 5)
                printf("  mismatch i=%llu got=%lld\n",
                       (unsigned long long)i, (long long)got);
            ++bad;
        }
    }
    double find_s = (now_ns() - t0) / 1e9;
    CHECK(bad == 0, "million exact lookup, no cross-wiring");

    long dup_bad = 0;
    for (int k = 0; k < 20000; ++k) {
        uint64_t i = (uint64_t)splitmix64(k ^ 0x777) % (uint64_t)N;
        size_t len = gen_name(i, buf);
        int64_t ex = -1;
        i2_add_len(&t, buf, len, 0xdeadbeef, &ex);
        if (ex != (int64_t)i + 1) ++dup_bad;
    }
    CHECK(dup_bad == 0 && i2_count(&t) == (uint64_t)N, "million dedup stable");
    printf("  million add %.3fs (%.0f/s), verify %.3fs (%.1f ns/query), "
           "buckets=%zu max_chain=%zu\n",
           add_s, (double)N / add_s, find_s, find_s * 1e9 / N,
           i2_bucket_count(&t), i2_max_chain(&t));
    i2_free(&t);
}

static int run_func(void) {
    check_hash_covers_all_bytes();
    check_story();
    check_lengths_and_nuls();
    check_dedup();
    check_last_byte();
    check_buckets();
    return g_fail;
}

int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "all";
    if (!strcmp(mode, "func")) {
        (void)run_func();
    } else if (!strcmp(mode, "latency")) {
        check_latency();
    } else if (!strcmp(mode, "million")) {
        check_million();
    } else if (!strcmp(mode, "all")) {
        (void)run_func();
        check_latency();
        check_million();
    } else {
        fprintf(stderr, "usage: %s [all|func|latency|million]\n", argv[0]);
        return 2;
    }
    printf("NODE_ACCEPT: %s (%d checks, %d failures)\n",
           g_fail ? "FAIL" : "PASS", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
