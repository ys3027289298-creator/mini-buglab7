#include "ioprio.h"
int ioprio_weight(int cls, int level) {
    /* level 为八时左移越界；cls 为负时权重为负 */
    return (cls << 8) | (8 - level);
}
int ioprio_valid(int cls, int level) {
    return cls >= 0 && cls <= 3 && level >= 0 && level <= 7;
}
