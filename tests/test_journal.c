#include <stdio.h>
#include "journal.h"
int main(void) {
    jrn_t j;
    jrn_init(&j);
    jrn_begin(&j, 1, 10);
    jrn_begin(&j, 1, 20);
    /* 只提交一半就崩 */
    jrn_commit(&j);
    printf("journal: replayed=%d (both applied, but second never committed)\n", jrn_replay(&j));
    return 0;
}
