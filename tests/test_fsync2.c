#include <stdio.h>
#include "fsync2.h"
int main(void) {
    fs2_t f;
    fs2_init(&f);
    fs2_mark(&f, 1);
    fs2_mark(&f, 1);
    printf("fsync2: marked twice, dirty=%d (expect 1)\n", fs2_dirty(&f));
    printf("fsync2: flushed=%d, dirty after=%d (expect 0)\n", fs2_flush(&f), fs2_dirty(&f));
    return 0;
}
