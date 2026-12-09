#include <stddef.h>
/* 日志：先写日志再改数据，数据记录(kind=1)与提交记录(kind=2)配对。
   只有提交记录封存的数据在回放时生效，未提交的撕裂尾丢弃。 */
#define JR 16
typedef struct { int kind; int key; int val; } jrec_t;
typedef struct { int key; int val; } jview_t;
typedef struct {
    jrec_t r[JR];
    jview_t view[JR];
    int n;          /* 日志中的总记录数（含提交记录） */
    int sealed;     /* 最后一条提交记录封存到的位置 */
    int committed;
    int view_n;     /* 回放后同键去重的视图条数 */
} jrn_t;
void jrn_init(jrn_t *j);
int  jrn_begin(jrn_t *j, int key, int val);
int  jrn_commit(jrn_t *j);
int  jrn_replay(jrn_t *j);
int  jrn_get(const jrn_t *j, int key, int *val);
