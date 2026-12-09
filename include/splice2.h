#ifndef SPLICE2_H
#define SPLICE2_H
#include <stddef.h>
/* 管道拼接：把一段数据在两段管道间搬，搬多少返回多少。 */
int sp_move(unsigned char *from, long from_len, unsigned char *to, long to_room,
            long *moved, long want);

#endif
