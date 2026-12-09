#include "dirent.h"
#include <stdlib.h>
#include <string.h>

/* 名字上限 64 个字符，另有终止符；所有拷贝都按长度做，杜绝截断与溢出。 */
#define DE_INIT_BUCKETS 16
#define DE_LOAD_NUM 3
#define DE_LOAD_DEN 4

/*
 * 条目元数据与名字分开存：元数据（号与名字偏移）紧凑排列，列目录时顺序
 * 读过去，命中一条只需解引用一次；名字集中放在连续字符池里，按加入顺序
 * 追加，因此顺序遍历时名字的访问也基本是线性的。条目元数据 8 字节，一页
 * 装十条，十万条只有约 0.8MB，扫描时页命中率高。
 */
typedef struct { unsigned noff; int ino; } de_ent;

struct de_impl {
    de_ent *e;       /* 每条的号与名字偏移 */
    int *chain;      /* 哈希桶内链表，下标与条目相同 */
    int *head;       /* 哈希桶头，-1 表示空 */
    char *arena;     /* 名字池，名字按 NUL 结尾依次追加 */
    unsigned alen;   /* 名字池已用字节数 */
    unsigned acap;   /* 名字池容量 */
    int n;           /* 条目数 */
    int cap;         /* 条目容量 */
    int nb;          /* 桶数，保持为 2 的幂 */
};

/*
 * 表在堆上增长，调用方按原有接口使用即可。为了让只调用 de_init 而不调用
 * de_free 的调用方（包括进程退出时仍存活的静态表）不泄漏内存，把每张表
 * 登记到进程级链表，退出时统一释放。登记项只保存堆指针，退出清理不触碰
 * 调用方的 dtab_t，因此栈上的表也不受影响。
 */
typedef struct de_reg {
    dtab_t *owner;
    struct de_impl *impl;
    struct de_reg *next;
} de_reg;

static de_reg *de_regs;
static int de_reg_hooked;

static void de_impl_destroy(struct de_impl *s) {
    if (!s) return;
    free(s->e);
    free(s->chain);
    free(s->head);
    free(s->arena);
    free(s);
}

static void de_exit_cleanup(void) {
    de_reg *r = de_regs;
    de_regs = NULL;
    while (r) {
        de_reg *nx = r->next;
        de_impl_destroy(r->impl);
        free(r);
        r = nx;
    }
}

/* 按所有者释放一张表；用于 de_free 与同一地址上的重复 de_init。 */
static void de_detach(dtab_t *d) {
    de_reg **pp = &de_regs;
    while (*pp) {
        if ((*pp)->owner == d) {
            de_reg *r = *pp;
            *pp = r->next;
            de_impl_destroy(r->impl);
            free(r);
            break;
        }
        pp = &(*pp)->next;
    }
    if (d) d->impl = NULL;
}

/* 有界求长：超过上限时返回 limit + 1，调用方据此拒绝。 */
static size_t de_strlen(const char *s, size_t limit) {
    size_t n = 0;
    while (n <= limit && s[n]) n++;
    return n;
}

static unsigned long de_hash(const char *s, size_t len) {
    unsigned long h = 1469598103934665603UL; /* FNV-1a */
    for (size_t i = 0; i < len; i++) {
        h ^= (unsigned char)s[i];
        h *= 1099511628211UL;
    }
    return h;
}

static const char *de_str(const struct de_impl *s, int i) {
    return s->arena + s->e[i].noff;
}

static struct de_impl *de_impl_new(void) {
    struct de_impl *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->cap = DE;
    s->nb = DE_INIT_BUCKETS;
    s->acap = 256;
    s->e = malloc((size_t)s->cap * sizeof *s->e);
    s->chain = malloc((size_t)s->cap * sizeof *s->chain);
    s->head = malloc((size_t)s->nb * sizeof *s->head);
    s->arena = malloc(s->acap);
    if (!s->e || !s->chain || !s->head || !s->arena) {
        de_impl_destroy(s);
        return NULL;
    }
    for (int i = 0; i < s->nb; i++) s->head[i] = -1;
    return s;
}

/* 重建桶链。桶数翻倍时调用，条目顺序不变。 */
static int de_rebucket(struct de_impl *s, int newnb) {
    int *h = malloc((size_t)newnb * sizeof *h);
    if (!h) return 0;
    for (int i = 0; i < newnb; i++) h[i] = -1;
    for (int i = 0; i < s->n; i++) {
        const char *nm = de_str(s, i);
        unsigned b = (unsigned)(de_hash(nm, strlen(nm)) &
                                (unsigned long)(newnb - 1));
        s->chain[i] = h[b];
        h[b] = i;
    }
    free(s->head);
    s->head = h;
    s->nb = newnb;
    return 1;
}

static int de_grow_entries(struct de_impl *s, int need) {
    if (need <= s->cap) return 1;
    int ncap = s->cap;
    while (ncap < need) {
        if (ncap > (int)(0x7fffffff / 2)) return 0;
        ncap *= 2;
    }
    de_ent *ne = realloc(s->e, (size_t)ncap * sizeof *ne);
    if (!ne) return 0;
    s->e = ne;
    int *nc = realloc(s->chain, (size_t)ncap * sizeof *nc);
    if (!nc) return 0;
    s->chain = nc;
    s->cap = ncap;
    return 1;
}

