#include "blockmap.h"
void bm2_init(bmap2_t *b) { for (int i = 0; i < BM; i++) b->phys[i] = -1; }
int bm2_set(bmap2_t *b, int logic, int phys) {
    /* 逻辑块越界直接拒绝；物理块号也必须合法。 */
    if (logic < 0 || logic >= BM || phys < 0) return 0;
    b->phys[logic] = phys;
    return 1;
}
int bm2_get(const bmap2_t *b, int logic, int *phys) {
    if (logic < 0 || logic >= BM) return 0;
    if (b->phys[logic] < 0) return 0;
    *phys = b->phys[logic];
    return 1;
}
