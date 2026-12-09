#include "journal.h"
void jrn_init(jrn_t *j) { j->n = 0; j->committed = 0; j->sealed = 0; }
int jrn_begin(jrn_t *j, int key, int val) {
    if (j->n >= JR) return 0;
    /* kind 1 = 数据记录；提交后再写入的记录属于下一个未提交事务 */
    j->r[j->n].kind = 1; j->r[j->n].key = key; j->r[j->n].val = val;
    j->n++;
    return 1;
}
int jrn_commit(jrn_t *j) {
    /* 提交即落一条提交记录（kind 2），并封存当前事务包含的数据记录条数。
       回放只认提交记录之前的数据，提交之后追加但未提交的“撕裂尾”必须丢弃 */
    if (j->n >= JR) return 0;
    j->r[j->n].kind = 2; j->r[j->n].key = 0; j->r[j->n].val = 0;
    j->n++;
    j->sealed = j->n;
    j->committed = 1;
    return 1;
}
int jrn_replay(jrn_t *j) {
    int applied = 0;
    /* 顺序回放：同键多次写入按日志顺序覆盖，最终留下最后一次提交的值 */
    j->view_n = 0;
    for (int i = 0; i < j->sealed; i++) {
        if (j->r[i].kind != 1) continue;
        int found = 0;
        for (int k = 0; k < j->view_n; k++)
            if (j->view[k].key == j->r[i].key) { j->view[k].val = j->r[i].val; found = 1; break; }
        if (!found && j->view_n < JR) {
            j->view[j->view_n].key = j->r[i].key;
            j->view[j->view_n].val = j->r[i].val;
            j->view_n++;
        }
        applied++;
    }
    return applied;
}
int jrn_get(const jrn_t *j, int key, int *val) {
    for (int k = 0; k < j->view_n; k++)
        if (j->view[k].key == key) { *val = j->view[k].val; return 1; }
    return 0;
}
