#include "ioprio.h"
int ioprio_weight(int cls, int level) {
    /* 非法入参不产生移位越界或负权重，统一返回 0 */
    if (!ioprio_valid(cls, level)) return 0;
    return (cls << 8) | (8 - level);
}
int ioprio_valid(int cls, int level) {
    return cls >= 0 && cls <= 3 && level >= 0 && level <= 7;
}
