#ifndef OBJSTORE_H
#define OBJSTORE_H

#include <stdint.h>
#include <stddef.h>

/*
 * 极简对象存储：一个目录就是一个桶，每个对象一个不可变文件。
 * 落盘记录（flush record）写完设备、清完块表之后追加到这里，
 * key 即落盘序号，天然只记录成功的落盘，不记失败的。
 * put 走临时文件 + rename，保证对象要么完整可见要么不存在。
 */
typedef struct {
    char dir[256];
    int  dirfd;
} objstore_t;

int  os_open(const char *dir, objstore_t *os);
void os_close(objstore_t *os);
/* 写对象。返回 0 成功，负数失败（key 非法/已存在/IO 错）。 */
int  os_put(objstore_t *os, const char *key, const void *data, size_t len);
/* 读对象到 buf（容量 cap），实际长度写入 *len。缓冲不够返回 -1。 */
int  os_get(objstore_t *os, const char *key, void *buf, size_t cap, size_t *len);
/* 列出对象 key，按字典序填入 keys（容量 cap），返回对象个数，装满返回 -1。 */
int  os_list(objstore_t *os, char keys[][64], int cap);

#endif
