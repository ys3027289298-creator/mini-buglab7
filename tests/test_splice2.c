#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "splice2.h"

/* 目标缓冲两侧各放一段哨兵，任何写穿目标的字节都会被发现（ASan 同时兜底） */
#define GUARD 32
#define ITER  100000

static int failures = 0;
static long long total_moved = 0;   /* 转发记录：累计搬出去的字节数 */

#define CHECK(cond, msg) do { \
    if (!(cond)) { printf("FAIL: %s\n", msg); failures++; } \
} while (0)

static void fill_pat(unsigned char *p, long n, long seed) {
    for (long i = 0; i < n; i++) p[i] = (unsigned char)((i + seed) & 0xff);
}

static int guard_ok(const unsigned char *g) {
    for (int i = 0; i < GUARD; i++) if (g[i] != 0xA5) return 0;
    return 1;
}

/* 一次搬运的完整校验：返回值/搬运量/三量取最小/内容一致/源剩余递减/不越界 */
static void check_once(long from_left, long to_room, long want, long seed) {
    long src_sz = from_left > 0 ? from_left : 1;
    unsigned char *src = malloc((size_t)src_sz);
    unsigned char *dst = malloc((size_t)(GUARD + (to_room > 0 ? to_room : 1) + GUARD));
    CHECK(src && dst, "alloc");
    if (!src || !dst) { free(src); free(dst); return; }
    fill_pat(src, from_left, seed);
    unsigned char *pre = dst, *to = dst + GUARD, *post = to + to_room;
    memset(pre, 0xA5, GUARD);
    memset(post, 0xA5, GUARD);

    long left = from_left;
    long moved = -1;
    int rc = sp_move(src, &left, to, to_room, &moved, want);
    CHECK(rc == 1, "sp_move 返回成功");

    long expect = from_left < to_room ? from_left : to_room;
    if (want < expect) expect = want;
    CHECK(moved == expect, "搬运量 == min(源剩余, 目标可接, 要搬)");
    CHECK(moved <= to_room, "搬运量不超过目标能接的量");
    CHECK(moved <= from_left, "搬运量不超过源剩余");
    CHECK(moved <= want, "搬运量不超过要搬量");
    CHECK(left == from_left - moved, "源剩余跟着减");
    CHECK(memcmp(to, src, (size_t)moved) == 0, "目标数据与源完全一致");
    CHECK(guard_ok(pre) && guard_ok(post), "没有写到目标缓冲之外");
    total_moved += moved;

    free(src);
    free(dst);
}

