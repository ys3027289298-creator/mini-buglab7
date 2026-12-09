#include <stddef.h>
/* 目录项：名字与号，按名查。 */
#define DE 16              /* 初始容量，按需增长 */
#define DE_NAME_MAX 64     /* 名字最长 64 个字符，另留一个终止符 */
struct de_impl;           /* 实现内部结构，容量按需增长 */
typedef struct {
    struct de_impl *impl; /* 由 de_init 建立，de_free 释放 */
} dtab_t;
void de_init(dtab_t *d);
void de_free(dtab_t *d);
int  de_add(dtab_t *d, const char *name, int ino);
int  de_lookup(const dtab_t *d, const char *name);
/* 原地改名：位置不变，改名后按新名可查、按旧名查不到。 */
int  de_rename(dtab_t *d, const char *from, const char *to);
/* 顺序遍历：只看真实存在的条目，序号连续无空洞。 */
int  de_count(const dtab_t *d);
const char *de_name(const dtab_t *d, int i);
int  de_ino(const dtab_t *d, int i);
/* 列表端点用：一次取一条的名字与号，省掉两次单独访问的调用开销。 */
typedef struct { const char *name; int ino; } de_view_t;
de_view_t de_get(const dtab_t *d, int i);
