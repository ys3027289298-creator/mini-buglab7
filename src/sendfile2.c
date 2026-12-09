#include "sendfile2.h"
long sf_send(const unsigned char *src, long srclen, long off, long len) {
    /* off 越过文件或无长度可发，发 0；len 只发到文件末尾为止 */
    (void)src;
    if (srclen <= 0 || off < 0 || off > srclen || len <= 0) return 0;
    long avail = srclen - off;
    return len < avail ? len : avail;
}
long sf_total(const unsigned char *src, long srclen, long len) {
    long s = 0;
    if (len <= 0) return 0;
    while (s < len) {
        long n = sf_send(src, srclen, s, len - s);
        if (n <= 0) break; /* 到文件末尾，停止而不是原地空转 */
        s += n;
    }
    return s;
}
