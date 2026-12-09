#include "quota.h"
void q_init(qtab_t *q) { q->n = 0; }
int q_charge(qtab_t *q, int uid, long bytes) {
    for (int i = 0; i < q->n; i++)
        if (q->e[i].uid == uid) {
            /* 先判后加：超额直接拒绝，账目保持原值不被污染。 */
            if (q->e[i].used + bytes > q->e[i].limit) return 0;
            q->e[i].used += bytes;
            return 1;
        }
    if (q->n >= QR) return 0;
    q->e[q->n].uid = uid; q->e[q->n].used = 0; q->e[q->n].limit = 1000; q->n++;
    if (bytes > q->e[q->n - 1].limit) return 0;
    q->e[q->n - 1].used = bytes;
    return 1;
}
