#include <stdio.h>
#include "mmap2.h"
static unsigned char buf[64];
int main(void) {
    mm_t m;
    mm_map(&m, buf, 3, 8, 3);
    printf("mmap2: write at 0 -> %d\n", mm_write(&m, 0, 'a'));
    printf("mmap2: write at 8 (len 8) -> %d (should be 0)\n", mm_write(&m, 8, 'b'));
    return 0;
}
