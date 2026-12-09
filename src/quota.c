#include "quota.h"
void q_init(qtab_t *q) { q->n = 0; }
int q_charge(qtab_t *q, int uid, long bytes) {
    for (int i = 0; i < q->n; i++)
        if (q->e[i].uid == uid) {
            /* 先判再扣：超额直接拒绝，账目保持不变 */
            if (bytes < 0 || q->e[i].used + bytes > q->e[i].limit) return 0;
            q->e[i].used += bytes;
            return 1;
        }
    if (q->n >= QR) return 0;
    if (bytes < 0 || bytes > 1000) return 0;
    q->e[q->n].uid = uid; q->e[q->n].used = bytes; q->e[q->n].limit = 1000; q->n++;
    return 1;
}
