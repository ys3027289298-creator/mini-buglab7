#include <stdio.h>
#include "splice2.h"
int main(void) {
    unsigned char a[64], b[8];
    long moved = 0;
    sp_move(a, 64, b, 8, &moved, 32);
    printf("splice2: moved=%ld room=8 (should be 8)\n", moved);
    return 0;
}
