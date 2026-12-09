#include <stddef.h>
/* 硬链接计数：加一减一，归零回收且只回收一次。 */
typedef struct { int nlink; int alive; } link_t;
void lk_init(link_t *l);
/* 加一条链接；已回收的节点不能复活，满额也不能溢出，失败返回 0。 */
int  lk_inc(link_t *l);
/* 减一条链接；返回 1 表示刚好归零并回收，此后再减返回 0。 */
int  lk_dec(link_t *l);
int  lk_alive(const link_t *l);
/* 当前引用数，供接口展示；已回收的节点读到的就是 0。 */
int  lk_count(const link_t *l);
