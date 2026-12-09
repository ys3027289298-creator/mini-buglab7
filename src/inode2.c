#include "inode2.h"
#include <stdlib.h>
#include <string.h>

typedef struct { char name[I2_NAME_MAX + 1]; int ino; int next; } i2ent_t;

struct i2_impl {
    i2ent_t *e;      /* 条目按加入顺序排列 */
    int *head;       /* 哈希桶头，-1 表示空 */
    int n;           /* 条目数 */
    int cap;         /* 条目容量 */
    int nb;          /* 桶数，保持为 2 的幂 */
};

typedef struct i2_reg {
    i2tab_t *owner;
    struct i2_impl *impl;
    struct i2_reg *next;
} i2_reg;

static i2_reg *g_regs;
static int g_hooked;

/* 有界求长：超过上限返回 limit + 1，调用方据此拒绝。 */
static size_t i2_strlen(const char *s, size_t limit) {
    size_t n = 0;
    while (n <= limit && s[n]) n++;
    return n;
}

static unsigned long i2_hash(const char *s, size_t len) {
    unsigned long h = 1469598103934665603UL; /* FNV-1a */
    for (size_t i = 0; i < len; i++) {
        h ^= (unsigned char)s[i];
        h *= 1099511628211UL;
    }
    return h;
}

static void i2_destroy(struct i2_impl *s) {
    if (!s) return;
    free(s->e);
    free(s->head);
    free(s);
}

static void i2_cleanup(void) {
    i2_reg *r = g_regs;
    g_regs = NULL;
    while (r) {
        i2_reg *nx = r->next;
        i2_destroy(r->impl);
        free(r);
        r = nx;
    }
}

static void i2_detach(i2tab_t *t) {
    i2_reg **pp = &g_regs;
    while (*pp) {
        if ((*pp)->owner == t) {
            i2_reg *r = *pp;
            *pp = r->next;
            i2_destroy(r->impl);
            free(r);
            break;
        }
        pp = &(*pp)->next;
    }
    if (t) t->impl = NULL;
}

static int i2_rebucket(struct i2_impl *s, int nb) {
    int *h = malloc((size_t)nb * sizeof *h);
    if (!h) return 0;
    for (int i = 0; i < nb; i++) h[i] = -1;
    for (int i = 0; i < s->n; i++) {
        size_t len = strlen(s->e[i].name);
        unsigned b = (unsigned)(i2_hash(s->e[i].name, len) & (unsigned long)(nb - 1));
        s->e[i].next = h[b];
        h[b] = i;
    }
    free(s->head);
    s->head = h;
    s->nb = nb;
    return 1;
}

static int i2_grow(struct i2_impl *s, int need) {
    if (need <= s->cap) return 1;
    int ncap = s->cap;
    while (ncap < need) {
        if (ncap > (int)(0x7fffffff / 2)) return 0;
        ncap *= 2;
    }
    i2ent_t *ne = malloc((size_t)ncap * sizeof *ne);
    if (!ne) return 0;
    memcpy(ne, s->e, (size_t)s->n * sizeof *ne);
    free(s->e);
    s->e = ne;
    s->cap = ncap;
    return 1;
}

void i2_init(i2tab_t *t) {
    if (!t) return;
    i2_detach(t); /* 同一地址若重复初始化，先释放上一张表 */
    struct i2_impl *s = calloc(1, sizeof *s);
    if (!s) return;
    s->cap = 64;
    s->nb = I2B;
    s->e = calloc((size_t)s->cap, sizeof *s->e);
    s->head = malloc((size_t)s->nb * sizeof *s->head);
    if (!s->e || !s->head) { i2_destroy(s); return; }
    for (int i = 0; i < s->nb; i++) s->head[i] = -1;
    if (!g_hooked) {
        if (atexit(i2_cleanup) != 0) { i2_destroy(s); return; }
        g_hooked = 1;
    }
    i2_reg *r = malloc(sizeof *r);
    if (!r) { i2_destroy(s); return; }
    r->owner = t;
    r->impl = s;
    r->next = g_regs;
    g_regs = r;
    t->impl = s;
}

void i2_free(i2tab_t *t) { i2_detach(t); }

int i2_add(i2tab_t *t, const char *name, int ino) {
    if (!t || !t->impl || !name) return 0;
    struct i2_impl *s = t->impl;
    size_t len = i2_strlen(name, I2_NAME_MAX);
    if (len > I2_NAME_MAX) return 0; /* 超长名字拒绝，不截断 */
    if (!i2_grow(s, s->n + 1)) return 0;
    if ((s->n + 1) * 4 > s->nb * 3) {
        if (!i2_rebucket(s, s->nb * 2)) return 0;
    }
    int id = s->n;
    memcpy(s->e[id].name, name, len + 1);
    s->e[id].ino = ino;
    unsigned b = (unsigned)(i2_hash(name, len) & (unsigned long)(s->nb - 1));
    s->e[id].next = s->head[b];
    s->head[b] = id;
    s->n++;
    return 1;
}

int i2_find(const i2tab_t *t, const char *name) {
    if (!t || !t->impl || !name) return -1;
    struct i2_impl *s = t->impl;
    size_t len = i2_strlen(name, I2_NAME_MAX);
    if (len > I2_NAME_MAX) return -1;
    unsigned b = (unsigned)(i2_hash(name, len) & (unsigned long)(s->nb - 1));
    for (int i = s->head[b]; i >= 0; i = s->e[i].next)
        if (!strcmp(s->e[i].name, name)) return s->e[i].ino;
    return -1;
}

int i2_count(const i2tab_t *t) { return (t && t->impl) ? t->impl->n : 0; }
