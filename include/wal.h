#ifndef WAL_H
#define WAL_H
#include <stddef.h>

/* 崩溃一致的预写日志（WAL）。
 *
 * 存储模型（全内存模拟，语义与真实链路一一对应）：
 *   - 写入路径上每条变更先落一条 DATA 帧，事务结束写 COMMIT 帧；
 *   - 帧带 magic + CRC32，崩溃造成的撕裂尾在回放时按校验失败截断；
 *   - 段（segment）写满或按策略滚动，已封存段在 flush 时“上传对象存储”；
 *   - flush 之前的数据只在易失缓冲区，崩溃即丢；flush 之后进入持久区；
 *   - 日志表（log table）逐批记录提交与落盘状态，progress 接口供前端查副本进度。
 */

#define WAL_FRAME      19u                 /* magic2 + type1 + seq4 + key4 + val4 + crc4 */
#define WAL_MAGIC      0x5741u             /* "WA" */
#define WAL_TYPE_DATA  1u
#define WAL_TYPE_COMMIT 2u
#define WAL_SEG_CAP    4096
#define WAL_MAX_SEGS   512
#define WAL_KEYS       2048                /* 合法键区间 [0, WAL_KEYS) */
#define WAL_BATCH      2000
#define WAL_ROWS       256

typedef struct {
    unsigned char buf[WAL_SEG_CAP];
    long len;                 /* 易失长度（含未落盘数据） */
    long durable_len;         /* 持久长度（flush 后才推进） */
    int  sealed;              /* 已封存，不再写入 */
    int  uploaded;            /* 封存段已进对象存储 */
} wal_seg_t;

typedef struct { int key; int val; unsigned seq; int present; } wal_cell_t;

/* 日志表一行：一批提交的元数据与落盘标记 */
typedef struct {
    int batch_id;
    unsigned first_seq;
    unsigned last_seq;
    int nrec;
    int durable;
} wal_row_t;

typedef struct {
    int replica_id;
    int roll_every;           /* 0=仅按容量滚动；>0=每写 N 帧强制滚动 */
    wal_seg_t seg[WAL_MAX_SEGS];
    int nseg;
    unsigned next_seq;
    unsigned commit_seq;      /* 最近一条 COMMIT 帧的 seq */
    unsigned durable_seq;     /* 已落盘的最大 seq */
    int frames_in_seg;
    wal_cell_t view[WAL_KEYS];
    unsigned applied;         /* 上次回放实际应用的 DATA 条数 */
    unsigned unique_keys;     /* 回放视图中不同键的数量 */
    wal_row_t rows[WAL_ROWS];
    int nrows;
    /* 帧级回放状态机：open 初始化，step 每调用一次推进一个帧 */
    int  rp_seg; long rp_off; unsigned rp_commit; int rp_bad;
} walfile_t;

/* 前端进度视图：每个副本一份 */
typedef struct {
    int replica_id;
    unsigned durable_seq;
    unsigned applied_seq;
    int segments;
    int uploaded_segments;
    int log_rows;
} wal_progress_t;

void          wal_open(walfile_t *w, int replica_id, int roll_every);
int           wal_append(walfile_t *w, int key, int val);
int           wal_commit(walfile_t *w);
int           wal_flush(walfile_t *w);
void          wal_crash(walfile_t *w);                  /* 丢弃所有未落盘数据后重启 */
void          wal_crash_torn(walfile_t *w, int tear);  /* 重启并在活动段尾部制造撕裂 */
int           wal_replay(walfile_t *w);                /* 返回应用条数，结果写入 view */
void          wal_replay_open(walfile_t *w);           /* 帧级回放：初始化 */
int           wal_replay_step(walfile_t *w);           /* 帧级回放：推进一帧，0=结束 */
int           wal_read(const walfile_t *w, int key, int *val);
unsigned      wal_digest(const walfile_t *w);          /* 视图确定性摘要 */
wal_progress_t wal_progress(const walfile_t *w);

#endif
