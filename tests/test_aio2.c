#include <stdio.h>
#include "aio2.h"
int main(void) {
    aio_req_t r = {0, 0, 0, 0};
    aio_submit(&r, 3, 0, 100);
    aio_finish(&r, 100);
    printf("aio2: after finish state=%d\n", aio_state(&r));
    aio_submit(&r, 4, 0, 200);
    printf("aio2: resubmit finished req state=%d (should be rejected)\n", aio_state(&r));
    return 0;
}
