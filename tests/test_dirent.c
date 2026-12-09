#include <stdio.h>
#include <string.h>
#include "dirent.h"
int main(void) {
    static dtab_t d;
    de_init(&d);
    de_add(&d, "abc", 5);
    printf("dirent: lookup abc=%d\n", de_lookup(&d, "abc"));
    char nm[33];
    memset(nm, 'z', 32); nm[32] = 0;
    de_add(&d, nm, 7);
    printf("dirent: 32-char name found=%d (expect 7)\n", de_lookup(&d, nm));
    return 0;
}
