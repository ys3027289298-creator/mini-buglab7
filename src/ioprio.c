#include "ioprio.h"
int ioprio_weight(int cls, int level) {
    /* 超范围的类或级别不参与移位，避免负值左移与越界 */
    if (!ioprio_valid(cls, level)) return -1;
    return (cls << 8) | (8 - level);
}
int ioprio_valid(int cls, int level) {
    return cls >= 0 && cls <= 3 && level >= 0 && level <= 7;
}
