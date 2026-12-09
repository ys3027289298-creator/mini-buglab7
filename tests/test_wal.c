#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "wal.h"

/* 确定性伪随机：同一份日志在任何环境产生完全相同的序列（对应“换环境跑同一份日志”） */
static unsigned rng_state = 0x12345678u;
static unsigned rng(void) {
    rng_state ^= rng_state << 13; rng_state ^= rng_state >> 17; rng_state ^= rng_state << 5;
    return rng_state;
}

static long now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000000L + ts.tv_nsec / 1000;
}

static int cmp_long(const void *a, const void *b) {
    long x = *(const long *)a, y = *(const long *)b;
    return (x > y) - (x < y);
}

static int failures = 0;
#define CHECK(cond, msg) do { \
    if (cond) { printf("  PASS  %s\n", msg); } \
    else { printf("  FAIL  %s\n", msg); failures++; } \
} while (0)

static void fill_batch(walfile_t *w, int n, int span) {
    for (int i = 0; i < n; i++) {
        int key = (int)(rng() % (unsigned)span);
        int val = (int)(rng() & 0x7fffffff);
        if (!wal_append(w, key, val)) { printf("  FAIL  append at %d\n", i); failures++; return; }
    }
    wal_commit(w);
}

/* 独立重放同一份帧序列，按序覆盖，得出期望的最终值与条数（遍历所有段） */
static void expected_view(const walfile_t *w, int exp[WAL_KEYS], unsigned char present[WAL_KEYS],
                          int *exp_uniq, int *exp_applied) {
    memset(exp, 0, sizeof(int) * WAL_KEYS);
    memset(present, 0, WAL_KEYS);
    /* 预扫提交水位：DATA 帧在日志中先于 COMMIT 帧 */
    unsigned commit = 0;
    for (int si = 0; si < w->nseg; si++) {
        const wal_seg_t *s = &w->seg[si];
        for (long off = 0; off + (long)WAL_FRAME <= s->len; off += WAL_FRAME) {
            const unsigned char *f = s->buf + off;
            if (f[2] == WAL_TYPE_COMMIT)
                commit = (f[3] << 24) | (f[4] << 16) | (f[5] << 8) | f[6];
        }
    }
    unsigned applied = 0, uniq = 0;
    for (int si = 0; si < w->nseg; si++) {
        const wal_seg_t *s = &w->seg[si];
        for (long off = 0; off + (long)WAL_FRAME <= s->len; off += WAL_FRAME) {
            const unsigned char *f = s->buf + off;
            unsigned seq = (f[3] << 24) | (f[4] << 16) | (f[5] << 8) | f[6];
            if (f[2] != WAL_TYPE_DATA || seq > commit) continue;
            int key = (f[7] << 24) | (f[8] << 16) | (f[9] << 8) | f[10];
            int val = (f[11] << 24) | (f[12] << 16) | (f[13] << 8) | f[14];
            if (key < 0 || key >= WAL_KEYS) continue;
            if (!present[key]) { present[key] = 1; uniq++; }
            exp[key] = val;
            applied++;
        }
    }
    *exp_uniq = (int)uniq;
    *exp_applied = (int)applied;
}

