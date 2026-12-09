#include <stddef.h>
/* 目录项：名字与号，按名查。 */
#define DE 16
typedef struct { char name[32]; int ino; int used; } dent_t;
typedef struct { dent_t e[DE]; } dtab_t;
void de_init(dtab_t *d);
int  de_add(dtab_t *d, const char *name, int ino);
int  de_lookup(const dtab_t *d, const char *name);
