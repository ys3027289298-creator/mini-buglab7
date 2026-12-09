#include <stdio.h>
#include "fallocate.h"
int main(void) {
    printf("fallocate: 4097 bytes of 4096 -> blocks=%d (expect 2)\n", fa_blocks(4097, 4096));
    printf("fallocate: ok with 1 block=%d (should be 0)\n", fa_ok(4097, 4096, 1));
    printf("fallocate: 8192 of 4096 -> %d\n", fa_blocks(8192, 4096));
    return 0;
}
