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
static unsigned bucket(const char *s) {
    /* 取模对任意桶数都成立，不依赖桶数为 2 的幂 */
    return h2(s) % I2B;
}
int i2_add(i2tab_t *t, const char *name, int ino) {
    if (t->used >= 64) return 0;
    int id = t->used++;
    memset(t->e[id].name, 0, sizeof(t->e[id].name));
    /* 名字槽 24 字节，占满时无终止符，按固定宽度存取与比较 */
    strncpy(t->e[id].name, name, sizeof(t->e[id].name));
    t->e[id].ino = ino;
    unsigned b = bucket(name);
    t->e[id].next = t->head[b];
    t->head[b] = id;
    return 1;
}
int i2_find(const i2tab_t *t, const char *name) {
    char key[24];
    memset(key, 0, sizeof(key));
    strncpy(key, name, sizeof(key));
    unsigned b = bucket(name);
    for (int i = t->head[b]; i >= 0; i = t->e[i].next)
        if (!memcmp(t->e[i].name, key, sizeof(key))) return t->e[i].ino;
    return -1;
}
