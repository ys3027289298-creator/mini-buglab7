#include "dirent2.h"
#include <stdlib.h>
void de2_init(dtab2_t *d) { d->ino = NULL; d->n = 0; d->cap = 0; }
void de2_free(dtab2_t *d) { free(d->ino); d->ino = NULL; d->n = d->cap = 0; }
int de2_add(dtab2_t *d, int ino) {
    if (d->n >= d->cap) {
        int ncap = d->cap ? d->cap * 2 : DE2;
        int *nino = (int *)realloc(d->ino, (size_t)ncap * sizeof(int));
        if (!nino) return 0;
        d->ino = nino; d->cap = ncap;
    }
    d->ino[d->n++] = ino;
    return 1;
}
int de2_at(const dtab2_t *d, int i, int *ino) {
    /* 0 基：合法下标 [0, n-1]，越界（含空目录）返回失败 */
    if (i < 0 || i >= d->n) return 0;
    *ino = d->ino[i];
    return 1;
}
int de2_nth(const dtab2_t *d, int n, int *ino) {
    /* 1 基：合法序号 [1, n]，越界（含空目录）返回失败 */
    if (n < 1 || n > d->n) return 0;
    *ino = d->ino[n - 1];
    return 1;
}
