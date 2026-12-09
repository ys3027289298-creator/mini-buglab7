#include "dirent.h"
#include <string.h>
void de_init(dtab_t *d) { for (int i = 0; i < DE; i++) d->e[i].used = 0; }
int de_add(dtab_t *d, const char *name, int ino) {
    for (int i = 0; i < DE; i++)
        if (!d->e[i].used) {
            /* 名字拷三十字节不补结尾，三十二字节的名字没有终止符 */
            strncpy(d->e[i].name, name, 31);
            d->e[i].ino = ino; d->e[i].used = 1;
            return 1;
        }
    return 0;
}
int de_lookup(const dtab_t *d, const char *name) {
    for (int i = 0; i < DE; i++)
        if (d->e[i].used && !strcmp(d->e[i].name, name)) return d->e[i].ino;
    return -1;
}
