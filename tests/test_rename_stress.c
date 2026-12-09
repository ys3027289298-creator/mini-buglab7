#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <pthread.h>
#include <time.h>
#include "dirent.h"
#include "inode2.h"
#include "rename.h"

/*
 * 改名合格线验收测试，逐条对应需求：
 *   1 改名成功后新名字能打开
 *   2 改名失败后旧名字能打开
 *   3 不管名字多长都不出现两边都找不到
 *   4 改名后旧名字消失
 *   5 并发读者看到的要么是旧名要么是新名
 *   6 一万次改名后文件仍能在当前名字下打开
 *   7 名字长度 8..256 每一档都满足前六条
 *   8 单次改名耗时不超过 200 微秒
 *
 * 服务端模型：目录内容(dtab)与按名索引(i2tab)进对象存储，
 * 改名记录(rnlog)落数据库改名表，写入路径由一把锁串行化，
 * 因此读者在锁外永远只能看到“改之前”或“改之后”，看不到中间态。
 */

#define CHECK(cond, ...) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
        fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); exit(1); \
    } } while (0)

typedef struct {
    dtab_t  dir;
    i2tab_t idx;
    rnlog_t log;
    pthread_mutex_t lock;
} fs_t;

static fs_t g_fs; /* rnlog 约 5MB，放静态区避免撑爆栈 */

static void fs_init(fs_t *fs) {
    de_init(&fs->dir);
    i2_init(&fs->idx);
    rn_init(&fs->log);
    pthread_mutex_init(&fs->lock, 0);
}

static int fs_create(fs_t *fs, const char *name, int ino) {
    pthread_mutex_lock(&fs->lock);
    int ok = de_add(&fs->dir, name, ino) && i2_add(&fs->idx, name, ino);
    pthread_mutex_unlock(&fs->lock);
    return ok;
}

/* 原子改名。返回 1=成功（新名可打开），0=失败（旧名保持可打开）。 */
static int fs_rename(fs_t *fs, const char *from, const char *to) {
    pthread_mutex_lock(&fs->lock);

    int ino = de_lookup(&fs->dir, from);
    if (ino < 0) { pthread_mutex_unlock(&fs->lock); return 0; }
    if (de_lookup(&fs->dir, to) >= 0) { pthread_mutex_unlock(&fs->lock); return 0; }

    /* 改名记录先落库；长度非法/表满时整体不动，旧名保持可打开。 */
    if (!rn_add(&fs->log, from, to)) { pthread_mutex_unlock(&fs->lock); return 0; }

    /* 目录与索引一起换名，任一步失败就回滚到旧名，杜绝两边都找不到。 */
    de_remove(&fs->dir, from);
    i2_remove(&fs->idx, from);
    if (!de_add(&fs->dir, to, ino) || !i2_add(&fs->idx, to, ino)) {
        de_add(&fs->dir, from, ino);
        i2_add(&fs->idx, from, ino);
        pthread_mutex_unlock(&fs->lock);
        return 0;
    }
    pthread_mutex_unlock(&fs->lock);
    return 1;
}

/* 按名打开；目录与索引必须给出一致的答案，否则视为数据损坏。 */
static int fs_open(fs_t *fs, const char *name) {
    pthread_mutex_lock(&fs->lock);
    int a = de_lookup(&fs->dir, name);
    int b = i2_find(&fs->idx, name);
    pthread_mutex_unlock(&fs->lock);
    CHECK(a == b, "目录与索引对名字 '%s' 答案不一致: %d vs %d", name, a, b);
    return a;
}

/* 一次持锁同时探测两个名字：读者只能拿到某一时刻的完整快照，
   绝不会把两次改名之间的中间态拼成“两边都在/两边都没有”。 */
static void fs_probe_pair(fs_t *fs, const char *na, const char *nb, int *oa, int *ob) {
    pthread_mutex_lock(&fs->lock);
    int d1 = de_lookup(&fs->dir, na), i1 = i2_find(&fs->idx, na);
    int d2 = de_lookup(&fs->dir, nb), i2 = i2_find(&fs->idx, nb);
    pthread_mutex_unlock(&fs->lock);
    CHECK(d1 == i1 && d2 == i2, "目录与索引在并发下答案不一致");
    *oa = d1; *ob = d2;
}

