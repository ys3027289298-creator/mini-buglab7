#include "quota.h"
void q_init(qtab_t *q) { q->n = 0; }
int q_charge(qtab_t *q, int uid, long bytes) {
    if (!q || bytes <= 0) return 0;
    for (int i = 0; i < q->n; i++)
        if (q->e[i].uid == uid) {
            /* 先判再加：加上去会超限就拒绝，账不涨 */
            if (bytes > q->e[i].limit - q->e[i].used) return 0;
            q->e[i].used += bytes;
            return 1;
        }
    if (q->n >= QR) return 0;
    if (bytes > 1000) return 0; /* 新用户的默认额度也先判 */
    q->e[q->n].uid = uid; q->e[q->n].used = bytes; q->e[q->n].limit = 1000; q->n++;
    return 1;
}
