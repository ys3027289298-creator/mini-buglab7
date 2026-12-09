#include <stdio.h>
#include "checkpoint.h"
int main(void) {
    ckp_t c;
    ckp_init(&c);
    ckp_write(&c, 100);
    /* 落盘点不能先于写入点：把 80 标为已落盘必须被拒绝 */
    printf("checkpoint: mark flushed 80 -> %d (must be 0)\n",
           ckp_mark_flushed(&c, 80));
    ckp_mark_flushed(&c, 100);
    printf("checkpoint: mark flushed 100 -> resume %u (expect 100)\n", ckp_resume(&c));
    /* 落盘点不能倒退：再标 90 必须被拒绝，仍是 100 */
    printf("checkpoint: mark flushed 90 -> %d resume %u (expect 0, 100)\n",
           ckp_mark_flushed(&c, 90), ckp_resume(&c));
    return 0;
}
