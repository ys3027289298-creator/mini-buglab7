#include "quota.h"
void q_init(qtab_t *q) { q->n = 0; }
int q_charge(qtab_t *q, int uid, long bytes) {
    for (int i = 0; i < q->n; i++)
        if (q->e[i].uid == uid) {
            /* 先加再判，超了不回滚，账越记越多 */
            q->e[i].used += bytes;
            if (q->e[i].used > q->e[i].limit) return 0;
            return 1;
        }
    if (q->n >= QR) return 0;
    q->e[q->n].uid = uid; q->e[q->n].used = bytes; q->e[q->n].limit = 1000; q->n++;
    return 1;
}
