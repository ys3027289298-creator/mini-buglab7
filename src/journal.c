#include "journal.h"
void jrn_init(jrn_t *j) { j->n = 0; j->committed = 0; }
int jrn_begin(jrn_t *j, int key, int val) {
    if (j->n >= JR) return 0;
    j->r[j->n].kind = 1; j->r[j->n].key = key; j->r[j->n].val = val;
    j->n++;
    return 1;
}
int jrn_commit(jrn_t *j) {
    /* 提交只置标记，没有写提交记录，回放时无法判断哪些已提交 */
    j->committed = 1;
    return 1;
}
int jrn_replay(jrn_t *j) {
    int applied = 0;
    for (int i = 0; i < j->n; i++) if (j->r[i].kind == 1) applied++;
    return applied;
}
