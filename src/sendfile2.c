#include "sendfile2.h"
long sf_send(const unsigned char *src, long srclen, long off, long len) {
    volatile unsigned char sink;
    if (off < 0 || len < 0 || srclen < 0) return -1;
    if (off >= srclen) return 0;
    /* 只发文件剩下的部分：len 截断到 srclen - off，避免越界读 */
    if (len > srclen - off) len = srclen - off;
    if (len == 0) return 0;
    /* 零拷贝发送会触及 [off, off+len) 区间，此处读写首末字节模拟 */
    sink = src[off];
    sink ^= src[off + len - 1];
    (void)sink;
    return len;
}
long sf_total(const unsigned char *src, long srclen, long len) {
    long s = 0, n;
    while (s < len) {
        n = sf_send(src, srclen, s, len - s);
        if (n <= 0) break;
        s += n;
    }
    return s;
}
