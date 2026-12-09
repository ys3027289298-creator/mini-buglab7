#include "rename.h"
#include <stdlib.h>
#include <string.h>

typedef struct { char from[RN_NAME_MAX + 1]; char to[RN_NAME_MAX + 1]; } rn_pair;

struct rnl_impl {
    rn_pair *r;
    int n;
    int cap;
};

typedef struct rn_reg {
    rnlog_t *owner;
    struct rnl_impl *impl;
    struct rn_reg *next;
} rn_reg;

static rn_reg *g_regs;
static int g_hooked;

/* 有界求长：超过上限返回 limit + 1，调用方据此拒绝。 */
static size_t rn_strlen(const char *s, size_t limit) {
    size_t n = 0;
    while (n <= limit && s[n]) n++;
    return n;
}

static void rn_destroy(struct rnl_impl *s) {
    if (!s) return;
    free(s->r);
    free(s);
}

static void rn_cleanup(void) {
    rn_reg *r = g_regs;
    g_regs = NULL;
    while (r) {
        rn_reg *nx = r->next;
        rn_destroy(r->impl);
        free(r);
        r = nx;
    }
}

static void rn_detach(rnlog_t *l) {
    rn_reg **pp = &g_regs;
    while (*pp) {
        if ((*pp)->owner == l) {
            rn_reg *r = *pp;
            *pp = r->next;
            rn_destroy(r->impl);
            free(r);
            break;
        }
        pp = &(*pp)->next;
    }
    if (l) l->impl = NULL;
}

void rn_init(rnlog_t *l) {
    if (!l) return;
    rn_detach(l); /* 同一地址若重复初始化，先释放上一张表 */
    struct rnl_impl *s = calloc(1, sizeof *s);
    if (!s) return;
    s->cap = RN;
    s->r = calloc((size_t)s->cap, sizeof *s->r);
    if (!s->r) { free(s); return; }
    if (!g_hooked) {
        if (atexit(rn_cleanup) != 0) { rn_destroy(s); return; }
        g_hooked = 1;
    }
    rn_reg *r = malloc(sizeof *r);
    if (!r) { rn_destroy(s); return; }
    r->owner = l;
    r->impl = s;
    r->next = g_regs;
    g_regs = r;
    l->impl = s;
}

void rn_free(rnlog_t *l) { rn_detach(l); }

int rn_add(rnlog_t *l, const char *from, const char *to) {
    if (!l || !l->impl || !from || !to) return 0;
    size_t fl = rn_strlen(from, RN_NAME_MAX);
    size_t tl = rn_strlen(to, RN_NAME_MAX);
    /* 超过 64 字符的名字拒绝，绝不截断或越界写 */
    if (fl > RN_NAME_MAX || tl > RN_NAME_MAX) return 0;
    struct rnl_impl *s = l->impl;
    if (s->n == s->cap) {
        if (s->cap > (int)(0x7fffffff / 2)) return 0;
        int ncap = s->cap * 2;
        rn_pair *nr = realloc(s->r, (size_t)ncap * sizeof *nr);
        if (!nr) return 0;
        s->r = nr;
        s->cap = ncap;
    }
    memcpy(s->r[s->n].from, from, fl + 1);
    memcpy(s->r[s->n].to, to, tl + 1);
    s->n++;
    return 1;
}

int rn_apply(rnlog_t *l) { return (l && l->impl) ? l->impl->n : 0; }

int rn_count(const rnlog_t *l) { return (l && l->impl) ? l->impl->n : 0; }

const char *rn_from(const rnlog_t *l, int i) {
    if (!l || !l->impl || i < 0 || i >= l->impl->n) return NULL;
    return l->impl->r[i].from;
}

const char *rn_to(const rnlog_t *l, int i) {
    if (!l || !l->impl || i < 0 || i >= l->impl->n) return NULL;
    return l->impl->r[i].to;
}

const char *rn_resolve(const rnlog_t *l, const char *from) {
    if (!l || !l->impl || !from) return NULL;
    /* 后写覆盖先写：同名多次改名以最后一条为准 */
    for (int i = l->impl->n - 1; i >= 0; i--)
        if (!strcmp(l->impl->r[i].from, from)) return l->impl->r[i].to;
    return NULL;
}
