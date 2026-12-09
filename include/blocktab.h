#ifndef BLOCKTAB_H
#define BLOCKTAB_H

#include <stdint.h>
#include <stddef.h>

/*
 * 数据库里的块表：每个块一行，落盘在一个定长记录文件里。
 * 记录布局（16 字节，小端）：
 *   uint32 id      块号
 *   uint32 seq     最后一次成功落盘的序号
 *   uint32 dirty   1=等着落盘，0=已干净
 *   uint32 pad     对齐保留
 * 脏块表就是这张表的 dirty 列，标脏/刷净都走它，不落独立旁路结构。
 */
#define BT_RECORD_SIZE 16

typedef struct {
    int      fd;
    uint32_t nblocks;
    uint32_t block_size;
} blocktab_t;

typedef struct {
    uint32_t id;
    uint32_t seq;
    uint32_t dirty;
} bt_info_t;

/* 新建块表（要求路径不存在），或打开已存在的块表。0 成功，负数失败。 */
int  bt_create(const char *path, uint32_t nblocks, uint32_t block_size, blocktab_t *bt);
int  bt_open(const char *path, blocktab_t *bt);
void bt_close(blocktab_t *bt);

/* 把一个块标成脏（幂等，已脏不重复计数）。越界返回 -1。 */
int  bt_mark_dirty(blocktab_t *bt, uint32_t id);
/* 批量标脏：只写 dirty 列，整批结束才 fsync 一次。 */
int  bt_mark_dirty_batch(blocktab_t *bt, const uint32_t *ids, uint32_t n);
/* 一次落盘批量提交：把 ids[] 的 dirty 清 0、seq 写成 seq。 */
int  bt_apply_flush(blocktab_t *bt, const uint32_t *ids, uint32_t n, uint32_t seq);
int  bt_info(blocktab_t *bt, uint32_t id, bt_info_t *out);
uint32_t bt_dirty_count(blocktab_t *bt);
uint32_t bt_nblocks(const blocktab_t *bt);
/* 枚举脏块：从 start 起最多填 cap 个到 ids，*got 为本批个数；
 * 返回下一批续扫起点，等于 nblocks 表示扫完，负数出错。 */
long bt_list_dirty(blocktab_t *bt, uint32_t start, uint32_t *ids,
                   uint32_t cap, uint32_t *got);

#endif
