#include "journal.h"
void jrn_init(jrn_t *j) {
    j->n = 0; j->committed = 0;
    j->commit_at = -1; /* 尚未提交任何事务 */
}
int jrn_begin(jrn_t *j, int key, int val) {
    if (j->n >= JR) return 0;
    j->r[j->n].kind = 1; j->r[j->n].key = key; j->r[j->n].val = val;
    j->n++;
    return 1;
}
int jrn_commit(jrn_t *j) {
    /* 提交记录要带上边界：只有 [0, commit_at] 的记录属于已提交事务，
       之后追加但没提交的记录，回放时必须跳过。 */
    j->commit_at = j->n - 1;
    j->committed = 1;
    return 1;
}
int jrn_replay(jrn_t *j) {
    if (!j->committed) return 0;
    int applied = 0;
    int limit = j->commit_at + 1;
    if (limit > j->n) limit = j->n;
    for (int i = 0; i < limit; i++) if (j->r[i].kind == 1) applied++;
    return applied;
}
