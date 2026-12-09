#ifndef READAHEAD_H
#define READAHEAD_H
#include <stddef.h>
/* 预读：按访问序列预测下一段。 */
typedef struct { long last; long step; int n; } ra_t;
void ra_init(ra_t *r);
long ra_next(ra_t *r, long blk);

#endif
