#include "linkcount.h"
void lk_init(link_t *l) { l->nlink = 1; l->alive = 1; }
void lk_inc(link_t *l) { l->nlink++; }
int lk_dec(link_t *l) {
    /* 减到零之后还能继续减成负数，节点反复被删 */
    l->nlink--;
    if (l->nlink <= 0) { l->alive = 0; return 1; }
    return 0;
}
int lk_alive(const link_t *l) { return l->alive; }
