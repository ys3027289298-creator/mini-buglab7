#include <stddef.h>
/* 目录遍历：按序号取第 n 项。
 * 容量动态增长，条目数没有固定上限，0 到十万条每一档都适用。
 * 两套下标约定并存：de2_at 为 0 基，合法区间 [0, n-1]；
 * de2_nth 为 1 基，合法区间 [1, n]；越界一律返回 0。 */
#define DE2 16
typedef struct { int *ino; int n; int cap; } dtab2_t;
void de2_init(dtab2_t *d);
void de2_free(dtab2_t *d);
int  de2_add(dtab2_t *d, int ino);
int  de2_at(const dtab2_t *d, int i, int *ino);
int  de2_nth(const dtab2_t *d, int n, int *ino);
