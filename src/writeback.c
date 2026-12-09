#define _POSIX_C_SOURCE 200809L
#include "writeback.h"

#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>

/* 落盘到设备的每个块带一个头，便于测试核对内容。 */
#define WB_MAGIC 0x57424c31u /* "WBL1" */
typedef struct {
    uint32_t magic;
    uint32_t id;
    uint32_t seq;
    uint32_t block_size;
} wb_blk_hdr_t;

/* 对象存储里的落盘记录。 */
typedef struct {
    uint32_t magic;       /* WB_MAGIC */
    uint32_t seq;
    uint32_t count;
    uint32_t first_id;
    uint32_t last_id;
    uint32_t pad[3];
} wb_record_t;

/* 后台落盘线程最长等待：即使没攒够一批，也按这个上限把脏块落下去。 */
#define WB_FLUSH_INTERVAL_MS 100

struct wb_ctx {
    blocktab_t   bt;
    objstore_t   os;
    int          dev_fd;
    uint32_t     nblocks;
    uint32_t     block_size;
    size_t       words;       /* 位图字数 */
    uint64_t    *active;      /* 当前脏集合：新标脏进这里 */
    uint64_t    *flushing;    /* 正在落盘的快照 */
    uint32_t     active_cnt;  /* active 里的脏块数 */
    uint32_t     flush_cnt;   /* flushing 里的块数 */
    int          flushing_busy;
    uint32_t     seq;
    uint32_t     writes_since_flush;
    wb_stats_t   st;
    pthread_mutex_t lock;
    pthread_cond_t  work_cv;   /* 有新写 / 该退出时唤醒 flusher */
    pthread_cond_t  idle_cv;   /* 一批落盘结束时唤醒等待 drain 的人 */
    pthread_t       flusher;
    int             flusher_started;
    int             stop;
    int             force;      /* drain/显式 flush 请求立即落盘 */
    int             paused;     /* 暂停后台自动落盘（管理/确定性测试用） */
};

/* ---- 位图工具（调用方持锁） ---- */
static int bm_test(const uint64_t *bm, uint32_t id) {
    return (bm[id >> 6] >> (id & 63)) & 1u;
}
static int bm_set(uint64_t *bm, uint32_t id) {
    uint64_t bit = 1ull << (id & 63);
    int was = (bm[id >> 6] & bit) != 0;
    bm[id >> 6] |= bit;
    return was; /* 返回旧值：1=本来就脏 */
}

/* 等着落盘的去重块数：active 与 flushing 的并集。
 * 同一块可能正在刷(flushing)的同时又被标脏(active)，按块只算一次，
 * 因此结果任何时刻都 <= nblocks。 */
static uint32_t bm_union_count(const wb_ctx_t *wb) {
    uint32_t c = 0;
    for (size_t w = 0; w < wb->words; w++)
        c += (uint32_t)__builtin_popcountll(wb->active[w] | wb->flushing[w]);
    return c;
}

static int ensure_dir(const char *dir) {
    if (mkdir(dir, 0755) && errno != EEXIST) return -1;
    return 0;
}
static int join(char *out, size_t cap, const char *d, const char *n) {
    int k = snprintf(out, cap, "%s/%s", d, n);
    return k > 0 && (size_t)k < cap ? 0 : -1;
}

/* 重开实例时从对象存储恢复落盘序号，取 flush-N 的最大 N，
 * 保证新实例的序号跨重启单调，落盘记录 key 不与历史记录撞。 */
static void init_seq_from_os(wb_ctx_t *wb) {
    int cap = 256;
    char (*keys)[64] = malloc((size_t)cap * sizeof(keys[0]));
    if (!keys) return;
    int n;
    while ((n = os_list(&wb->os, keys, cap)) < 0) {
        cap *= 2;
        void *nk = realloc(keys, (size_t)cap * sizeof(keys[0]));
        if (!nk) { free(keys); return; }
        keys = nk;
    }
    uint32_t maxseq = 0;
    for (int i = 0; i < n; i++) {
        unsigned s = 0;
        if (sscanf(keys[i], "flush-%u", &s) == 1 && s > maxseq) maxseq = s;
    }
    wb->seq = maxseq;
    free(keys);
}