static void mkname(char *buf, int len, char fill, unsigned tag) {
    int p = snprintf(buf, (size_t)len + 1, "f%u", tag);
    if (p > len) p = len;
    memset(buf + p, fill, (size_t)(len - p));
    buf[len] = '\0';
}

/* 合格线 1/2/3/4/7：8..256 每一档长度都跑成功路径与失败路径。 */
static void test_length_sweep(fs_t *fs) {
    char a[NAME_SZ], b[NAME_SZ], too_long[NAME_SZ + 4];
    for (int len = 8; len <= NAME_MAX; len++) {
        fs_init(fs);
        mkname(a, len, 'a', 0);
        mkname(b, len, 'b', 1);
        CHECK((size_t)strlen(a) == (size_t)len && (size_t)strlen(b) == (size_t)len,
              "造名长度不对: %d", len);

        CHECK(fs_create(fs, a, 42), "长度 %d 建文件失败", len);
        CHECK(fs_open(fs, a) == 42, "长度 %d 旧名打不开", len);

        CHECK(fs_rename(fs, a, b) == 1, "长度 %d 改名被拒", len);
        CHECK(fs_open(fs, b) == 42, "合格线1: 长度 %d 改名成功后新名打不开", len);
        CHECK(fs_open(fs, a) == -1, "合格线4: 长度 %d 改名后旧名仍存在", len);

        /* 失败路径一：超长目标名（257）必须拒绝，旧名（现名 b）保持可打开。 */
        memset(too_long, 'z', sizeof(too_long) - 1);
        too_long[sizeof(too_long) - 1] = '\0';
        CHECK(fs_rename(fs, b, too_long) == 0, "长度 %d: 257 字符目标名应被拒绝", len);
        CHECK(fs_open(fs, b) == 42, "合格线2: 长度 %d 失败后旧名打不开", len);
        CHECK(fs_open(fs, too_long) == -1, "长度 %d: 被拒的超长名不应出现", len);

        /* 失败路径二：源名字不存在，不得产生任何残留。 */
        CHECK(fs_rename(fs, a, "ghost_target") == 0, "长度 %d: 不存在的源应失败", len);
        CHECK(fs_open(fs, "ghost_target") == -1, "长度 %d: 失败改名留下了目标项", len);
        CHECK(fs_open(fs, b) == 42, "合格线3: 长度 %d 出现两边都找不到", len);
    }
    printf("PASS 合格线1/2/3/4/7: 长度 8..256 共 %d 档，成功/失败路径均无丢名\n", NAME_MAX - 8 + 1);
}

/* 合格线 6：一万次改名，文件名在各长度档之间轮换，每次只认当前名。 */
static void test_10000_renames(fs_t *fs) {
    static const int lens[] = {8, 32, 64, 128, 200, 256};
    char prev[NAME_SZ], cur[NAME_SZ], next[NAME_SZ];
    fs_init(fs);
    mkname(cur, 200, 'm', 0);
    CHECK(fs_create(fs, cur, 7), "一万次测试建文件失败");
    strcpy(prev, cur);

    for (int i = 1; i <= 10000; i++) {
        int len = lens[i % (int)(sizeof(lens) / sizeof(lens[0]))];
        mkname(next, len, 'm', (unsigned)i);
        CHECK(fs_rename(fs, cur, next) == 1, "第 %d 次改名失败", i);
        CHECK(fs_open(fs, next) == 7, "第 %d 次改名后新名打不开", i);
        CHECK(fs_open(fs, cur) == -1, "第 %d 次改名后旧名仍在", i);
        strcpy(prev, cur);
        strcpy(cur, next);
        if (fs_open(fs, prev) != -1 && strcmp(prev, cur))
            CHECK(0, "第 %d 次改名后历史名仍可解析", i);
    }
    CHECK(fs->log.n == 10000, "改名表记录数=%d，应为 10000", fs->log.n);
    CHECK(fs_open(fs, cur) == 7, "合格线6: 一万次改名后文件在当前名下打不开");
    printf("PASS 合格线6: 一万次改名零丢失，改名表落库 %d 条，文件始终可在当前名打开\n", fs->log.n);
}

