#include <string.h>
#include "splice2.h"

int sp_move(unsigned char *from, long *p_from_left, unsigned char *to, long to_room,
            long *moved, long want) {
    if (from == NULL || p_from_left == NULL || to == NULL || moved == NULL) return 0;
    if (*p_from_left < 0 || to_room < 0 || want < 0) return 0;

    /* 实际搬运量取源剩余、目标可接、要搬三者的最小，保证不写穿目标缓冲 */
    long n = *p_from_left < to_room ? *p_from_left : to_room;
    if (want < n) n = want;

    if (n > 0) memcpy(to, from, (size_t)n);

    *moved = n;
    *p_from_left -= n;   /* 源剩余跟着减，到 0 为止 */
    return 1;
}
