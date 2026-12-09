#ifndef INODE2_H
#define INODE2_H

#include <stddef.h>
#include <stdint.h>

/*
 * 节点表（node table）：名字 -> 节点号。
 *
 * 服务端内存里的名字查号表：按名字哈希到桶，桶内是链表，与最初的
 * “8 个桶、桶内链表”结构一致，但把原型里的五个缺陷全部修掉：
 *
 *   1. 键是【任意字节串】，长度由参数显式给出，不按 '\0' 截断；
 *      长度 0 也是合法名字，名字任意位置出现零字节都能区分。
 *   2. 哈希覆盖键的每一个字节（按 8 字节分块 + 尾部字节 + 最终混合），
 *      两个只有末字节不同的名字得到完全不同的哈希。
 *   3. 桶数可在创建时指定为任意正整数（8、16、…、2048 各档均可），
 *      定位用取模；仅当桶数是 2 的幂时走等价的按位与快路径，
 *      不再像旧代码那样把“取模”硬写成“按位与”。
 *   4. 同名（长度与每一个字节都相同）重复插入是幂等的：不新增记录、
 *      不覆盖已登记的节点号，查询永远回到同一个号。
 *   5. 容量动态增长：桶数组与记录都在堆上，负载超过 1 就翻倍重哈希，
 *      一百万个随机名字也能全部容纳。
 *
 * 查找先比较 64 位哈希、再比较长度、最后逐字节 memcmp，因此哈希碰撞
 * 只会触发一次精确比较，绝不会把 A 名字的号串给 B 名字。
 *
 * 线程模型：单线程服务路径使用（与本仓库其余组件一致），不加锁；
 * 多线程共享同一张表需要调用方自行同步。
 */

#define I2B 8          /* 默认桶数：与原始节点表的 8 桶一致 */
#define I2_NAME_MAX 64 /* 名字长度验收档位：0..64 字节 */

/* 一条节点记录。名字字节以柔性数组紧跟在记录尾部，按 len 精确分配，
 * 名字里可以包含 '\0'，拷贝与比较都以 len 为准。 */
typedef struct i2ent {
    uint64_t       hash;  /* 全键哈希（i2_hash_bytes 的结果） */
    int64_t        ino;   /* 登记的节点号 */
    size_t         len;   /* 名字字节数（可以为 0） */
    struct i2ent  *next;  /* 桶内链表下一条 */
    unsigned char  name[];
} i2ent_t;

typedef struct {
    i2ent_t      **head;     /* head[b]：第 b 个桶的链表头，NULL 表示空桶 */
    uint32_t       nbuckets; /* 当前桶数（任意正整数；扩容后会变大） */
    uint64_t       count;    /* 去重后的名字（记录）数 */
} i2tab_t;

/* 初始化一张空表，使用默认 I2B（8）个桶。重复初始化同一张表前必须先
 * i2_free。返回值保留给旧调用习惯：i2_init 本身无返回值。 */
void i2_init(i2tab_t *t);

/* 用指定桶数初始化。nbuckets 为 0 时回退到 I2B；桶数不要求是 2 的幂。
 * 成功返回 1，内存分配失败返回 0（此时表处于未初始化状态）。 */
int  i2_init_buckets(i2tab_t *t, size_t nbuckets);

/* 释放表内全部记录与桶数组；释放后 t 可重新 i2_init。 */
void i2_free(i2tab_t *t);

/* 预留至少 expected 条记录的桶容量，避免大批量插入时反复重哈希。
 * 可选优化；不调用也会在负载到 1 时自动扩容。 */
int  i2_reserve(i2tab_t *t, uint64_t expected);

/* 二进制安全的插入 / 幂等注册。
 *   name,len : 完整名字字节串（len 可为 0；name 为 NULL 时按空串处理）
 *   ino      : 要登记的节点号
 *   existing : 非 NULL 时，若名字已存在则写回【既有】节点号
 * 返回 1 表示该名字现在映射到一个节点号（新插入或原本就存在）；
 * 返回 0 表示参数错误或内存不足。
 * 同名重复插入保留第一次登记的节点号，不产生重复记录。 */
int  i2_add_len(i2tab_t *t, const void *name, size_t len,
                int64_t ino, int64_t *existing);

/* 二进制安全查询。命中返回 1 并把节点号写入 *ino；未命中返回 0。 */
int  i2_find_len(const i2tab_t *t, const void *name, size_t len, int64_t *ino);

/* C 字符串便捷接口：只适用于不含嵌入 '\0' 的传统名字（长度取 strlen）。
 * i2_add 对同名重复插入幂等，成功返回 1、失败返回 0。
 * i2_find 命中返回节点号（int），未命中返回 -1。
 * 含零字节的名字必须走 i2_add_len / i2_find_len。 */
int  i2_add(i2tab_t *t, const char *name, int ino);
int  i2_find(const i2tab_t *t, const char *name);

/* 诊断信息：当前记录数、当前桶数、最长桶链长度。 */
uint64_t i2_count(const i2tab_t *t);
size_t   i2_bucket_count(const i2tab_t *t);
size_t   i2_max_chain(const i2tab_t *t);

/* 哈希原语暴露给自测/探针：相同字节串永远得到相同哈希，且覆盖全部字节。 */
uint64_t i2_hash_bytes(const void *name, size_t len);

#endif /* INODE2_H */
