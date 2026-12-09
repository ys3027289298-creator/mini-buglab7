#include "ioprio.h"
int ioprio_weight(int cls, int level) {
    /* 非法输入不参与位运算：cls 为负或 level 越界时左移/编码都没有定义良好的结果。 */
    if (!ioprio_valid(cls, level)) return -1;
    return (cls << 8) | (8 - level);
}
int ioprio_valid(int cls, int level) {
    return cls >= 0 && cls <= 3 && level >= 0 && level <= 7;
}
