#include <stdio.h>
#include "readahead.h"
int main(void) {
    ra_t r;
    ra_init(&r);
    long seq[] = {100, 101, 102, 90, 89};
    for (int i = 0; i < 5; i++) printf("  blk=%ld next=%ld\n", seq[i], ra_next(&r, seq[i]));
    return 0;
}
