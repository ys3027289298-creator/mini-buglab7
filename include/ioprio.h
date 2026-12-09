#ifndef IOPRIO_H
#define IOPRIO_H
#include <stddef.h>
/* IO 优先级：按类与级别算权重。 */
int ioprio_weight(int cls, int level);
int ioprio_valid(int cls, int level);

#endif
