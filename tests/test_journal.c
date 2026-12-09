#include <stdio.h>
#include "journal.h"
int main(void) {
    jrn_t j;
    jrn_init(&j);
    jrn_begin(&j, 1, 10);
    jrn_begin(&j, 1, 20);
    /* 只提交前一条就崩 */
    jrn_commit(&j);
    /* 未提交的后一条不能回放 */
    jrn_begin(&j, 1, 30);
    printf("journal: replayed=%d (expect 1, second record never committed)\n", jrn_replay(&j));
    return 0;
}
