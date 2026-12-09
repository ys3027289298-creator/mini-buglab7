#include "wal.h"
#include <string.h>

/* ---- CRC32 (IEEE 802.3)，逐帧校验，撕裂/损坏帧整帧丢弃 ---- */
static unsigned crc32(const unsigned char *p, size_t n) {
    static unsigned table[256];
    static int built = 0;
    if (!built) {
        for (unsigned i = 0; i < 256; i++) {
            unsigned c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        built = 1;
    }
    unsigned c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) c = table[(c ^ p[i]) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static void put16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }
static void put32(unsigned char *p, unsigned v) {
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);  p[3] = (unsigned char)v;
}
static unsigned get16(const unsigned char *p) { return ((unsigned)p[0] << 8) | p[1]; }
static unsigned get32(const unsigned char *p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) |
           ((unsigned)p[2] << 8) | (unsigned)p[3];
}

static void frame_pack(unsigned char *f, unsigned char type, unsigned seq, int key, int val) {
    put16(f, WAL_MAGIC);
    f[2] = type;
    put32(f + 3, seq);
    put32(f + 7, (unsigned)key);
    put32(f + 11, (unsigned)val);
    put32(f + 15, crc32(f, 15));
}

/* 校验一帧：magic、长度、CRC 任一不成立即为无效帧（撕裂尾/损坏） */
static int frame_valid(const unsigned char *f) {
    if (get16(f) != WAL_MAGIC) return 0;
    if (f[2] != WAL_TYPE_DATA && f[2] != WAL_TYPE_COMMIT) return 0;
    return crc32(f, 15) == get32(f + 15);
}

void wal_open(walfile_t *w, int replica_id, int roll_every) {
    memset(w, 0, sizeof(*w));
    w->replica_id = replica_id;
    w->roll_every = roll_every;
    w->nseg = 1;
    w->next_seq = 1;
}

static wal_seg_t *active(walfile_t *w) {
    if (w->nseg <= 0) { w->nseg = 1; }      /* 任何路径下都保证至少有一个活动段 */
    if (w->nseg > WAL_MAX_SEGS) w->nseg = WAL_MAX_SEGS;
    return &w->seg[w->nseg - 1];
}

static int roll(walfile_t *w) {
    if (w->nseg >= WAL_MAX_SEGS) return 0;
    wal_seg_t *cur = active(w);
    /* 空段不封存：否则会留下零长度封存段，崩溃压缩后段表可能空掉 */
    if (cur->len == 0) { w->frames_in_seg = 0; return 1; }
    cur->sealed = 1;                        /* 封存与是否落盘无关，flush 时才上传 */
    w->nseg++;
    w->frames_in_seg = 0;
    return 1;
}

static int write_frame(walfile_t *w, unsigned char type, int key, int val) {
    wal_seg_t *s = active(w);
    if (s->sealed) { if (!roll(w)) return 0; s = active(w); }
    if (s->len + (long)WAL_FRAME > WAL_SEG_CAP) {
        if (!roll(w)) return 0;
        s = active(w);
    }
    if (w->nseg <= 0 || w->nseg > WAL_MAX_SEGS) return 0;
    frame_pack(s->buf + s->len, type, w->next_seq, key, val);
    s->len += WAL_FRAME;
    w->frames_in_seg++;
    w->next_seq++;
    if (w->roll_every > 0 && w->frames_in_seg >= w->roll_every)
        if (!roll(w)) return 0;         /* 段表耗尽时明确失败，不写越界 */
    return 1;
}

int wal_append(walfile_t *w, int key, int val) {
    if (key < 0 || key >= WAL_KEYS) return 0;
    return write_frame(w, WAL_TYPE_DATA, key, val);
}

int wal_commit(walfile_t *w) {
    if (!write_frame(w, WAL_TYPE_COMMIT, 0, 0)) return 0;
    w->commit_seq = w->next_seq - 1;
    if (w->nrows < WAL_ROWS) {
        wal_row_t *r = &w->rows[w->nrows++];
        r->batch_id = w->nrows;
        r->last_seq = w->commit_seq;
        r->first_seq = w->nrows == 1 ? 1 : w->rows[w->nrows - 2].last_seq + 1;
        r->durable = 0;
        r->nrec = 0;
        for (int si = 0; si < w->nseg; si++)
            for (long off = 0; off + (long)WAL_FRAME <= w->seg[si].len; off += WAL_FRAME) {
                unsigned char *f = w->seg[si].buf + off;
                if (f[2] == WAL_TYPE_DATA) {
                    unsigned sq = get32(f + 3);
                    if (sq >= r->first_seq && sq <= r->last_seq) r->nrec++;
                }
            }
    }
    return 1;
}

int wal_flush(walfile_t *w) {
    for (int i = 0; i < w->nseg; i++) {
        wal_seg_t *s = &w->seg[i];
        if (s->len < s->durable_len) return 0;
        /* 持久化点推进：已封存段整体进对象存储，活动段推进到当前易失长度 */
        s->durable_len = s->len;
        if (s->sealed) s->uploaded = 1;
    }
    w->durable_seq = w->next_seq - 1;
    for (int i = 0; i < w->nrows; i++)
        if (w->rows[i].last_seq <= w->durable_seq) w->rows[i].durable = 1;
    return 1;
}

