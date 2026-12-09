#include <stddef.h>

#include "ioprio.h"

int ioprio_valid(int cls, int level) {
    return cls >= IOPRIO_CLS_MIN && cls <= IOPRIO_CLS_MAX &&
           level >= IOPRIO_LEVEL_MIN && level <= IOPRIO_LEVEL_MAX;
}

int ioprio_weight(int cls, int level) {
    /* 先校验再运算：旧实现 `(cls << 8) | (8 - level)` 对 level=8
     * 照样返回权重、对负 cls 做有符号左移（UB），是“设了等于没设、
     * 级别 8 还返回成功”的根因之一。这里非法即拒绝。 */
    if (!ioprio_valid(cls, level)) {
        return IOPRIO_WEIGHT_INVALID;
    }
    /* 线性带映射：cls 每增加 1 权重带整体上移 8；
     * 带内 8-level 使 level 0 拿到带内最大值（最高优先级）。
     * 全部运算非负且不溢出，32 个档位权重两两不同。 */
    return cls * IOPRIO_LEVELS + (IOPRIO_LEVEL_MAX - level + 1);
}

int ioprio_resolve(int cls, int level, int *weight) {
    int w = ioprio_weight(cls, level);
    if (w == IOPRIO_WEIGHT_INVALID) {
        return -1;
    }
    if (weight != NULL) {
        *weight = w;
    }
    return 0;
}
