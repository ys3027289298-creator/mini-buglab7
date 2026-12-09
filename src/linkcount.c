#include "linkcount.h"
#include <limits.h>

void lk_init(link_t *l) { l->nlink = 1; l->alive = 1; }

int lk_inc(link_t *l) {
    /* 已回收的节点再加链接等于复活一个块可能已被复用的文件 */
    if (!l->alive || l->nlink <= 0) return 0;
    if (l->nlink == INT_MAX) return 0;
    l->nlink++;
    return 1;
}

int lk_dec(link_t *l) {
    /* 已归零或已回收的节点不再递减，链接数任何时刻都不小于零 */
    if (!l->alive || l->nlink <= 0) return 0;
    l->nlink--;
    /* 只有从 1 减到 0 这一次算回收，之后 alive 已清，不会再返回 1 */
    if (l->nlink == 0) {
        l->alive = 0;
        return 1;
    }
    return 0;
}

int lk_alive(const link_t *l) { return l->alive; }

int lk_count(const link_t *l) { return l->nlink; }
