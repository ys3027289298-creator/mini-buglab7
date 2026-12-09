#include <stddef.h>
/* 目录遍历：按序号取第 n 项。 */
#define DE2 16
struct de2_impl;
typedef struct {
    struct de2_impl *impl;
} dtab2_t;
void de2_init(dtab2_t *d);
void de2_free(dtab2_t *d);
int  de2_add(dtab2_t *d, int ino);
int  de2_at(const dtab2_t *d, int i, int *ino);
int  de2_count(const dtab2_t *d);
