#include <stdio.h>
#include <string.h>
#include "rename.h"
int main(void) {
    static rnlog_t l;
    rn_init(&l);
    rn_add(&l, "a", "b");
    printf("rename: added=%d\n", l.n);
    char nm[80];
    memset(nm, 'x', 79); nm[79] = 0;
    printf("rename: long target add=%d\n", rn_add(&l, "c", nm));
    return 0;
}
