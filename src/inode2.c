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
    size_t len = strlen(name);
    /* 超出字段容量（24）的名字必须拒绝，不能截断后冒充别的条目 */
    if (len > I2_NAMEMAX) return 0;
    if (t->used >= 64) return 0;
    int id = t->used++;
    memcpy(t->e[id].name, name, len);
    t->e[id].name[len] = 0; /* 强制补终止符，strcmp 不会读到相邻条目 */
    t->e[id].ino = ino;
    /* 桶数为 I2B，取模用 % I2B，不依赖桶数是 2 的幂 */
    unsigned b = h2(name) % I2B;
    t->e[id].next = t->head[b];
    t->head[b] = id;
    return 1;
}
int i2_find(const i2tab_t *t, const char *name) {
    if (strlen(name) > I2_NAMEMAX) return -1;
    unsigned b = h2(name) % I2B;
    for (int i = t->head[b]; i >= 0; i = t->e[i].next)
        if (!strcmp(t->e[i].name, name)) return t->e[i].ino;
    return -1;
}
