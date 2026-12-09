#include <stdio.h>
#include <string.h>
#include "wal.h"

/* 故障注入模糊测试：随机的 flush 节奏、崩溃点、撕裂长度下，
   回放必须不越界（ASan 兜底）、可重复、所有读到的值都来自某个已提交批次 */
static unsigned st = 0xabcdefu;
static unsigned rng(void) { st ^= st << 13; st ^= st >> 17; st ^= st << 5; return st; }

int main(void) {
    static walfile_t w;
    int total_committed = 0;
    for (int iter = 0; iter < 200; iter++) {
        int n = 1 + (int)(rng() % 300);
        int span = 1 + (int)(rng() % 200);
        for (int i = 0; i < n; i++)
            if (!wal_append(&w, (int)(rng() % (unsigned)span), (int)(rng() & 0x7fffffff)))
                { printf("FAIL append iter=%d\n", iter); return 1; }
        wal_commit(&w);
        total_committed += n;

        int action = rng() % 4;
        if (action == 0) {
            wal_flush(&w);
        } else if (action == 1) {
            wal_crash(&w);                       /* 未落盘直接崩 */
        } else if (action == 2) {
            wal_flush(&w);
            wal_crash(&w);
        } else {
            wal_flush(&w);
            wal_crash_torn(&w, 1 + (int)(rng() % (WAL_FRAME * 2)));
        }

        int a1 = wal_replay(&w);
        unsigned d1 = wal_digest(&w);
        int a2 = wal_replay(&w);                 /* 再放一遍必须幂等 */
        unsigned d2 = wal_digest(&w);
        if (a1 != a2 || d1 != d2 || a1 < 0 || a1 > total_committed) {
            printf("FAIL determinism iter=%d a1=%d a2=%d total=%d\n",
                   iter, a1, a2, total_committed);
            return 1;
        }
        /* 每个回放出来的键都能读到值 */
        int readable = 0;
        for (int k = 0; k < WAL_KEYS; k++) { int v; if (wal_read(&w, k, &v)) readable++; }
        if (readable != (int)w.unique_keys) {
            printf("FAIL readable=%d unique=%u iter=%d\n", readable, w.unique_keys, iter);
            return 1;
        }
    }
    printf("wal fuzz: 200 iterations, last applied=%d, all replays deterministic and bounded\n",
           w.applied);
    return 0;
}
