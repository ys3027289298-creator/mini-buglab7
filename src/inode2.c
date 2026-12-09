#include "inode2.h"

#include <stdlib.h>
#include <string.h>

/*
 * 节点表实现：长度前缀的二进制安全键 + 全字节哈希 + 任意桶数取模 +
 * 桶内链表 + 负载到 1 翻倍重哈希 + 同名幂等去重。
 *
 * 旧实现的问题与本文件的对应修复：
 *   - name[24]/strncpy(...,23) 截断长名 -> 记录用柔性数组按 len 精确分配；
 *   - h2/strcmp 依赖 '\0'，遇到零字节即截断 -> 哈希与比较都用显式 len；
 *   - 桶号 h & (I2B-1) 只对 2 的幂正确 -> 任意桶数用 %，2 的幂走掩码；
 *   - 同名每次都新插一条、find 取最新链首 -> 插入前先精确查重，幂等；
 *   - e[64] 固定容量 -> 动态桶数组 + 动态记录，自动扩容。
 */

/* 小端读取 8 个字节。逐字节拼装既避免严格别名/对齐问题，
 * 也让 -O0 下不依赖 libc memcpy；-O2 下编译器会合成一条 mov。 */
static uint64_t i2_load64le(const unsigned char *p) {
    return (uint64_t)p[0]
         | ((uint64_t)p[1] <<  8)
         | ((uint64_t)p[2] << 16)
         | ((uint64_t)p[3] << 24)
         | ((uint64_t)p[4] << 32)
         | ((uint64_t)p[5] << 40)
         | ((uint64_t)p[6] << 48)
         | ((uint64_t)p[7] << 56);
}

static uint64_t i2_rotl64(uint64_t x, int r) {
    return (x << r) | (x >> (64 - r));
}

/* SplitMix64 终混合：雪崩性质好，末字节差 1 也会把哈希打散。 */
static uint64_t i2_mix64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

uint64_t i2_hash_bytes(const void *name, size_t len) {
    const unsigned char *p = name ? (const unsigned char *)name : (const unsigned char *)"";
    /* 种子混入长度：长度不同的键即使前缀相同也不会落到同一哈希序列。 */
    uint64_t h = 0x243f6a8885a308d3ULL ^ (uint64_t)len;

    size_t i = 0;
    /* 每 8 个字节一块参与混合：64 字节名字只有 8 轮串行依赖。 */
    for (; i + 8 <= len; i += 8) {
        uint64_t w = i2_load64le(p + i);
        h ^= w;
        h = i2_rotl64(h, 23);
        h *= 0x9e3779b97f4a7c15ULL;
    }
    /* 尾部 0..7 个字节按小端拼成一个字，每个尾字节都参与。 */
    uint64_t tail = 0;
    for (size_t j = 0; i + j < len; ++j)
        tail |= (uint64_t)p[i + j] << (8 * j);
    h ^= tail;

    return i2_mix64(h);
}

/* 桶定位：任意桶数取模（修复旧代码写死 & (B-1) 的问题）；
 * 桶数为 2 的幂时掩码与取模等价且更快。 */
static uint32_t i2_bucket_index(uint32_t nbuckets, uint64_t h) {
    if ((nbuckets & (nbuckets - 1u)) == 0)
        return (uint32_t)(h & (uint64_t)(nbuckets - 1u));
    return (uint32_t)(h % (uint64_t)nbuckets);
}

int i2_init_buckets(i2tab_t *t, size_t nbuckets) {
    if (t == NULL)
        return 0;
    uint32_t b = (uint32_t)(nbuckets ? nbuckets : I2B);
    if (b == 0)
        b = I2B;
    t->head = (i2ent_t **)calloc(b, sizeof(i2ent_t *));
    if (t->head == NULL) {
        t->nbuckets = 0;
        t->count = 0;
        return 0;
    }
    t->nbuckets = b;
    t->count = 0;
    return 1;
}

void i2_init(i2tab_t *t) {
    (void)i2_init_buckets(t, I2B);
}

/* 用新的桶数组重哈希：记录节点本身不移动，只把链表按新桶号重新挂接。 */
static int i2_rehash(i2tab_t *t, uint32_t new_nbuckets) {
    if (new_nbuckets < t->nbuckets)
        return 0;
    i2ent_t **nh = (i2ent_t **)calloc(new_nbuckets, sizeof(i2ent_t *));
    if (nh == NULL)
        return 0;

    for (uint32_t b = 0; b < t->nbuckets; ++b) {
        i2ent_t *e = t->head[b];
        while (e != NULL) {
            i2ent_t *next = e->next; /* 先保存，挂接会覆盖 next */
            uint32_t nb = i2_bucket_index(new_nbuckets, e->hash);
            e->next = nh[nb];
            nh[nb] = e;
            e = next;
        }
    }
    free(t->head);
    t->head = nh;
    t->nbuckets = new_nbuckets;
    return 1;
}