/* 收集 flushing 快照里的块号（天然升序），返回个数。调用方持锁。 */
static uint32_t collect_ids(const wb_ctx_t *wb, uint32_t *ids) {
    uint32_t n = 0;
    for (size_t w = 0; w < wb->words; w++) {
        uint64_t x = wb->flushing[w];
        while (x) {
            int b = __builtin_ctzll(x);
            ids[n++] = (uint32_t)(w * 64 + (uint32_t)b);
            x &= x - 1;
        }
    }
    return n;
}

/* 合并相邻块写设备：一次连续 pwrite 覆盖一整段。返回 0 成功。 */
static int write_device(wb_ctx_t *wb, const uint32_t *ids, uint32_t n, uint32_t seq) {
    enum { RUN_CAP = 128 };
    unsigned char *buf = malloc((size_t)RUN_CAP * wb->block_size);
    if (!buf) return -1;
    int rc = 0;
    uint32_t i = 0;
    while (i < n) {
        uint32_t run = 1;
        while (i + run < n && run < RUN_CAP &&
               ids[i + run] == ids[i + run - 1] + 1)
            run++;
        for (uint32_t k = 0; k < run; k++) {
            unsigned char *p = buf + (size_t)k * wb->block_size;
            memset(p, 0, wb->block_size);
            wb_blk_hdr_t h = { WB_MAGIC, ids[i + k], seq, wb->block_size };
            memcpy(p, &h, sizeof(h));
        }
        off_t off = (off_t)ids[i] * wb->block_size;
        size_t len = (size_t)run * wb->block_size;
        size_t done = 0;
        while (done < len) {
            ssize_t r = pwrite(wb->dev_fd, buf + done, len - done, off + (off_t)done);
            if (r < 0) { if (errno == EINTR) continue; rc = -1; break; }
            done += (size_t)r;
        }
        if (rc) break;
        i += run;
    }
    free(buf);
    if (rc == 0 && fsync(wb->dev_fd)) rc = -1;
    return rc;
}

/* 执行一次落盘。auto=1 表示后台 flusher 攒批触发。 */
static int do_flush(wb_ctx_t *wb, int auto_call) {
    pthread_mutex_lock(&wb->lock);
    if (wb->flushing_busy) { pthread_mutex_unlock(&wb->lock); return 0; }
    if (wb->active_cnt == 0) {
        /* 没有脏块：空操作，不计落盘次数 */
        wb->writes_since_flush = 0;
        pthread_cond_broadcast(&wb->idle_cv);
        pthread_mutex_unlock(&wb->lock);
        return 0;
    }
    /* 快照切换：active 整体挪到 flushing，新标脏从空 active 重新累积。 */
    uint64_t *tmp = wb->flushing;
    wb->flushing = wb->active;
    wb->active = tmp;
    memset(wb->active, 0, wb->words * sizeof(uint64_t));
    wb->flush_cnt = wb->active_cnt;
    wb->active_cnt = 0;
    wb->flushing_busy = 1;
    wb->seq++;
    uint32_t seq = wb->seq;

    uint32_t cap = wb->flush_cnt;
    uint32_t *ids = malloc((size_t)cap * sizeof(uint32_t));
    if (!ids) {
        /* 内存失败：把快照并回 active，状态完全回滚 */
        for (size_t w = 0; w < wb->words; w++) wb->active[w] |= wb->flushing[w];
        wb->active_cnt = wb->flush_cnt;
        memset(wb->flushing, 0, wb->words * sizeof(uint64_t));
        wb->flush_cnt = 0;
        wb->flushing_busy = 0;
        pthread_mutex_unlock(&wb->lock);
        return -1;
    }
    uint32_t n = collect_ids(wb, ids);
    pthread_mutex_unlock(&wb->lock);

    /* 慢路径：所有 IO 在锁外做，标脏快路径不受阻塞。
     * 顺序：块表批量标脏 -> 写设备 -> 块表批量清脏 -> 落盘记录进对象存储。
     * 标脏先于设备写并 fsync，崩溃后恢复按 dirty 列重放，只多不丢。 */
    int rc = bt_mark_dirty_batch(&wb->bt, ids, n);
    if (rc == 0) rc = write_device(wb, ids, n, seq);
    if (rc == 0) rc = bt_apply_flush(&wb->bt, ids, n, seq);

    pthread_mutex_lock(&wb->lock);
    if (rc == 0) {
        /* 设备与块表都成功后才写对象存储，落盘记录只记成功的落盘。 */
        wb_record_t rec = {
            WB_MAGIC, seq, n, ids[0], ids[n - 1], {0, 0, 0}
        };
        char key[64];
        snprintf(key, sizeof(key), "flush-%010u", seq);
        if (os_put(&wb->os, key, &rec, sizeof(rec))) rc = -1;
    }
    if (rc == 0) {
        memset(wb->flushing, 0, wb->words * sizeof(uint64_t));
        wb->flush_cnt = 0;
        wb->st.flushes++;
        if (auto_call) wb->st.auto_flushes++;
        wb->st.blocks_flushed += n;
        wb->writes_since_flush = 0;
    } else {
        /* 失败不丢脏：快照并回 active，等下一轮重新落盘。
         * 落盘期间被重新标脏的块已在 active 里，OR 不重复占位；
         * 因此计数不能简单相加，按位图重算，保持 active_cnt==置位数。 */
        for (size_t w = 0; w < wb->words; w++) wb->active[w] |= wb->flushing[w];
        wb->active_cnt = 0;
        for (size_t w = 0; w < wb->words; w++)
            wb->active_cnt += (uint32_t)__builtin_popcountll(wb->active[w]);
        memset(wb->flushing, 0, wb->words * sizeof(uint64_t));
        wb->flush_cnt = 0;
        wb->st.flush_failures++;
    }
    wb->flushing_busy = 0;
    pthread_cond_broadcast(&wb->idle_cv);
    pthread_mutex_unlock(&wb->lock);
    free(ids);
    return rc;
}