void wal_crash(walfile_t *w) {
    /* 易失缓冲区回滚到持久点：未落盘的帧全部消失；
       零持久长度的段（滚过但从未 flush）整段丢弃并压缩段表，
       保证同一份持久数据在任何环境下段布局一致、回放结果一致 */
    int keep = 0;
    for (int i = 0; i < w->nseg; i++) {
        w->seg[i].len = w->seg[i].durable_len;
        if (w->seg[i].durable_len > 0) {
            if (keep != i) w->seg[keep] = w->seg[i];
            keep++;
        }
    }
    w->nseg = keep;
    if (w->nseg == 0) w->nseg = 1;      /* 至少保留一个空活动段 */
    wal_seg_t *act = active(w);
    act->sealed = 0;                    /* 活动段永远可写，否则下次写入会错误地再滚动 */
    if (act->len == 0) act->uploaded = 0;

    /* 日志表里没等到落盘的批次随数据一起丢弃，行表压缩 */
    unsigned max_seq = w->durable_seq;
    w->next_seq = max_seq + 1;
    w->commit_seq = 0;
    int krows = 0;
    for (int i = 0; i < w->nrows; i++) {
        if (w->rows[i].durable && w->rows[i].last_seq <= max_seq) {
            w->commit_seq = w->rows[i].last_seq;
            w->rows[krows++] = w->rows[i];
        }
    }
    w->nrows = krows;
    w->frames_in_seg = (int)(act->len / WAL_FRAME);
}

void wal_crash_torn(walfile_t *w, int tear) {
    wal_crash(w);
    wal_seg_t *s = active(w);
    if (tear > 0 && s->durable_len + tear <= WAL_SEG_CAP) {
        /* 崩溃瞬间只写进来一部分：暴露区是乱码残片，CRC/magic 必然不过 */
        memset(s->buf + s->durable_len, 0xA5, (size_t)tear);
        s->len = s->durable_len + tear;
    }
}

void wal_replay_open(walfile_t *w) {
    memset(w->view, 0, sizeof(w->view));
    w->applied = 0;
    w->unique_keys = 0;
    w->rp_seg = 0;
    w->rp_off = 0;
    w->rp_commit = 0;
    w->rp_bad = 0;
    /* 预扫：DATA 帧在日志中先于 COMMIT 帧，先确定已提交水位与撕裂尾边界，
       正式回放时每帧只需一次 O(1) 比较，单帧延迟均匀 */
    for (int si = 0; si < w->nseg && !w->rp_bad; si++) {
        const wal_seg_t *s = &w->seg[si];
        long off = 0;
        while (off + (long)WAL_FRAME <= s->len) {
            const unsigned char *f = s->buf + off;
            if (!frame_valid(f)) { w->rp_bad = 1; break; }
            if (f[2] == WAL_TYPE_COMMIT) w->rp_commit = get32(f + 3);
            off += WAL_FRAME;
        }
        if (off < s->len) w->rp_bad = 1;       /* 段尾残帧：撕裂尾 */
    }
}

/* 推进一帧。返回 1 表示处理了一帧；0 表示回放结束（含撕裂尾截断/段尾残片） */
int wal_replay_step(walfile_t *w) {
    while (w->rp_seg < w->nseg) {
        const wal_seg_t *s = &w->seg[w->rp_seg];
        if (w->rp_off + (long)WAL_FRAME > s->len) {
            if (w->rp_off < s->len) return 0;  /* 撕裂尾残片，后面全部丢弃 */
            w->rp_seg++;
            w->rp_off = 0;
            continue;
        }
        const unsigned char *f = s->buf + w->rp_off;
        if (!frame_valid(f)) return 0;         /* 坏帧即撕裂尾：立即停 */
        w->rp_off += WAL_FRAME;
        unsigned seq = get32(f + 3);
        if (f[2] == WAL_TYPE_DATA && seq <= w->rp_commit) {
            /* 提交水位之内的数据才应用；顺序覆盖 => 同键留下最后写入值 */
            int key = (int)get32(f + 7);
            int val = (int)get32(f + 11);
            if (key >= 0 && key < WAL_KEYS) {
                if (!w->view[key].present) { w->view[key].present = 1; w->unique_keys++; }
                w->view[key].val = val;
                w->view[key].seq = seq;
                w->applied++;
            }
        }
        return 1;
    }
    return 0;
}

int wal_replay(walfile_t *w) {
    wal_replay_open(w);
    while (wal_replay_step(w)) { }
    return (int)w->applied;
}

int wal_read(const walfile_t *w, int key, int *val) {
    if (key < 0 || key >= WAL_KEYS || !w->view[key].present) return 0;
    *val = w->view[key].val;
    return 1;
}

unsigned wal_digest(const walfile_t *w) {
    /* 只依赖 (key, 最终值) 集合，与内存布局无关：同一份日志在任何环境摘要一致 */
    unsigned h = 2166136261u;
    for (int k = 0; k < WAL_KEYS; k++) {
        if (!w->view[k].present) continue;
        h ^= (unsigned)k;          h *= 16777619u;
        h ^= (unsigned)w->view[k].val; h *= 16777619u;
    }
    return h;
}

wal_progress_t wal_progress(const walfile_t *w) {
    wal_progress_t p;
    memset(&p, 0, sizeof(p));
    p.replica_id = w->replica_id;
    p.durable_seq = w->durable_seq;
    p.applied_seq = w->commit_seq;
    p.segments = w->nseg;
    for (int i = 0; i < w->nseg; i++) if (w->seg[i].uploaded) p.uploaded_segments++;
    p.log_rows = w->nrows;
    return p;
}
