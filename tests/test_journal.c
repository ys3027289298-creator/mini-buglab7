#include <stdio.h>
#include "journal.h"
int main(void) {
    jrn_t j;
    jrn_init(&j);

    /* 第一个事务：同键写两次，提交 */
    jrn_begin(&j, 1, 10);
    jrn_commit(&j);

    /* 第二个事务只写了数据还没提交就崩 —— 撕裂尾 */
    jrn_begin(&j, 1, 20);

    int applied = jrn_replay(&j);
    int val = 0;
    jrn_get(&j, 1, &val);
    printf("journal: committed=%d replayed=%d view=%d key1=%d (expect replayed=1, key1=10, torn tail discarded)\n",
           j.committed, applied, j.view_n, val);
    return applied == 1 && val == 10 ? 0 : 1;
}
