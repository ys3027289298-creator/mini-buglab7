#include <stdio.h>
#include "linkcount.h"
int main(void) {
    link_t l;
    lk_init(&l);
    printf("linkcount: dec=%d nlink=%d alive=%d\n", lk_dec(&l), l.nlink, lk_alive(&l));
    printf("linkcount: dec again=%d nlink=%d alive=%d (must not double free)\n",
           lk_dec(&l), l.nlink, lk_alive(&l));
    return 0;
}
