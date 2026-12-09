#include <stdio.h>
#include <string.h>
#include "dirent.h"
int main(void) {
    dtab_t d;
    de_init(&d);
    de_add(&d, "abc", 5);
    printf("dirent: lookup abc=%d\n", de_lookup(&d, "abc"));
    char nm[65];
    memset(nm, 'z', 64); nm[64] = 0;
    printf("dirent: 64-char name add=%d\n", de_add(&d, nm, 7));
    printf("dirent: 64-char name found=%d (expect 7)\n", de_lookup(&d, nm));
    printf("dirent: 32-char name found=%d (expect -1)\n",
           de_lookup(&d, "01234567890123456789012345678901"));
    de_free(&d);
    return 0;
}