static void *flusher_main(void *arg) {
    wb_ctx_t *wb = arg;
    struct timespec ts;
    pthread_mutex_lock(&wb->lock);
    while (!wb->stop) {
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += WB_FLUSH_INTERVAL_MS * 1000000L;
        if (ts.tv_nsec >= 1000000000L) { ts.tv_nsec -= 1000000000L; ts.tv_sec++; }
        pthread_cond_timedwait(&wb->work_cv, &wb->lock, &ts);

        /* 触发条件只认两种：攒够 WB_FLUSH_BATCH 次写、强制请求(drain/
         * 显式flush)。定时唤醒只用于检查，绝不因超时而落盘——
         * 否则写不足 10 次也落盘会破坏 落盘 <= 写入/10 的比例。
         * paused 时不自动落盘。stop 不触发落盘：关闭时残留的内存脏块
         * 保持原样，崩溃恢复语义由块表 dirty 列 + wb_recover 承担。 */
        int ready = !wb->paused && wb->active_cnt > 0 &&
                    (wb->force ||
                     wb->writes_since_flush >= WB_FLUSH_BATCH);
        if (!ready) continue;
        wb->force = 0;
        pthread_mutex_unlock(&wb->lock);
        (void)do_flush(wb, 1);
        pthread_mutex_lock(&wb->lock);
    }
    pthread_mutex_unlock(&wb->lock);
    return NULL;
}

