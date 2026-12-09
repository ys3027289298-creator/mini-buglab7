#ifndef SENDFILE2_H
#define SENDFILE2_H
#include <stddef.h>
/* 零拷贝发送：按偏移与长度发送，返回实际发送量。 */
long sf_send(const unsigned char *src, long srclen, long off, long len);
long sf_total(const unsigned char *src, long srclen, long len);

#endif
