#ifndef WRITEBACK_H
#define WRITEBACK_H

#include <stdint.h>
#include <stddef.h>
#include <pthread.h>
#include "blocktab.h"
#include "objstore.h"

/*
 * 服务端写路径上的回写脏块跟踪器。
 *
 * 针对上一版三个毛病的设计：
 *  1. 每次标脏都落盘 -> 标脏路径只动内存位图，绝不做 IO；后台 flusher
 *     攒够 WB_FLUSH_BATCH 次写才合并落盘一批，一天的落盘次数
 *     <= 写入次数/10。
 *  2. 写延迟被 fsync 拉高 -> wb_mark / wb_write 的快路径只有一次
 *     互斥锁 + 位图置位 + 条件变量信号；pwrite/fsync 全部在后台
 *     flusher 线程的慢路径、且在锁外执行，写线程永不被 IO 阻塞。
 *  3. 刷完脏块数不归零 -> 用 active/flushing 两张位图做快照切换，
 *     flush 期间新标脏进 active，快照里的块刷干净后只清 flushing，
 *     脏块计数任何时刻都精确，刷完（且期间无新脏）必然归零。
 *
 * 同一块标多次只占位图一个 bit -> 连续标一万次同一块，脏块数仍是 1。
 */

#define WB_DEFAULT_BLOCK_SIZE 4096u
/* 至少攒够这么多次写才允许自动落盘一批，保证 1/10 的落盘比例。 */
#define WB_FLUSH_BATCH 10
/* 没攒够一批时，后台落盘的最长等待（毫秒）。 */
#define WB_FLUSH_INTERVAL_MS 100

typedef struct wb_ctx wb_ctx_t;

typedef struct {
    uint64_t writes;        /* 写入（标脏）总次数，重复标同一块也算 */
    uint64_t dirty_marks;   /* 真正新置脏的次数（去重后） */
    uint64_t flushes;       /* 成功落盘的批次数 */
    uint64_t auto_flushes;  /* 写路径攒批自动触发的落盘次数 */
    uint64_t blocks_flushed;/* 落盘的块次（每块每批一次） */
    uint64_t flush_failures;
    uint64_t rejected;      /* 越界等拒绝次数 */
} wb_stats_t;

/* 打开（不存在则新建）回写上下文。nblocks 即块的个数，支持到百万级。 */
int  wb_open(wb_ctx_t **out, const char *db_dir, const char *os_dir,
             const char *device_path, uint32_t nblocks, uint32_t block_size);
/* 关闭：不做隐式落盘，是否先 drain 由调用方决定。 */
void wb_close(wb_ctx_t *wb);

/* 标脏：写路径快接口。纯内存、O(1)、不做 IO。越界返回 -1。 */
int  wb_mark(wb_ctx_t *wb, uint32_t id);
/* 服务端一次写入：等价 wb_mark，落盘由后台 flusher 异步完成，立即返回。 */
int  wb_write(wb_ctx_t *wb, uint32_t id);
/* 显式同步落盘：把当前所有脏块合并、相邻块合并写、清块表、写落盘记录。
 * 没有脏块时是空操作并返回 0。与后台 flusher 并发安全。 */
int  wb_flush(wb_ctx_t *wb);
/* 等待后台把脏块刷到归零（flush 期间又标脏会再刷一轮）。 */
int  wb_drain(wb_ctx_t *wb);
/* 暂停/恢复后台自动落盘。pause 返回时正在进行的批次已结束，系统静止，
 * 供管理操作或需要确定性的功能测试使用；显式 flush/drain 不受暂停影响。 */
void wb_pause(wb_ctx_t *wb);
void wb_resume(wb_ctx_t *wb);

/* 前端接口：当前等着落盘的块数（active + flushing 两张位图之和）。 */
uint32_t wb_pending(wb_ctx_t *wb);
uint32_t wb_nblocks(const wb_ctx_t *wb);
void     wb_stats(wb_ctx_t *wb, wb_stats_t *out);
/* 前端状态 JSON，写入 buf，返回长度。 */
int      wb_status_json(wb_ctx_t *wb, char *buf, size_t cap);

/* 重开后从块表恢复脏集合，返回恢复出的脏块数。 */
int  wb_recover(wb_ctx_t *wb);

#endif
