#include <stdio.h>
#include "freespace.h"
int main(void) {
    fsm_t f;
    fsm_init(&f);
    int a = fsm_alloc(&f, 8);
    printf("freespace: alloc 8 at %d used=%d\n", a, fsm_used(&f));
    fsm_free(&f, -4, 8);
    printf("freespace: free from -4 used=%d\n", fsm_used(&f));
    return 0;
}