int i2_reserve(i2tab_t *t, uint64_t expected) {
    if (t == NULL || t->head == NULL)
        return 0;
    while ((uint64_t)t->nbuckets < expected) {
        uint32_t nb = t->nbuckets;
        if (nb > UINT32_MAX / 2u)
            return 0;
        if (!i2_rehash(t, nb * 2u))
            return 0;
    }
    return 1;
}

void i2_free(i2tab_t *t) {
    if (t == NULL)
        return;
    if (t->head != NULL) {
        for (uint32_t b = 0; b < t->nbuckets; ++b) {
            i2ent_t *e = t->head[b];
            while (e != NULL) {
                i2ent_t *next = e->next;
                free(e);
                e = next;
            }
        }
        free(t->head);
    }
    t->head = NULL;
    t->nbuckets = 0;
    t->count = 0;
}

/* 在桶链中做精确键查找：哈希 + 长度 + 逐字节比较，三重一致才算命中。 */
static i2ent_t *i2_find_entry(const i2tab_t *t, uint64_t h,
                              const unsigned char *p, size_t len) {
    if (t->head == NULL || t->nbuckets == 0)
        return NULL;
    uint32_t b = i2_bucket_index(t->nbuckets, h);
    for (const i2ent_t *e = t->head[b]; e != NULL; e = e->next) {
        if (e->hash != h || e->len != len)
            continue;
        if (len == 0 || memcmp(e->name, p, len) == 0)
            return (i2ent_t *)e;
    }
    return NULL;
}

int i2_find_len(const i2tab_t *t, const void *name, size_t len, int64_t *ino) {
    if (t == NULL || ino == NULL)
        return 0;
    const unsigned char *p = name ? (const unsigned char *)name : (const unsigned char *)"";
    uint64_t h = i2_hash_bytes(p, len);
    i2ent_t *e = i2_find_entry(t, h, p, len);
    if (e == NULL)
        return 0;
    *ino = e->ino;
    return 1;
}

int i2_add_len(i2tab_t *t, const void *name, size_t len,
               int64_t ino, int64_t *existing) {
    if (t == NULL || t->head == NULL)
        return 0;
    const unsigned char *p = name ? (const unsigned char *)name : (const unsigned char *)"";

    uint64_t h = i2_hash_bytes(p, len);

    /* 幂等：同名同长度同字节已存在时，保留原节点号，不新增记录。 */
    i2ent_t *old = i2_find_entry(t, h, p, len);
    if (old != NULL) {
        if (existing != NULL)
            *existing = old->ino;
        return 1;
    }

    /* 负载到 1 就把桶数翻倍重哈希，保证平均链长有界。 */
    if ((uint64_t)t->count >= (uint64_t)t->nbuckets) {
        if (t->nbuckets > UINT32_MAX / 2u)
            return 0;
        if (!i2_rehash(t, t->nbuckets * 2u))
            return 0;
    }

    /* 柔性数组按实际名字长度分配，一个字节都不截断。 */
    i2ent_t *e = (i2ent_t *)malloc(sizeof(i2ent_t) + len);
    if (e == NULL)
        return 0;
    e->hash = h;
    e->ino = ino;
    e->len = len;
    if (len != 0)
        memcpy(e->name, p, len);

    uint32_t b = i2_bucket_index(t->nbuckets, h);
    e->next = t->head[b];
    t->head[b] = e;
    ++t->count;

    if (existing != NULL)
        *existing = ino;
    return 1;
}

int i2_add(i2tab_t *t, const char *name, int ino) {
    if (name == NULL)
        return 0;
    return i2_add_len(t, name, strlen(name), (int64_t)ino, NULL);
}

int i2_find(const i2tab_t *t, const char *name) {
    if (name == NULL)
        return -1;
    int64_t ino = 0;
    if (!i2_find_len(t, name, strlen(name), &ino))
        return -1;
    return (int)ino;
}

uint64_t i2_count(const i2tab_t *t) {
    return t ? t->count : 0;
}

size_t i2_bucket_count(const i2tab_t *t) {
    return t ? (size_t)t->nbuckets : 0;
}

size_t i2_max_chain(const i2tab_t *t) {
    if (t == NULL || t->head == NULL)
        return 0;
    size_t worst = 0;
    for (uint32_t b = 0; b < t->nbuckets; ++b) {
        size_t n = 0;
        for (const i2ent_t *e = t->head[b]; e != NULL; e = e->next)
            ++n;
        if (n > worst)
            worst = n;
    }
    return worst;
}
