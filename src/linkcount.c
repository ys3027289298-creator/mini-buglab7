#include "linkcount.h"
void lk_init(link_t *l) { l->nlink = 1; l->alive = 1; }
void lk_inc(link_t *l) { if (l->alive) l->nlink++; }
int lk_dec(link_t *l) {
    /* 已删除的节点不能再减，链接数也不允许跌破零，防止重复删除。 */
    if (!l->alive || l->nlink <= 0) return 0;
    l->nlink--;
    if (l->nlink == 0) { l->alive = 0; return 1; }
    return 0;
}
int lk_alive(const link_t *l) { return l->alive; }