/* 名字入池，返回偏移；失败返回 (unsigned)-1。 */
static unsigned de_arena_put(struct de_impl *s, const char *name, size_t len) {
    if (s->alen + len + 1 > s->acap) {
        unsigned ncap = s->acap;
        while ((size_t)ncap < (size_t)s->alen + len + 1) {
            if (ncap > 0x7fffffffu) return (unsigned)-1;
            ncap *= 2;
        }
        char *na = realloc(s->arena, ncap);
        if (!na) return (unsigned)-1;
        s->arena = na;
        s->acap = ncap;
    }
    unsigned off = s->alen;
    memcpy(s->arena + off, name, len + 1);
    s->alen += (unsigned)(len + 1);
    return off;
}

void de_init(dtab_t *d) {
    if (!d) return;
    de_detach(d); /* 同一地址若重复初始化，先释放上一张表 */
    struct de_impl *s = de_impl_new();
    if (!s) return;
    if (!de_reg_hooked) {
        if (atexit(de_exit_cleanup) != 0) {
            de_impl_destroy(s);
            return;
        }
        de_reg_hooked = 1;
    }
    de_reg *r = malloc(sizeof *r);
    if (!r) {
        de_impl_destroy(s);
        return;
    }
    r->owner = d;
    r->impl = s;
    r->next = de_regs;
    de_regs = r;
    d->impl = s;
}

void de_free(dtab_t *d) { de_detach(d); }

int de_add(dtab_t *d, const char *name, int ino) {
    if (!d || !d->impl || !name) return 0;
    struct de_impl *s = d->impl;
    size_t len = de_strlen(name, DE_NAME_MAX);
    if (len > DE_NAME_MAX) return 0; /* 名字超出 64 字符，拒绝而不是截断 */
    if (!de_grow_entries(s, s->n + 1)) return 0;
    if ((s->n + 1) * DE_LOAD_DEN > s->nb * DE_LOAD_NUM) {
        if (!de_rebucket(s, s->nb * 2)) return 0;
    }
    unsigned off = de_arena_put(s, name, len);
    if (off == (unsigned)-1) return 0;
    int id = s->n;
    s->e[id].ino = ino;
    s->e[id].noff = off;
    unsigned b = (unsigned)(de_hash(name, len) & (unsigned long)(s->nb - 1));
    s->chain[id] = s->head[b];
    s->head[b] = id;
    s->n++;
    return 1;
}

int de_lookup(const dtab_t *d, const char *name) {
    if (!d || !d->impl || !name) return -1;
    struct de_impl *s = d->impl;
    size_t len = de_strlen(name, DE_NAME_MAX);
    if (len > DE_NAME_MAX) return -1;
    unsigned b = (unsigned)(de_hash(name, len) & (unsigned long)(s->nb - 1));
    for (int i = s->head[b]; i >= 0; i = s->chain[i])
        if (!strcmp(de_str(s, i), name)) return s->e[i].ino;
    return -1;
}

/* 找到条目在链上的位置，供改名时从旧桶摘除。 */
static int de_find_slot(const struct de_impl *s, const char *name, size_t len,
                        unsigned *bucket, int *slot) {
    unsigned b = (unsigned)(de_hash(name, len) & (unsigned long)(s->nb - 1));
    int prev = -1;
    for (int i = s->head[b]; i >= 0; i = s->chain[i]) {
        if (!strcmp(de_str(s, i), name)) {
            *bucket = b;
            *slot = prev; /* 前驱下标，-1 表示链头 */
            return i;
        }
        prev = i;
    }
    return -1;
}

int de_rename(dtab_t *d, const char *from, const char *to) {
    if (!d || !d->impl || !from || !to) return 0;
    struct de_impl *s = d->impl;
    size_t fl = de_strlen(from, DE_NAME_MAX);
    size_t tl = de_strlen(to, DE_NAME_MAX);
    if (fl > DE_NAME_MAX || tl > DE_NAME_MAX) return 0; /* 超长拒绝，不截断 */
    if (fl == tl && !strcmp(from, to)) return 1;        /* 原名改原名，无操作 */
    /* 目标名已存在则拒绝，避免两项同名；新名查不到旧名才允许 */
    if (de_lookup(d, to) >= 0) return 0;
    unsigned b = 0;
    int prev = -1;
    int id = de_find_slot(s, from, fl, &b, &prev);
    if (id < 0) return 0;
    /* 新名先入池：池扩容失败时条目仍在旧桶里，改名整体不生效 */
    unsigned off = de_arena_put(s, to, tl);
    if (off == (unsigned)-1) return 0;
    /* 从旧桶摘除，改指向，再插入新桶；位置与节点号不变 */
    if (prev < 0) s->head[b] = s->chain[id];
    else s->chain[prev] = s->chain[id];
    s->e[id].noff = off;
    unsigned nb = (unsigned)(de_hash(to, tl) & (unsigned long)(s->nb - 1));
    s->chain[id] = s->head[nb];
    s->head[nb] = id;
    return 1;
}

int de_count(const dtab_t *d) {
    return (d && d->impl) ? d->impl->n : 0;
}

const char *de_name(const dtab_t *d, int i) {
    if (!d || !d->impl || i < 0 || i >= d->impl->n) return NULL;
    return de_str(d->impl, i);
}

int de_ino(const dtab_t *d, int i) {
    if (!d || !d->impl || i < 0 || i >= d->impl->n) return -1;
    return d->impl->e[i].ino;
}

de_view_t de_get(const dtab_t *d, int i) {
    de_view_t v = { NULL, -1 };
    if (!d || !d->impl || i < 0 || i >= d->impl->n) return v;
    v.name = de_str(d->impl, i);
    v.ino = d->impl->e[i].ino;
    return v;
}
