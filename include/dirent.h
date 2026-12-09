#ifndef DIRENT_H
#define DIRENT_H
#include <stddef.h>
/* 目录项：名字与号，按名查。 */
#define DE 16
/* 名字最长 256 字符，外加一个结尾 '\0'。 */
#define NAME_MAX 256
#define NAME_SZ (NAME_MAX + 1)
typedef struct { char name[NAME_SZ]; int ino; int used; } dent_t;
typedef struct { dent_t e[DE]; } dtab_t;
void de_init(dtab_t *d);
int  de_add(dtab_t *d, const char *name, int ino);
int  de_lookup(const dtab_t *d, const char *name);
int  de_remove(dtab_t *d, const char *name);

#endif
