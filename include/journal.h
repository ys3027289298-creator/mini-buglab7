#ifndef JOURNAL_H
#define JOURNAL_H
#include <stddef.h>
/* 日志：先写日志再改数据，两条记录一事务。 */
#define JR 16
typedef struct { int kind; int key; int val; } jrec_t;
typedef struct { jrec_t r[JR]; int n; int committed; int commit_at; } jrn_t;
void jrn_init(jrn_t *j);
int  jrn_begin(jrn_t *j, int key, int val);
int  jrn_commit(jrn_t *j);
int  jrn_replay(jrn_t *j);

#endif
