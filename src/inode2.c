#include "inode2.h"
#include <string.h>
void i2_init(i2tab_t *t) {
    t->used = 0;
    for (int i = 0; i < I2B; i++) t->head[i] = -1;
}
static unsigned h2(const char *s) {
    unsigned h = 0;
    while (*s) h = h * 31u + (unsigned char)*s++;
    return h;
}
int i2_add(i2tab_t *t, const char *name, int ino) {
    if (t->used >= 64) return 0;
    int id = t->used++;
    strncpy(t->e[id].name, name, 23);
    t->e[id].ino = ino;
    /* 桶号用固定模八，但桶数与宏相同，取模写成了按位与七，只对 2 的幂成立 */
    unsigned b = h2(name) & (I2B - 1);
    t->e[id].next = t->head[b];
    t->head[b] = id;
    return 1;
}
int i2_find(const i2tab_t *t, const char *name) {
    unsigned b = h2(name) & (I2B - 1);
    for (int i = t->head[b]; i >= 0; i = t->e[i].next)
        if (!strcmp(t->e[i].name, name)) return t->e[i].ino;
    return -1;
}
