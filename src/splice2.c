#include "splice2.h"
int sp_move(unsigned char *from, long from_len, unsigned char *to, long to_room,
            long *moved, long want) {
    /* 只取了 want 与 from_len 的最小，没与 to_room 取最小 */
    long n = want < from_len ? want : from_len;
    for (long i = 0; i < n; i++) to[i] = from[i];
    *moved = n;
    return 1;
}
