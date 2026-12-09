#include <stddef.h>
/* 节点表：按名字哈希到桶，桶内链表。name 字段容量 24，另留一字节放终止符。 */
#define I2B 8
#define I2_NAMEMAX 24
typedef struct { char name[25]; int ino; int next; } i2ent_t;
typedef struct { i2ent_t e[64]; int head[I2B]; int used; } i2tab_t;
void i2_init(i2tab_t *t);
int  i2_add(i2tab_t *t, const char *name, int ino);
int  i2_find(const i2tab_t *t, const char *name);