int main(void) {
    /* ============ 目标 1+2：提交后崩溃一致性，未落盘记录必须丢弃 ============ */
    printf("[goal 1/2] crash consistency & discard unflushed\n");
    {
        static walfile_t w;
        wal_open(&w, 1, 0);
        rng_state = 1;
        fill_batch(&w, 2000, 500);
        /* 提交之后、落盘之前崩溃：整批都没 flush，必须一条都回放不出来 */
        wal_crash(&w);
        int applied = wal_replay(&w);
        CHECK(applied == 0, "unflushed batch fully discarded after crash");

        /* 再写一批并真正落盘后崩溃：回放结果必须与提交时内存状态一致 */
        rng_state = 1;
        fill_batch(&w, 2000, 500);
        static int mem_exp[WAL_KEYS]; static unsigned char mem_present[WAL_KEYS];
        int mem_uniq, mem_applied;
        expected_view(&w, mem_exp, mem_present, &mem_uniq, &mem_applied);
        wal_flush(&w);
        wal_crash(&w);
        applied = wal_replay(&w);
        CHECK(applied == mem_applied, "flushed-then-crash replay applies every committed record");
        int mismatch = 0;
        for (int k = 0; k < WAL_KEYS; k++) {
            int v; int got = wal_read(&w, k, &v);
            if (mem_present[k] && (!got || v != mem_exp[k])) mismatch++;
            if (!mem_present[k] && got) mismatch++;
        }
        CHECK(mismatch == 0, "replayed values equal in-memory state at commit time");
        CHECK((int)w.unique_keys == mem_uniq, "unique key count matches commit-time view");
    }

    /* ============ 撕裂尾：半帧/坏 CRC 必须截断，且结果确定 ============ */
    printf("[goal 2] torn tail truncation, same log => same result everywhere\n");
    {
        static walfile_t base;
        wal_open(&base, 2, 0);
        rng_state = 7;
        fill_batch(&base, 2000, 500);
        wal_flush(&base);
        wal_crash(&base);
        int n0 = wal_replay(&base);

        static walfile_t a, b;
        wal_open(&a, 3, 0); wal_open(&b, 4, 0);
        rng_state = 7; fill_batch(&a, 2000, 500); wal_flush(&a);
        rng_state = 7; fill_batch(&b, 2000, 500); wal_flush(&b);

        /* 两份各自再写未提交的一批，然后用不同方式撕裂（半帧 / 坏整帧） */
        rng_state = 99; fill_batch(&a, 50, 500);
        rng_state = 99; fill_batch(&b, 50, 500);
        wal_crash_torn(&a, 7);                 /* 只有 7 字节的乱码残帧 */
        wal_crash_torn(&b, WAL_FRAME);         /* 整帧长度的乱码，CRC 不过 */
        int na = wal_replay(&a), nb = wal_replay(&b);
        unsigned da = wal_digest(&a), db = wal_digest(&b), d0 = wal_digest(&base);
        CHECK(na == nb && na == n0 && n0 == 2000,
              "torn tail (half-frame and bad-crc) replay equal record count");
        CHECK(da == db && da == d0, "same log yields identical digest across environments");
    }

    /* ============ 目标 3：同键多次写，读到的必须是最后一条 ============ */
    printf("[goal 3] last write wins on duplicate keys\n");
    {
        static walfile_t w;
        wal_open(&w, 5, 0);
        for (int i = 0; i < 10; i++) wal_append(&w, 42, 100 + i);
        wal_commit(&w);
        wal_flush(&w);
        wal_crash(&w);
        wal_replay(&w);
        int v = 0;
        CHECK(wal_read(&w, 42, &v) && v == 109, "key 42 ends with last written value 109");
    }

    /* ============ 目标 4：回放前后条数相等 ============ */
    printf("[goal 4] replay record count equals committed count\n");
    {
        static walfile_t w;
        wal_open(&w, 6, 0);
        rng_state = 13;
        fill_batch(&w, WAL_BATCH, 500);
        wal_flush(&w);
        wal_crash(&w);
        int applied = wal_replay(&w);
        CHECK(applied == WAL_BATCH, "2000-record batch replays exactly 2000 records");
    }

    /* ============ 目标 5：单条回放 P99 <= 650us，P99.9 <= 3200us ============ */
    printf("[goal 5] per-record replay latency percentiles\n");
    {
        static walfile_t w;
        wal_open(&w, 7, 0);
        rng_state = 21;
        fill_batch(&w, WAL_BATCH, 500);
        wal_flush(&w);
        wal_crash(&w);

        enum { RUNS = 5 };
        long p99_best = 1L << 60, p999_best = 1L << 60;
        for (int run = 0; run < RUNS; run++) {
            long *lat = malloc(sizeof(long) * (WAL_BATCH + 16));
            wal_replay_open(&w);
            int n = 0;
            while (1) {
                long t0 = now_us();
                int more = wal_replay_step(&w);
                long t1 = now_us();
                if (!more) break;
                lat[n++] = t1 - t0;
            }
            qsort(lat, n, sizeof(long), cmp_long);
            long p99 = lat[(long long)(n - 1) * 99 / 100];
            long p999 = lat[(long long)(n - 1) * 999 / 1000];
            if (p99 < p99_best) p99_best = p99;
            if (p999 < p999_best) p999_best = p999;
            free(lat);
        }
        printf("  info  P99=%ldus  P99.9=%ldus (limits 650 / 3200)\n", p99_best, p999_best);
        CHECK(p99_best <= 650, "P99 per-record replay <= 650 us");
        CHECK(p999_best <= 3200, "P99.9 per-record replay <= 3200 us");
    }

    /* ============ 目标 6：一批 2000 条整体回放 <= 1ms ============ */
    printf("[goal 6] full-batch replay wall time <= 1 ms\n");
    {
        static walfile_t w;
        wal_open(&w, 8, 0);
        rng_state = 33;
        fill_batch(&w, WAL_BATCH, 500);
        wal_flush(&w);
        wal_crash(&w);
        long best = 1L << 60;
        for (int run = 0; run < 7; run++) {
            long t0 = now_us();
            int applied = wal_replay(&w);
            long t1 = now_us();
            if (applied != WAL_BATCH) { printf("  FAIL  count %d\n", applied); failures++; }
            if (t1 - t0 < best) best = t1 - t0;
        }
        printf("  info  best full replay = %ldus (limit 1000)\n", best);
        CHECK(best <= 1000, "2000-record batch replays within 1 ms");
    }

    /* ============ 目标 7：段滚动后第一次回放与滚动前一致 ============ */
    printf("[goal 7] replay identical across segment roll\n");
    {
        static walfile_t flat, rolled;
        wal_open(&flat, 9, 0);
        wal_open(&rolled, 10, 600);           /* 每 600 帧强制滚动，本批产生 4 个段 */
        rng_state = 55; fill_batch(&flat, 2000, 500);
        rng_state = 55; fill_batch(&rolled, 2000, 500);
        wal_flush(&flat); wal_flush(&rolled);
        wal_crash(&flat); wal_crash(&rolled);
        int n1 = wal_replay(&flat), n2 = wal_replay(&rolled);
        CHECK(rolled.nseg > 1, "forced segment roll actually produced multiple segments");
        CHECK(n1 == n2 && n1 == 2000, "record count equal before/after roll");
        CHECK(wal_digest(&flat) == wal_digest(&rolled), "digest equal before/after roll");
        wal_progress_t p = wal_progress(&rolled);
        CHECK(p.uploaded_segments == rolled.nseg - 1 || p.uploaded_segments == rolled.nseg,
              "sealed segments uploaded to object storage");
    }

    /* ============ 目标 8：连续十轮写入与回放结果不变 ============ */
    printf("[goal 8] ten rounds write/crash/replay stay stable\n");
    {
        static walfile_t w;
        wal_open(&w, 11, 512);
        int stable = 1;
        int cumulative = 0;
        for (int round = 0; round < 10; round++) {
            rng_state = 1000u + (unsigned)round;
            fill_batch(&w, 1000, 800);
            wal_flush(&w);
            wal_crash(&w);
            /* 同一崩溃状态连放两遍：结果必须完全一致（回放幂等、确定） */
            int a1 = wal_replay(&w);
            unsigned d1 = wal_digest(&w);
            int a2 = wal_replay(&w);
            unsigned d2 = wal_digest(&w);
            if (a1 != a2 || d1 != d2) stable = 0;
            cumulative = a1;
        }
        CHECK(stable && cumulative == 10000, "10 rounds accumulate 10000 records, every replay deterministic");
    }

    /* ============ 服务端写入路径：日志表与副本进度接口 ============ */
    printf("[ops] log table durability marks & per-replica progress API\n");
    {
        static walfile_t w;
        wal_open(&w, 12, 0);
        rng_state = 1;
        fill_batch(&w, 2000, 500);
        wal_progress_t p0 = wal_progress(&w);
        CHECK(p0.replica_id == 12 && p0.log_rows == 1 && p0.durable_seq == 0,
              "progress visible before flush: not durable yet");
        wal_flush(&w);
        wal_progress_t p1 = wal_progress(&w);
        CHECK(p1.durable_seq == w.next_seq - 1 && p1.log_rows == 1,
              "progress advances after flush; log table row marked durable");
        CHECK(w.rows[0].durable == 1 && w.rows[0].nrec == 2000,
              "log table records batch size and durable flag");
    }

    if (failures == 0) {
        printf("\nALL 8 GOALS PASS\n");
        return 0;
    }
    printf("\n%d CHECK(S) FAILED\n", failures);
    return 1;
}
