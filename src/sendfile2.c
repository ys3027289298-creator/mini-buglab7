#include "sendfile2.h"
long sf_send(const unsigned char *src, long srclen, long off, long len) {
    (void)src;
    /* 偏移、长度非负，且发送窗口不得越过文件尾 */
    if (off < 0 || len < 0 || srclen < 0) return -1;
    if (off > srclen) return -1;
    long avail = srclen - off;
    return len < avail ? len : avail;
}
long sf_total(const unsigned char *src, long srclen, long len) {
    long s = 0;
    while (s < len) {
        long n = sf_send(src, srclen, s, len - s);
        if (n <= 0) break; /* 没有可发字节时必须停下，避免死循环 */
        s += n;
    }
    return s;
}
