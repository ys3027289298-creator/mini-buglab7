#include "journal.h"
void jrn_init(jrn_t *j) { j->n = 0; j->committed = 0; }
int jrn_begin(jrn_t *j, int key, int val) {
    if (!j || j->n >= JR) return 0;
    j->r[j->n].kind = 1; j->r[j->n].key = key; j->r[j->n].val = val;
    j->n++;
    return 1;
}
int jrn_commit(jrn_t *j) {
    /* 提交时记下已记录条数，回放只应用到提交点之前的记录 */
    if (!j) return 0;
    j->committed = j->n;
    return 1;
}
int jrn_replay(jrn_t *j) {
    int limit = j->committed;
    int applied = 0;
    for (int i = 0; i < limit && i < j->n; i++) if (j->r[i].kind == 1) applied++;
    return applied;
}
