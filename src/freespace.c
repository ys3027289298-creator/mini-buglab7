#include "freespace.h"
void fsm_init(fsm_t *f) { for (int i = 0; i < FS / 8; i++) f->bm[i] = 0; }
int fsm_alloc(fsm_t *f, int n) {
    if (n <= 0) return -1;
    for (int i = 0; i + n <= FS; i++) {
        int ok = 1;
        for (int k = 0; k < n; k++) if (f->bm[(i+k)/8] & (1u << ((i+k)%8))) { ok = 0; break; }
        if (ok) {
            for (int k = 0; k < n; k++) f->bm[(i+k)/8] |= (unsigned char)(1u << ((i+k)%8));
            return i;
        }
    }
    return -1;
}
void fsm_free(fsm_t *f, int from, int n) {
    /* 起点、数量、结束位置全部校验，拒绝越界（含负起点）释放 */
    if (from < 0 || n <= 0 || from + n > FS) return;
    for (int k = 0; k < n; k++) f->bm[(from+k)/8] &= (unsigned char)~(1u << ((from+k)%8));
}
int fsm_used(const fsm_t *f) {
    int s = 0;
    for (int i = 0; i < FS; i++) if (f->bm[i/8] & (1u << (i%8))) s++;
    return s;
}
