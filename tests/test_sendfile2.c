#include <stdio.h>
#include "sendfile2.h"
static unsigned char buf[16];
int main(void) {
    printf("sendfile2: send off=0 len=8 -> %ld\n", sf_send(buf, 16, 0, 8));
    printf("sendfile2: send off=8 len=16 (file 16) -> %ld (should be 8)\n", sf_send(buf, 16, 8, 16));
    return 0;
}
