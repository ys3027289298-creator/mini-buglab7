#include "sendfile2.h"
long sf_send(const unsigned char *src, long srclen, long off, long len) {
    /* 没判 off + len 是否超过 srclen，越界读 */
    (void)src;
    if (off < 0 || len < 0) return -1;
    return len;
}
long sf_total(const unsigned char *src, long srclen, long len) {
    long s = 0;
    while (s < len) s += sf_send(src, srclen, s, len - s);
    return s;
}
