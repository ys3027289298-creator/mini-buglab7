#include "inode2.h"
#include "dirent.h"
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
    if (len == 0 || len > NAME_MAX) return 0;
    if (t->used >= I2N) return 0;
    if (i2_find(t, name) >= 0) return 0;
    int id = t->used++;
    memset(t->e[id].name, 0, sizeof(t->e[id].name));
    memcpy(t->e[id].name, name, len); /* 保证终止符，长名字可完整查回 */
    t->e[id].ino = ino;
    /* 取模而不是按位与：桶数将来不是 2 的幂时按位与会算错桶。 */
    unsigned b = h2(name) % I2B;
    t->e[id].next = t->head[b];
    t->head[b] = id;
    return 1;
}
int i2_find(const i2tab_t *t, const char *name) {
    unsigned b = h2(name) % I2B;
    for (int i = t->head[b]; i >= 0; i = t->e[i].next)
        if (!strcmp(t->e[i].name, name)) return t->e[i].ino;
    return -1;
}
int i2_remove(i2tab_t *t, const char *name) {
    unsigned b = h2(name) % I2B;
    int prev = -1;
    for (int i = t->head[b]; i >= 0; prev = i, i = t->e[i].next) {
        if (strcmp(t->e[i].name, name)) continue;
        if (prev < 0) t->head[b] = t->e[i].next;
        else          t->e[prev].next = t->e[i].next;
        t->e[i].name[0] = '\0';
        t->e[i].ino = -1;
        t->e[i].next = -1;
        t->used--;
        return 1;
    }
    return 0;
}
