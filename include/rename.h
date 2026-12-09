#include <stddef.h>
/* 重命名：改名同时保证目标不存在的原子性。 */
#define RN 16
typedef struct { char from[32]; char to[32]; } rn_t;
typedef struct { rn_t r[RN]; int n; } rnlog_t;
void rn_init(rnlog_t *l);
int  rn_add(rnlog_t *l, const char *from, const char *to);
int  rn_apply(rnlog_t *l);
