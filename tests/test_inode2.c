#include <stdio.h>
#include <string.h>
#include "inode2.h"
int main(void) {
    static i2tab_t t;
    i2_init(&t);
    char long_name[40];
    memset(long_name, 'q', 39); long_name[39] = 0;
    i2_add(&t, long_name, 1);
    printf("inode2: 39-char name found=%d (expect 1)\n", i2_find(&t, long_name));
    return 0;
}
