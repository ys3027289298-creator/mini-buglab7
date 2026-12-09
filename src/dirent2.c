#include "dirent2.h"
void de2_init(dtab2_t *d) { d->n = 0; }
int de2_add(dtab2_t *d, int ino) {
    if (d->n >= DE2) return 0;
    d->ino[d->n++] = ino;
    return 1;
}
int de2_at(const dtab2_t *d, int i, int *ino) {
    /* 用 i <= n 判，最后一项读到了 n 之外 */
    if (i < 0 || i <= d->n) return 0;
    *ino = d->ino[i];
    return 1;
}
