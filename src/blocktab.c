#define _POSIX_C_SOURCE 200809L
#include "blocktab.h"

#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>

/* 文件头 64 字节，记录从偏移 64 开始，按 16 字节定长排列。 */
#define BT_HEADER_SIZE 64
#define BT_MAGIC 0x31544242u /* "BBT1" */

static void put32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)(v);
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}
static uint32_t get32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static off_t bt_off(uint32_t id) {
    return (off_t)BT_HEADER_SIZE + (off_t)id * BT_RECORD_SIZE;
}

static int write_all(int fd, const void *buf, size_t len, off_t off) {
    const unsigned char *p = buf;
    while (len) {
        ssize_t n = pwrite(fd, p, len, off);
        if (n < 0) { if (errno == EINTR) continue; return -1; }
        p += n; off += n; len -= (size_t)n;
    }
    return 0;
}

static int read_all(int fd, void *buf, size_t len, off_t off) {
    unsigned char *p = buf;
    while (len) {
        ssize_t n = pread(fd, p, len, off);
        if (n < 0) { if (errno == EINTR) continue; return -1; }
        if (n == 0) return -1;
        p += n; off += n; len -= (size_t)n;
    }
    return 0;
}

static int bt_init_records(int fd, uint32_t nblocks) {
    /* 稀疏文件 + 逐条写头，百万块也只写实际触碰的页。 */
    unsigned char rec[BT_RECORD_SIZE];
    memset(rec, 0, sizeof(rec));
    for (uint32_t i = 0; i < nblocks; i++) {
        put32(rec, i);       /* id */
        put32(rec + 4, 0);   /* seq */
        put32(rec + 8, 0);   /* dirty */
        put32(rec + 12, 0);  /* pad */
        if (write_all(fd, rec, sizeof(rec), bt_off(i))) return -1;
    }
    return 0;
}

int bt_create(const char *path, uint32_t nblocks, uint32_t block_size, blocktab_t *bt) {
    if (nblocks == 0 || block_size == 0) return -1;
    int fd = open(path, O_RDWR | O_CREAT | O_EXCL, 0644);
    if (fd < 0) return -1;
    unsigned char hdr[BT_HEADER_SIZE];
    memset(hdr, 0, sizeof(hdr));
    put32(hdr, BT_MAGIC);
    put32(hdr + 4, 1u);
    put32(hdr + 8, nblocks);
    put32(hdr + 12, block_size);
    int rc = -1;
    if (write_all(fd, hdr, sizeof(hdr), 0) == 0 &&
        bt_init_records(fd, nblocks) == 0 &&
        fsync(fd) == 0) {
        bt->fd = fd; bt->nblocks = nblocks; bt->block_size = block_size;
        rc = 0;
    }
    if (rc) close(fd);
    return rc;
}

int bt_open(const char *path, blocktab_t *bt) {
    int fd = open(path, O_RDWR);
    if (fd < 0) return -1;
    unsigned char hdr[BT_HEADER_SIZE];
    if (read_all(fd, hdr, sizeof(hdr), 0) || get32(hdr) != BT_MAGIC) {
        close(fd);
        return -1;
    }
    bt->fd = fd;
    bt->nblocks = get32(hdr + 8);
    bt->block_size = get32(hdr + 12);
    if (bt->nblocks == 0 || bt->block_size == 0) { close(fd); return -1; }
    return 0;
}

void bt_close(blocktab_t *bt) {
    if (bt && bt->fd >= 0) { close(bt->fd); bt->fd = -1; }
}

int bt_mark_dirty(blocktab_t *bt, uint32_t id) {
    if (id >= bt->nblocks) return -1;
    /* 只写 dirty 这一列（4 字节），幂等：脏上写脏无副作用，
     * 去重计数由调用方的内存位图负责，这里不做读改写。 */
    unsigned char col[4];
    put32(col, 1u);
    if (write_all(bt->fd, col, sizeof(col), bt_off(id) + 8)) return -1;
    return fsync(bt->fd);
}

