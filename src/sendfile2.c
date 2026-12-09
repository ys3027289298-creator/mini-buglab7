#include "sendfile2.h"
long sf_send(const unsigned char *src, long srclen, long off, long len) {
    /* 偏移、长度非法或起点已越过文件尾，直接失败。 */
    (void)src;
    if (off < 0 || len < 0 || off > srclen) return -1;
    /* 实际发送量受剩余文件长度约束，不能越过 srclen 读。 */
    long room = srclen - off;
    return len < room ? len : room;
}
long sf_total(const unsigned char *src, long srclen, long len) {
    long s = 0;
    while (s < len) {
        long n = sf_send(src, srclen, s, len - s);
        if (n <= 0) break;
        s += n;
    }
    return s;
}
