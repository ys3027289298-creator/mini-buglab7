#include <stddef.h>
/* 管道拼接：把一段数据在两段管道间搬，搬多少返回多少。
 * 一次实际搬运量 = min(源剩余, 目标可接, 要搬)，绝不越过目标缓冲。
 * p_from_left 为入/出参：进入时是源里剩余的量，搬完后减去本次搬运量。
 * 搬运结果通过 moved 返回；成功返回 1，参数非法返回 0。 */
int sp_move(unsigned char *from, long *p_from_left, unsigned char *to, long to_room,
            long *moved, long want);