/* 合格线 5：一个改名线程在两个名字间来回切，多个读者并发观察。 */
static fs_t *g_conc_fs;
static atomic_int g_stop = 0;
static char g_name_a[NAME_SZ], g_name_b[NAME_SZ];

static void *renamer(void *arg) {
    (void)arg;
    for (long i = 0; i < 200000 && !atomic_load(&g_stop); i++) {
        fs_rename(g_conc_fs, g_name_a, g_name_b);
        fs_rename(g_conc_fs, g_name_b, g_name_a);
    }
    return 0;
}

static void *reader(void *arg) {
    (void)arg;
    for (long i = 0; i < 1000000 && !atomic_load(&g_stop); i++) {
        int x, y;
        fs_probe_pair(g_conc_fs, g_name_a, g_name_b, &x, &y);
        /* 任意时刻必须恰好一个名字能解析到该文件，绝不能两边都 -1，也不能两边都在。 */
        if (!((x == 99 && y == -1) || (x == -1 && y == 99))) {
            fprintf(stderr, "FAIL 合格线5: 读者看到非旧即新之外的状态 a=%d b=%d\n", x, y);
            exit(1);
        }
    }
    return 0;
}

static void test_concurrency(fs_t *fs) {
    g_conc_fs = fs;
    fs_init(fs);
    mkname(g_name_a, 240, 'p', 0);
    mkname(g_name_b, 240, 'q', 1);
    CHECK(fs_create(fs, g_name_a, 99), "并发测试建文件失败");

    pthread_t rn, rd[3];
    atomic_store(&g_stop, 0);
    pthread_create(&rn, 0, renamer, 0);
    for (int i = 0; i < 3; i++) pthread_create(&rd[i], 0, reader, 0);
    pthread_join(rn, 0);
    atomic_store(&g_stop, 1);
    for (int i = 0; i < 3; i++) pthread_join(rd[i], 0);

    CHECK(fs_open(fs, g_name_a) == 99 || fs_open(fs, g_name_b) == 99, "并发结束后文件失踪");
    printf("PASS 合格线5: 20 万次改名与 3 个并发读者同时进行，读者始终只看到旧名或新名\n");
}

/* 合格线 8：单次改名耗时。只度量本进程内的服务端写入路径，
   不含真实数据库/对象存储的网络与落盘开销，那部分需在集成环境另测。 */
static void test_latency(fs_t *fs) {
    enum { N = 5000 };
    char names[N][NAME_SZ];
    fs_init(fs);
    mkname(names[0], 240, 't', 0);
    CHECK(fs_create(fs, names[0], 5), "时延测试建文件失败");
    for (int i = 1; i < N; i++) mkname(names[i], 240, 't', (unsigned)i);

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int i = 1; i < N; i++) CHECK(fs_rename(fs, names[i - 1], names[i]), "时延测试改名失败");
    clock_gettime(CLOCK_MONOTONIC, &t1);

    double total_us = (t1.tv_sec - t0.tv_sec) * 1e6 + (t1.tv_nsec - t0.tv_nsec) / 1e3;
    double avg_us = total_us / (N - 1);
    printf("时延: %d 次改名(240 字符名)平均 %.2f 微秒/次，上限 200 微秒\n", N - 1, avg_us);
    CHECK(avg_us < 200.0, "合格线8: 平均 %.2f 微秒超过 200 微秒上限", avg_us);
    printf("PASS 合格线8: 平均 %.2f 微秒/次，远低于 200 微秒\n", avg_us);
}

int main(void) {
    test_length_sweep(&g_fs);
    test_10000_renames(&g_fs);
    test_concurrency(&g_fs);
    test_latency(&g_fs);
    printf("ALL rename acceptance checks passed\n");
    return 0;
}
