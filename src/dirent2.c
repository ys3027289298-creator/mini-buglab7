#include "dirent2.h"
#include <stdlib.h>

/*
 * 表在堆上增长。调用方只要声明 dtab2_t 并 de2_init 即可，不需要先清零；
 * 为了在不读未初始化指针的前提下仍能避免泄漏，每张表登记到进程级链表，
 * 退出时统一释放。de2_free 或同一地址上的重复 de2_init 会先摘除旧表。
 */
#define DE2_LOAD_NUM 3
#define DE2_LOAD_DEN 4

typedef struct de2_reg {
    dtab2_t *owner;
    struct de2_impl *impl;
    struct de2_reg *next;
} de2_reg;

struct de2_impl {
    int *ino;      /* 按序号排列的节点号 */
    int n;         /* 已用条数 */
    int cap;       /* 容量，按需增长 */
};

static de2_reg *g_regs;
static int g_hooked;

static void de2_destroy(struct de2_impl *s) {
    if (!s) return;
    free(s->ino);
    free(s);
}

static void de2_cleanup(void) {
    de2_reg *r = g_regs;
    g_regs = NULL;
    while (r) {
        de2_reg *nx = r->next;
        de2_destroy(r->impl);
        free(r);
        r = nx;
    }
}

static void de2_detach(dtab2_t *d) {
    de2_reg **pp = &g_regs;
    while (*pp) {
        if ((*pp)->owner == d) {
            de2_reg *r = *pp;
            *pp = r->next;
            de2_destroy(r->impl);
            free(r);
            break;
        }
        pp = &(*pp)->next;
    }
    if (d) d->impl = NULL;
}

void de2_init(dtab2_t *d) {
    if (!d) return;
    de2_detach(d); /* 同一地址若重复初始化，先释放上一张表 */
    struct de2_impl *s = calloc(1, sizeof *s);
    if (!s) return;
    s->cap = DE2;
    s->ino = calloc((size_t)s->cap, sizeof *s->ino);
    if (!s->ino) { free(s); return; }
    if (!g_hooked) {
        if (atexit(de2_cleanup) != 0) { de2_destroy(s); return; }
        g_hooked = 1;
    }
    de2_reg *r = malloc(sizeof *r);
    if (!r) { de2_destroy(s); return; }
    r->owner = d;
    r->impl = s;
    r->next = g_regs;
    g_regs = r;
    d->impl = s;
}

void de2_free(dtab2_t *d) { de2_detach(d); }

int de2_add(dtab2_t *d, int ino) {
    if (!d || !d->impl) return 0;
    struct de2_impl *s = d->impl;
    if (s->n == s->cap) {
        if (s->cap > (int)(0x7fffffff / 2)) return 0;
        int ncap = s->cap * 2;
        int *ni = realloc(s->ino, (size_t)ncap * sizeof *ni);
        if (!ni) return 0;
        s->ino = ni;
        s->cap = ncap;
    }
    s->ino[s->n++] = ino;
    return 1;
}

int de2_at(const dtab2_t *d, int i, int *ino) {
    /* 有效序号是 [0, n)，第 n 项及以后都不存在 */
    if (!d || !d->impl || !ino || i < 0 || i >= d->impl->n) return 0;
    *ino = d->impl->ino[i];
    return 1;
}

int de2_count(const dtab2_t *d) { return (d && d->impl) ? d->impl->n : 0; }