int bt_mark_dirty_batch(blocktab_t *bt, const uint32_t *ids, uint32_t n) {
    /* ids 升序：把连续 id 合成一段，整段读改写，一次 pwrite。 */
    unsigned char col[4];
    put32(col, 1u);
    uint32_t i = 0;
    while (i < n) {
        if (ids[i] >= bt->nblocks) return -1;
        uint32_t j = i + 1;
        while (j < n && ids[j] == ids[j - 1] + 1) j++;
        uint32_t run = j - i;
        if (run == 1) {
            if (write_all(bt->fd, col, sizeof(col), bt_off(ids[i]) + 8)) return -1;
        } else {
            size_t len = (size_t)run * BT_RECORD_SIZE;
            unsigned char *buf = malloc(len);
            if (!buf) return -1;
            if (read_all(bt->fd, buf, len, bt_off(ids[i]))) { free(buf); return -1; }
            for (uint32_t k = 0; k < run; k++) put32(buf + k * BT_RECORD_SIZE + 8, 1u);
            int wr = write_all(bt->fd, buf, len, bt_off(ids[i]));
            free(buf);
            if (wr) return -1;
        }
        i = j;
    }
    return fsync(bt->fd); /* 整批一次 fsync */
}

/* 流式枚举脏块，每批最多 cap 个，写入 ids 并把本批个数写到 *got；
 * 返回值为下一批的续扫起点，等于 nblocks 表示扫完，负数出错。 */
long bt_list_dirty(blocktab_t *bt, uint32_t start, uint32_t *ids, uint32_t cap, uint32_t *got) {
    enum { CHUNK = 4096 };
    static __thread unsigned char buf[CHUNK * BT_RECORD_SIZE];
    uint32_t produced = 0;
    uint32_t i = start;
    while (i < bt->nblocks && produced < cap) {
        uint32_t take = bt->nblocks - i;
        if (take > CHUNK) take = CHUNK;
        if (take > cap - produced) take = cap - produced;
        size_t len = (size_t)take * BT_RECORD_SIZE;
        if (read_all(bt->fd, buf, len, bt_off(i))) return -1;
        for (uint32_t k = 0; k < take; k++) {
            if (get32(buf + k * BT_RECORD_SIZE + 8))
                ids[produced++] = i + k;
        }
        i += take;
    }
    *got = produced;
    return (long)i;
}

/* 落盘批次的完整提交：一次读改写把整行写成
 * (id, seq, dirty=0)。标脏与清脏合并成这一次写，
 * 崩溃恢复按 dirty 列重放，语义等价于先标脏再清脏。 */
int bt_apply_flush(blocktab_t *bt, const uint32_t *ids, uint32_t n, uint32_t seq) {
    /* 连续 id 合成一段：整段一次 pread、改 seq/dirty、一次 pwrite。 */
    uint32_t i = 0;
    while (i < n) {
        if (ids[i] >= bt->nblocks) return -1;
        uint32_t j = i + 1;
        while (j < n && ids[j] == ids[j - 1] + 1) j++;
        uint32_t run = j - i;
        size_t len = (size_t)run * BT_RECORD_SIZE;
        unsigned char *buf = malloc(len);
        if (!buf) return -1;
        if (read_all(bt->fd, buf, len, bt_off(ids[i]))) { free(buf); return -1; }
        for (uint32_t k = 0; k < run; k++) {
            unsigned char *rec = buf + k * BT_RECORD_SIZE;
            put32(rec, ids[i] + k); /* id */
            put32(rec + 4, seq);    /* 落盘序号 */
            put32(rec + 8, 0u);     /* 清脏 */
            put32(rec + 12, 0u);    /* pad */
        }
        int wr = write_all(bt->fd, buf, len, bt_off(ids[i]));
        free(buf);
        if (wr) return -1;
        i = j;
    }
    return fsync(bt->fd);
}

int bt_info(blocktab_t *bt, uint32_t id, bt_info_t *out) {
    if (id >= bt->nblocks) return -1;
    unsigned char rec[BT_RECORD_SIZE];
    if (read_all(bt->fd, rec, sizeof(rec), bt_off(id))) return -1;
    out->id = get32(rec);
    out->seq = get32(rec + 4);
    out->dirty = get32(rec + 8);
    return 0;
}

uint32_t bt_dirty_count(blocktab_t *bt) {
    /* 批量顺序读，避免百万块时百万次 pread。 */
    enum { CHUNK = 4096 };
    unsigned char buf[CHUNK * BT_RECORD_SIZE];
    uint32_t count = 0;
    uint32_t left = bt->nblocks;
    off_t off = bt_off(0);
    while (left) {
        uint32_t take = left < CHUNK ? left : CHUNK;
        size_t len = (size_t)take * BT_RECORD_SIZE;
        if (read_all(bt->fd, buf, len, off)) break;
        for (uint32_t i = 0; i < take; i++)
            count += get32(buf + i * BT_RECORD_SIZE + 8) ? 1u : 0u;
        off += (off_t)len;
        left -= take;
    }
    return count;
}

uint32_t bt_nblocks(const blocktab_t *bt) { return bt->nblocks; }
