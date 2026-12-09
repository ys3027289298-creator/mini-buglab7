#include <stdio.h>
#include "checkpoint.h"
int main(void) {
    ckp_t c;
    ckp_init(&c);
    ckp_write(&c, 100);
    ckp_mark_flushed(&c, 80);
    printf("checkpoint: resume from %u (expect 0, 80 < 100 means lost 80..100)\n", ckp_resume(&c));
    return 0;
}
