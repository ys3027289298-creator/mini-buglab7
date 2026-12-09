#include "rename.h"
#include <string.h>
void rn_init(rnlog_t *l) { l->n = 0; }
int rn_add(rnlog_t *l, const char *from, const char *to) {
    if (l->n >= RN) return 0;
    size_t flen = strlen(from), tlen = strlen(to);
    /* 先判长度再拷贝：超长名字拒绝并返回失败，由上层保留旧名字，
       绝不能写穿定长缓冲区把相邻改名记录踩坏。
       目标名是否与现存文件重名，由上层查当前目录判断，改名表只做只追加历史。 */
    if (flen == 0 || flen > NAME_MAX || tlen == 0 || tlen > NAME_MAX) return 0;
    memset(l->r[l->n].from, 0, sizeof(l->r[l->n].from));
    memset(l->r[l->n].to, 0, sizeof(l->r[l->n].to));
    memcpy(l->r[l->n].from, from, flen);
    memcpy(l->r[l->n].to, to, tlen);
    l->n++;
    return 1;
}
int rn_apply(rnlog_t *l) { return l->n; }
