#include <stddef.h>
/* 索引节点：按号取，号范围固定。 */
#define IN 32
typedef struct { int used; int mode; long size; } ino_t2;
typedef struct { ino_t2 t[IN]; int nfree; } itab_t;
void ino_init(itab_t *i);
int  ino_avail(const itab_t *i);
int  ino_alloc(itab_t *i);
int  ino_free(itab_t *i, int no);
/* 一次申请 n 个号，号写入 out[]；中途失败则全部回滚，可用号数恢复到调用前，返回 0 */
int  ino_alloc_n(itab_t *i, int n, int *out);
int  ino_size(const itab_t *i, int no, long *out);
