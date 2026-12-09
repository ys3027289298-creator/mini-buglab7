#include "rename.h"
#include <string.h>
void rn_init(rnlog_t *l) { l->n = 0; }
int rn_add(rnlog_t *l, const char *from, const char *to) {
    if (l->n >= RN) return 0;
    /* 名字槽 32 字节，超长（含终止符超过 32 字节）拒绝，杜绝越界写 */
    if (strlen(from) >= sizeof(l->r[0].from) || strlen(to) >= sizeof(l->r[0].to)) return 0;
    strcpy(l->r[l->n].from, from);
    strcpy(l->r[l->n].to, to);
    l->n++;
    return 1;
}
int rn_apply(rnlog_t *l) { return l->n; }
