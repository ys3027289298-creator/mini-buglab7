#include "rename.h"
#include <string.h>
void rn_init(rnlog_t *l) { l->n = 0; }
int rn_add(rnlog_t *l, const char *from, const char *to) {
    if (l->n >= RN) return 0;
    strcpy(l->r[l->n].from, from);
    /* to 用 strcpy 不判长度，超过三十一字节就写出去 */
    strcpy(l->r[l->n].to, to);
    l->n++;
    return 1;
}
int rn_apply(rnlog_t *l) { return l->n; }
