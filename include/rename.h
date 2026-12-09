#ifndef RENAME_H
#define RENAME_H
#include <stddef.h>
#include "dirent.h"
/* 重命名：改名同时保证目标不存在的原子性。
 * rnlog_t 即落库的“改名表”，一条记录一次改名，前端按顺序读历史。 */
#define RN 10000
typedef struct { char from[NAME_SZ]; char to[NAME_SZ]; } rn_t;
typedef struct { rn_t r[RN]; int n; } rnlog_t;
void rn_init(rnlog_t *l);
int  rn_add(rnlog_t *l, const char *from, const char *to);
int  rn_apply(rnlog_t *l);

#endif
