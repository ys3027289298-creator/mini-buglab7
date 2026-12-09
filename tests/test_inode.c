#include <stdio.h>
#include "inode.h"
int main(void) {
    static itab_t i;
    ino_init(&i);
    int a = ino_alloc(&i);
    long sz = 0;
    printf("inode: alloc=%d size_ok=%d\n", a, ino_size(&i, a, &sz));
    printf("inode: no=40 size_ok=%d (out of range)\n", ino_size(&i, 40, &sz));
    return 0;
}
