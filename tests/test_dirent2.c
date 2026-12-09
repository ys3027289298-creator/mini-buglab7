#include <stdio.h>
#include "dirent2.h"
int main(void) {
    dtab2_t d;
    de2_init(&d);
    de2_add(&d, 10); de2_add(&d, 20);
    int v = 0;
    printf("dirent2: at0=%d at1=%d at2=%d (at2 must be 0)\n",
           de2_at(&d, 0, &v), de2_at(&d, 1, &v), de2_at(&d, 2, &v));
    de2_free(&d);
    return 0;
}
