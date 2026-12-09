#include "linkcount.h"
void lk_init(link_t *l) { l->nlink = 1; l->alive = 1; }
void lk_inc(link_t *l) { if (l && l->alive) l->nlink++; }
int lk_dec(link_t *l) {
    /* 已经归零的节点不再减，避免计数变负、节点被反复删 */
    if (!l || !l->alive || l->nlink <= 0) return 0;
    l->nlink--;
    if (l->nlink == 0) { l->alive = 0; return 1; }
    return 0;
}
int lk_alive(const link_t *l) { return l ? l->alive : 0; }
