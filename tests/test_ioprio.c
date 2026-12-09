#include <stdio.h>
#include "ioprio.h"
int main(void) {
    printf("ioprio: cls=1 level=4 -> %d\n", ioprio_weight(1, 4));
    printf("ioprio: level=8 valid=%d weight=%d\n", ioprio_valid(1, 8), ioprio_weight(1, 8));
    printf("ioprio: cls=-1 weight=%d\n", ioprio_weight(-1, 4));
    return 0;
}
