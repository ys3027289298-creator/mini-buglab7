#include <stdio.h>
#include "blockmap.h"
int main(void) {
    static bmap2_t b;
    bm2_init(&b);
    printf("blockmap: set logic 5 -> %d\n", bm2_set(&b, 5, 100));
    printf("blockmap: set logic 40 -> %d (out of range)\n", bm2_set(&b, 40, 200));
    return 0;
}
