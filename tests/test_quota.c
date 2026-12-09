#include <stdio.h>
#include "quota.h"
int main(void) {
    qtab_t q;
    q_init(&q);
    printf("quota: charge 900 -> %d\n", q_charge(&q, 1, 900));
    printf("quota: charge 200 -> %d used=%ld (expect fail, used back to 900)\n",
           q_charge(&q, 1, 200), q.e[0].used);
    return 0;
}