int wb_open(wb_ctx_t **out, const char *db_dir, const char *os_dir,
            const char *device_path, uint32_t nblocks, uint32_t block_size) {
    if (!out || nblocks == 0) return -1;
    if (block_size < sizeof(wb_blk_hdr_t) + sizeof(wb_record_t)) return -1;
    if (ensure_dir(db_dir) || ensure_dir(os_dir)) return -1;

    wb_ctx_t *wb = calloc(1, sizeof(*wb));
    if (!wb) return -1;
    if (pthread_mutex_init(&wb->lock, NULL)) { free(wb); return -1; }
    if (pthread_cond_init(&wb->work_cv, NULL) ||
        pthread_cond_init(&wb->idle_cv, NULL)) goto fail_locks;
    wb->nblocks = nblocks;
    wb->block_size = block_size;
    wb->words = ((size_t)nblocks + 63) / 64;
    wb->active = calloc(wb->words, sizeof(uint64_t));
    wb->flushing = calloc(wb->words, sizeof(uint64_t));
    wb->dev_fd = -1; wb->bt.fd = -1; wb->os.dirfd = -1;
    if (!wb->active || !wb->flushing) goto fail;

    char bt_path[512];
    if (join(bt_path, sizeof(bt_path), db_dir, "blocktab.db")) goto fail;
    if (bt_open(bt_path, &wb->bt) == 0) {
        if (wb->bt.nblocks != nblocks || wb->bt.block_size != block_size) goto fail;
    } else if (bt_create(bt_path, nblocks, block_size, &wb->bt)) {
        goto fail;
    }
    if (os_open(os_dir, &wb->os)) goto fail;
    init_seq_from_os(wb);

    wb->dev_fd = open(device_path, O_RDWR | O_CREAT, 0644);
    if (wb->dev_fd < 0) goto fail;
    if (ftruncate(wb->dev_fd, (off_t)nblocks * block_size)) goto fail;

    if (pthread_create(&wb->flusher, NULL, flusher_main, wb)) goto fail;
    wb->flusher_started = 1;

    *out = wb;
    return 0;
fail:
    if (wb->bt.fd >= 0) bt_close(&wb->bt);
    if (wb->os.dirfd >= 0) os_close(&wb->os);
    if (wb->dev_fd >= 0) close(wb->dev_fd);
    pthread_cond_destroy(&wb->work_cv);
    pthread_cond_destroy(&wb->idle_cv);
fail_locks:
    pthread_mutex_destroy(&wb->lock);
    free(wb->active); free(wb->flushing); free(wb);
    return -1;
}

void wb_close(wb_ctx_t *wb) {
    if (!wb) return;
    if (wb->flusher_started) {
        pthread_mutex_lock(&wb->lock);
        wb->stop = 1;
        pthread_cond_signal(&wb->work_cv);
        pthread_mutex_unlock(&wb->lock);
        pthread_join(wb->flusher, NULL);
    }
    bt_close(&wb->bt);
    os_close(&wb->os);
    if (wb->dev_fd >= 0) close(wb->dev_fd);
    pthread_cond_destroy(&wb->work_cv);
    pthread_cond_destroy(&wb->idle_cv);
    pthread_mutex_destroy(&wb->lock);
    free(wb->active);
    free(wb->flushing);
    free(wb);
}

int wb_mark(wb_ctx_t *wb, uint32_t id) {
    if (id >= wb->nblocks) {
        pthread_mutex_lock(&wb->lock);
        wb->st.rejected++;
        pthread_mutex_unlock(&wb->lock);
        return -1;
    }
    pthread_mutex_lock(&wb->lock);
    wb->st.writes++;
    wb->writes_since_flush++;
    int already = bm_set(wb->active, id);
    if (!already) {
        /* 纯内存置脏：写路径不做任何 IO。
         * 块表（数据库）的 dirty 列在后台落盘批次里统一写。 */
        wb->active_cnt++;
        wb->st.dirty_marks++;
    }
    if (wb->writes_since_flush >= WB_FLUSH_BATCH)
        pthread_cond_signal(&wb->work_cv); /* 只发信号，不等待、不做 IO */
    pthread_mutex_unlock(&wb->lock);
    return 0;
}

int wb_write(wb_ctx_t *wb, uint32_t id) {
    /* 服务端写路径：标脏即返回，落盘完全由后台 flusher 承担。 */
    return wb_mark(wb, id);
}

int wb_flush(wb_ctx_t *wb) {
    /* 显式落盘：置 force 让后台不会因攒批不足而拖延，
     * 自己也尝试执行；与后台线程并发时 flushing_busy 保证只有一个真做。 */
    pthread_mutex_lock(&wb->lock);
    wb->force = 1;
    pthread_cond_signal(&wb->work_cv);
    pthread_mutex_unlock(&wb->lock);
    return do_flush(wb, 0);
}

void wb_pause(wb_ctx_t *wb) {
    pthread_mutex_lock(&wb->lock);
    wb->paused = 1;
    /* 等正在进行的那一批落盘结束，返回后系统静止，功能断言才有确定性。 */
    while (wb->flushing_busy)
        pthread_cond_wait(&wb->idle_cv, &wb->lock);
    pthread_mutex_unlock(&wb->lock);
}

