#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "mmap2.h"

/* 文件缓冲区按 4 MiB 再留一页，各档映射都在同一段文件上验证。 */
#define FILE_BYTES (4 * 1024 * 1024 + 4096)
static unsigned char file[FILE_BYTES];
static const unsigned char FILE_BASE = 0x11;
static const unsigned char IN_VAL = 0x22;
static const unsigned char OUT_VAL = 0x7f;
static long failures;

static void check(int cond, const char *what) {
    if (!cond) { printf("mmap2: FAIL %s\n", what); failures++; }
}

int main(void) {
    mm_t m;
    memset(file, FILE_BASE, FILE_BYTES);

    /* 偏移 3 起映射 8 字节：视图内 8 个字节的写全部落在 [3,11)，越界写返回 0 且不落盘。 */
    check(mm_map(&m, file, 3, 8, 3) == 1, "map off=3 len=8");
    for (int i = 0; i < 8; i++) check(mm_write(&m, i, IN_VAL) == 1, "in-range write succeeds");
    check(mm_write(&m, 8, OUT_VAL) == 0, "write at 8 (len 8) returns 0");
    check(mm_write(&m, -1, OUT_VAL) == 0, "write at -1 returns 0");
    check(file[0] == FILE_BASE && file[1] == FILE_BASE && file[2] == FILE_BASE, "view starts at off");
    check(file[3] == IN_VAL && file[10] == IN_VAL, "view ends at off+len");
    check(file[11] == FILE_BASE, "byte after view untouched");

    /* 同一段文件两处映射：一处写入另一处立即可见。 */
    {
        mm_t again;
        check(mm_map(&m, file, 100, 16, 3) == 1, "first view of segment");
        check(mm_map(&again, file, 100, 16, 3) == 1, "second view of same segment");
        check(mm_write(&m, 4, 0x5a) == 1, "write through first view");
        check(again.p[4] == 0x5a, "second view sees first view's write");
        check(mm_write(&again, 7, 0xa5) == 1, "write through second view");
        check(file[107] == 0xa5, "second view write lands in file");
        check(mm_map_count(file, 100, 16) == 2, "segment counted twice in map table");
    }

    /* 长度各档：8 字节到 4 MiB。视图内的写一次都不许失败，视图外一次都不许成功；
     * 最后一档连续写一百万次。 */
    {
        static const long lens[] = { 8, 64, 4096, 1 << 16, 1 << 20, 4 << 20 };
        for (unsigned k = 0; k < sizeof lens / sizeof lens[0]; k++) {
            long len = lens[k];
            char label[80];
            long iters = (len == (4 << 20)) ? 1000000 : 1000;
            long inside_fail = 0, outside_ok = 0;
            memset(file, FILE_BASE, FILE_BYTES);
            check(mm_map(&m, file, 0, len, 3) == 1, "map across length table");
            for (long i = 0; i < iters; i++) {
                long at = (long)((i * 2654435761u) % (unsigned)(len + 64)) - 32; /* 视图两侧都探 */
                if (at >= 0 && at < len) { if (!mm_write(&m, at, IN_VAL)) inside_fail++; }
                else if (mm_write(&m, at, OUT_VAL)) outside_ok++;
            }
            snprintf(label, sizeof label, "len=%ld (iters=%ld): in-range writes never fail", len, iters);
            check(inside_fail == 0, label);
            snprintf(label, sizeof label, "len=%ld (iters=%ld): no write lands outside view", len, iters);
            check(outside_ok == 0, label);
            snprintf(label, sizeof label, "len=%ld: byte past view untouched", len);
            check(file[len] == FILE_BASE, label);
            if (failures) { printf("mmap2: stopped at len=%ld\n", len); return 1; }
        }
    }

    /* 单次映射耗时不超过 30 微秒。 */
    {
        long ps = (long)sysconf(_SC_PAGESIZE);
        if (ps <= 0) ps = 4096;
        double max_us = 0;
        for (int i = 0; i < 1000; i++) {
            struct timespec t0, t1;
            clock_gettime(CLOCK_MONOTONIC, &t0);
            mm_map(&m, file, i % ps, 8, 3);
            clock_gettime(CLOCK_MONOTONIC, &t1);
            double us = (double)(t1.tv_sec - t0.tv_sec) * 1e6 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e3;
            if (us > max_us) max_us = us;
        }
        printf("mmap2: slowest map %.2f us (limit 30)\n", max_us);
        check(max_us <= 30.0, "single map within 30 us");
    }

    /* 文件偏移各档：0 到页大小减一。长度 8，映射范围与申请范围必须一致。 */
    long pg = (long)sysconf(_SC_PAGESIZE);
    if (pg <= 0) pg = 4096;
    for (long off = 0; off < pg; off++) {
        memset(file, FILE_BASE, FILE_BYTES);
        check(mm_map(&m, file, off, 8, 3) == 1, "map at every page offset");
        for (int i = 0; i < 8; i++) check(mm_write(&m, i, IN_VAL) == 1, "page-offset in-range write");
        check(mm_write(&m, 8, OUT_VAL) == 0, "page-offset past end rejected");
        check(file[off] == IN_VAL && file[off + 7] == IN_VAL, "page-offset view matches request");
        check(off == 0 || file[off - 1] == FILE_BASE, "byte before page-offset view untouched");
        check(file[off + 8] == FILE_BASE, "byte after page-offset view untouched");
        if (failures) { printf("mmap2: first failure at off=%ld\n", off); return 1; }
    }

    printf("mmap2: all checks passed\n");
    return 0;
}
