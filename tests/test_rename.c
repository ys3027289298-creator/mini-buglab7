#include <stdio.h>
#include <string.h>
#include "rename.h"
int main(void) {
    rnlog_t l;
    rn_init(&l);
    rn_add(&l, "a", "b");
    printf("rename: added=%d\n", rn_count(&l));
    char nm[80];
    memset(nm, 'x', 79); nm[79] = 0;
    printf("rename: long target add=%d (must be 0, over 64 chars)\n",
           rn_add(&l, "c", nm));
    rn_free(&l);
    return 0;
}
