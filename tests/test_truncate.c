#include <stdio.h>
#include "truncate.h"
int main(void) {
    tr_t t;
    tr_init(&t, 40960, 10);
    tr_truncate(&t, 0, 4096);
    printf("truncate: size=%ld blocks=%d (expect 0 blocks after truncate to 0)\n", t.size, t.blocks);
    return 0;
}
