#include "splice2.h"
int sp_move(unsigned char *from, long from_len, unsigned char *to, long to_room,
            long *moved, long want) {
    if (!moved) return 0;
    *moved = 0;
    if (want <= 0 || from_len <= 0 || to_room <= 0) return 0;
    /* 实际可搬的是 want、from_len、to_room 三者的最小值 */
    long n = want;
    if (from_len < n) n = from_len;
    if (to_room < n) n = to_room;
    for (long i = 0; i < n; i++) to[i] = from[i];
    *moved = n;
    return 1;
}
