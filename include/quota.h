#ifndef QUOTA_H
#define QUOTA_H
#include <stddef.h>
/* 配额：按用户记账，超了拒绝。 */
#define QR 8
typedef struct { int uid; long used; long limit; } qent_t2;
typedef struct { qent_t2 e[QR]; int n; } qtab_t;
void q_init(qtab_t *q);
int  q_charge(qtab_t *q, int uid, long bytes);

#endif
