#include <stddef.h>
/* 节点表：按名字哈希到桶，桶内链表。 */
#define I2B 8
#define I2_NAME_MAX 64  /* 名字最长 64 个字符，另有终止符 */
struct i2_impl;
typedef struct {
    struct i2_impl *impl;
} i2tab_t;
void i2_init(i2tab_t *t);
void i2_free(i2tab_t *t);
int  i2_add(i2tab_t *t, const char *name, int ino);
int  i2_find(const i2tab_t *t, const char *name);
int  i2_count(const i2tab_t *t);
