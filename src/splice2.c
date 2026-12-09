#include "splice2.h"
int sp_move(unsigned char *from, long from_len, unsigned char *to, long to_room,
            long *moved, long want) {
    /* 搬运量同时受需求量、源长度、目标剩余空间三者约束 */
    if (want < 0 || from_len < 0 || to_room < 0) return 0;
    long n = want;
    if (n > from_len) n = from_len;
    if (n > to_room) n = to_room;
    for (long i = 0; i < n; i++) to[i] = from[i];
    *moved = n;
    return 1;
}
