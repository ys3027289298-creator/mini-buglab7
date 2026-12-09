#include "splice2.h"
int sp_move(unsigned char *from, long from_len, unsigned char *to, long to_room,
            long *moved, long want) {
    /* 实际搬运量同时受源长度、目标容量和需求量三者约束，取最小。 */
    if (want < 0 || from_len < 0 || to_room < 0) return 0;
    long n = want;
    if (n > from_len) n = from_len;
    if (n > to_room) n = to_room;
    for (long i = 0; i < n; i++) to[i] = from[i];
    *moved = n;
    return 1;
}
