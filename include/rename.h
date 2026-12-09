#include <stddef.h>
/* 重命名：改名同时保证目标不存在的原子性。 */
#define RN 16
#define RN_NAME_MAX 64  /* from 与 to 都到 64 个字符，另有终止符 */
struct rnl_impl;
typedef struct {
    struct rnl_impl *impl;
} rnlog_t;
void rn_init(rnlog_t *l);
void rn_free(rnlog_t *l);
int  rn_add(rnlog_t *l, const char *from, const char *to);
int  rn_apply(rnlog_t *l);
int  rn_count(const rnlog_t *l);
/* 第 i 条记录；只读，指针在 rn_free 前有效。 */
const char *rn_from(const rnlog_t *l, int i);
const char *rn_to(const rnlog_t *l, int i);
/* 按名查改名后的目标名；没有记录返回 NULL。 */
const char *rn_resolve(const rnlog_t *l, const char *from);
