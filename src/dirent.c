#include "dirent.h"
#include <string.h>
void de_init(dtab_t *d) { for (int i = 0; i < DE; i++) d->e[i].used = 0; }
int de_add(dtab_t *d, const char *name, int ino) {
    /* 名字长度先判后拷：超长与重名一律拒绝，绝不截断。
       截断会造出重名目录项，破坏“改名后旧名消失”的原子性。 */
    size_t len = strlen(name);
    if (len == 0 || len > NAME_MAX) return 0;
    if (de_lookup(d, name) >= 0) return 0;
    for (int i = 0; i < DE; i++)
        if (!d->e[i].used) {
            memset(d->e[i].name, 0, sizeof(d->e[i].name));
            memcpy(d->e[i].name, name, len); /* 自带结尾 '\0' */
            d->e[i].ino = ino; d->e[i].used = 1;
            return 1;
        }
    return 0;
}
int de_lookup(const dtab_t *d, const char *name) {
    /* 所有名字都保证以 '\0' 结尾，strcmp 不会读越界。 */
    for (int i = 0; i < DE; i++)
        if (d->e[i].used && !strcmp(d->e[i].name, name)) return d->e[i].ino;
    return -1;
}
int de_remove(dtab_t *d, const char *name) {
    for (int i = 0; i < DE; i++)
        if (d->e[i].used && !strcmp(d->e[i].name, name)) {
            d->e[i].used = 0;
            d->e[i].name[0] = '\0';
            return 1;
        }
    return 0;
}