void wb_resume(wb_ctx_t *wb) {
    pthread_mutex_lock(&wb->lock);
    wb->paused = 0;
    pthread_cond_signal(&wb->work_cv);
    pthread_mutex_unlock(&wb->lock);
}

int wb_drain(wb_ctx_t *wb) {
    /* 主动把脏块刷到零，不依赖后台 flusher 是否 paused / 是否攒够批。
     * 每轮：有脏就同步 do_flush；正在被后台刷就等 idle 广播。 */
    for (int round = 0; round < 1000000; round++) {
        pthread_mutex_lock(&wb->lock);
        uint32_t pending = bm_union_count(wb);
        int busy = wb->flushing_busy;
        pthread_mutex_unlock(&wb->lock);
        if (pending == 0) return 0;
        if (busy) {
            pthread_mutex_lock(&wb->lock);
            while (wb->flushing_busy)
                pthread_cond_wait(&wb->idle_cv, &wb->lock);
            pthread_mutex_unlock(&wb->lock);
        } else {
            pthread_mutex_lock(&wb->lock);
            wb->force = 1;
            pthread_cond_signal(&wb->work_cv);
            pthread_mutex_unlock(&wb->lock);
            if (do_flush(wb, 0)) return -1;
        }
    }
    return -1;
}

uint32_t wb_pending(wb_ctx_t *wb) {
    pthread_mutex_lock(&wb->lock);
    uint32_t v = bm_union_count(wb);
    pthread_mutex_unlock(&wb->lock);
    return v;
}

uint32_t wb_nblocks(const wb_ctx_t *wb) { return wb->nblocks; }

void wb_stats(wb_ctx_t *wb, wb_stats_t *out) {
    pthread_mutex_lock(&wb->lock);
    *out = wb->st;
    pthread_mutex_unlock(&wb->lock);
}

int wb_status_json(wb_ctx_t *wb, char *buf, size_t cap) {
    pthread_mutex_lock(&wb->lock);
    int n = snprintf(buf, cap,
        "{\"blocks\":%u,\"pending\":%u,\"flushing\":%u,\"writes\":%llu,"
        "\"dirty_marks\":%llu,\"flushes\":%llu,\"auto_flushes\":%llu,"
        "\"blocks_flushed\":%llu,\"rejected\":%llu}",
        wb->nblocks, bm_union_count(wb), wb->flush_cnt,
        (unsigned long long)wb->st.writes,
        (unsigned long long)wb->st.dirty_marks,
        (unsigned long long)wb->st.flushes,
        (unsigned long long)wb->st.auto_flushes,
        (unsigned long long)wb->st.blocks_flushed,
        (unsigned long long)wb->st.rejected);
    pthread_mutex_unlock(&wb->lock);
    return n > 0 && (size_t)n < cap ? n : -1;
}

int wb_recover(wb_ctx_t *wb) {
    pthread_mutex_lock(&wb->lock);
    memset(wb->active, 0, wb->words * sizeof(uint64_t));
    memset(wb->flushing, 0, wb->words * sizeof(uint64_t));
    wb->active_cnt = 0;
    wb->flush_cnt = 0;
    pthread_mutex_unlock(&wb->lock);

    uint32_t total = 0;
    uint32_t start = 0;
    enum { BATCH = 4096 };
    uint32_t *ids = malloc(BATCH * sizeof(uint32_t));
    if (!ids) return -1;
    for (;;) {
        uint32_t got = 0;
        long next = bt_list_dirty(&wb->bt, start, ids, BATCH, &got);
        if (next < 0) { free(ids); return -1; }
        pthread_mutex_lock(&wb->lock);
        for (uint32_t i = 0; i < got; i++) {
            if (!bm_test(wb->active, ids[i])) {
                bm_set(wb->active, ids[i]);
                wb->active_cnt++;
                total++;
            }
        }
        pthread_mutex_unlock(&wb->lock);
        if ((uint32_t)next >= wb->nblocks) break;
        start = (uint32_t)next;
    }
    free(ids);
    return (int)total;
}