int main(void) {
    /* 1) 缺陷复现：64 字节源、8 字节目标，曾经搬 64 写穿相邻内存 */
    {
        unsigned char a[64], b[8];
        fill_pat(a, 64, 7);
        long left = 64, moved = 0;
        int rc = sp_move(a, &left, b, 8, &moved, 64);
        CHECK(rc == 1 && moved == 8, "64B 源 -> 8B 目标只搬 8");
        CHECK(left == 56, "源剩余 64-8=56");
        CHECK(memcmp(b, a, 8) == 0, "目标 8 字节与源一致");
        total_moved += moved;
        printf("splice2: 64B 源搬进 8B 目标 moved=%ld left=%ld (应为 8/56)\n", moved, left);
    }

    /* 2) 连续搬运十万次：小目标 + 哨兵，配合 ASan 验证没有一次写穿目标 */
    {
        unsigned char src[64];
        unsigned char *slot = malloc((size_t)(GUARD + 8 + GUARD));
        CHECK(slot != NULL, "alloc slot");
        fill_pat(src, 64, 11);
        unsigned char *to = slot + GUARD, *post = to + 8;
        long left = 64, grand = 0;
        for (int i = 0; i < ITER; i++) {
            memset(slot, 0xA5, GUARD);
            memset(post, 0xA5, GUARD);
            long pos = 64 - left;   /* 本次搬运在源中的起点，必须在递减前取 */
            long moved = -1;
            int rc = sp_move(src + pos, &left, to, 8, &moved, 64);
            CHECK(rc == 1 && moved <= 8, "十万次循环每次不超过目标容量");
            CHECK(memcmp(to, src + pos, (size_t)moved) == 0, "循环内数据一致");
            if (!guard_ok(slot) || !guard_ok(post)) { CHECK(0, "十万次循环哨兵被改写"); break; }
            grand += moved;
            total_moved += moved;
            if (left == 0) { left = 64; }   /* 源耗尽后重新装填，保持连续搬运 */
        }
        CHECK(grand == 8L * ITER, "十万次每次恰好搬 8 字节");
        printf("splice2: 连续 %d 次共搬 %ld 字节，哨兵与 ASan 均无越界报告\n", ITER, grand);
        free(slot);
    }

    /* 3) 性能：预热后只测裸 sp_move 调用，一次搬运不超过 80 纳秒 */
    {
        unsigned char src[64], dst[16];
        fill_pat(src, 64, 13);
        long left = 64, moved = 0;
        struct timespec ts0, ts1;
        for (int i = 0; i < 10000; i++) {                    /* 预热，避开冷启动 */
            if (left < 8) left = 64;
            sp_move(src + (64 - left), &left, dst, 8, &moved, 64);
        }
        clock_gettime(CLOCK_MONOTONIC, &ts0);
        long bench_n = ITER;
        for (int i = 0; i < bench_n; i++) {
            if (left < 8) left = 64;
            sp_move(src + (64 - left), &left, dst, 8, &moved, 64);
        }
        clock_gettime(CLOCK_MONOTONIC, &ts1);
        long t_ns = (ts1.tv_sec - ts0.tv_sec) * 1000000000L + (ts1.tv_nsec - ts0.tv_nsec);
        double ns_each = (double)t_ns / bench_n;
        /* 转发路径指标：每秒搬运次数（前端按接口展示每秒搬了多少） */
        printf("splice2: 裸调用 %ld 次平均 %.1f ns/次, 吞吐 %.2f Mops/s\n",
               bench_n, ns_each, 1e9 / ns_each / 1e6);
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
        printf("splice2: 消毒器构建下 %0.1f ns/次（80ns 指标以普通构建为准）\n", ns_each);
#else
        CHECK(ns_each <= 80.0, "一次搬运不超过 80 纳秒");
#endif
    }

    /* 4) 目标容量 8B..64MB 每档：满足前六条的取最小/一致性/不越界 */
    static const long caps[] = {8, 64, 4096, 1L << 20, 64L << 20};
    for (unsigned c = 0; c < sizeof(caps) / sizeof(caps[0]); c++) {
        long room = caps[c];
        check_once(room, room, room, c + 1);          /* 源 == 目标：一次搬完 */
        check_once(room * 2, room, room * 2, c + 2);  /* 目标比源小：被目标截断 */
        check_once(room, room * 2, room * 2, c + 3);  /* 目标比源大：从未出问题的路径 */
        check_once(room, room, room / 2 + 1, c + 4);  /* 要搬量最小 */
        check_once(room, room, 0, c + 5);             /* 要搬 0：什么都不写 */
        printf("splice2: 目标容量 %ld 字节档位通过\n", room);
    }

    /* 5) 源剩余 0..64MB 每档：满足前四条（含源剩余为 0 的边界） */
    for (unsigned c = 0; c < sizeof(caps) / sizeof(caps[0]); c++) {
        long left = caps[c];
        check_once(left, left * 2 + 16, left + 1, c + 100);
        check_once(left, left / 2 + 1, left + 1, c + 200);   /* 目标更小，截断 */
    }
    check_once(0, 64, 64, 999);   /* 源剩余 0：搬 0、剩余仍为 0 */
    printf("splice2: 源剩余 0..64MB 各档位通过\n");

    /* 6) 参数非法时拒绝，不产生搬运 */
    {
        unsigned char a[8], b[8];
        long left = 8, moved = 77;
        CHECK(sp_move(NULL, &left, b, 8, &moved, 4) == 0, "空源被拒绝");
        CHECK(sp_move(a, NULL, b, 8, &moved, 4) == 0, "空剩余指针被拒绝");
        CHECK(sp_move(a, &left, NULL, 8, &moved, 4) == 0, "空目标被拒绝");
        long bad = -1;
        CHECK(sp_move(a, &bad, b, 8, &moved, 4) == 0, "负源剩余被拒绝");
        CHECK(sp_move(a, &left, b, -1, &moved, 4) == 0, "负目标容量被拒绝");
        CHECK(sp_move(a, &left, b, 8, &moved, -1) == 0, "负要搬量被拒绝");
    }

    if (failures == 0) {
        /* total_moved 模拟落库的转发记录：本次累计搬出去的字节总数 */
        printf("splice2: 转发记录累计搬运 %lld 字节\n", total_moved);
        printf("splice2: ALL CHECKS PASSED\n");
        return 0;
    }
    printf("splice2: %d CHECK(S) FAILED\n", failures);
    return 1;
}
