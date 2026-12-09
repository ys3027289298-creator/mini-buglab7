#include "dirent.h"
#include <string.h>
void de_init(dtab_t *d) { memset(d, 0, sizeof(*d)); }
int de_add(dtab_t *d, const char *name, int ino) {
    for (int i = 0; i < DE; i++)
        if (!d->e[i].used) {
            /* 名字槽 32 字节，按固定宽度比较，允许占满 32 字节而不依赖终止符 */
            memset(d->e[i].name, 0, sizeof(d->e[i].name));
            strncpy(d->e[i].name, name, sizeof(d->e[i].name));
            d->e[i].ino = ino; d->e[i].used = 1;
            return 1;
        }
    return 0;
}
int de_lookup(const dtab_t *d, const char *name) {
    char key[32];
    memset(key, 0, sizeof(key));
    strncpy(key, name, sizeof(key));
    for (int i = 0; i < DE; i++)
        if (d->e[i].used && !memcmp(d->e[i].name, key, sizeof(key))) return d->e[i].ino;
    return -1;
}
