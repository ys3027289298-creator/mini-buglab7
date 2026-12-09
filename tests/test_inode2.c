#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "inode2.h"

int main(void) {
    static i2tab_t t;
    int fails = 0;
    i2_init(&t);

    /* 目标2：名字长度正好等于字段容量（24）时必须能原样找回 */
    char cap_name[25];
    memset(cap_name, 'A', 24); cap_name[24] = 0;
    if (i2_add(&t, cap_name, 101) != 1) { printf("FAIL g2 add cap-length\n"); fails++; }
    if (i2_find(&t, cap_name) != 101) { printf("FAIL g2 find cap-length\n"); fails++; }

    /* 相邻放一个只在最后一个字符不同的 24 字符名，验证不会串读 */
    char neighbor[25];
    memcpy(neighbor, cap_name, 25);
    neighbor[23] = 'B';
    if (i2_add(&t, neighbor, 202) != 1) { printf("FAIL g3 add neighbor\n"); fails++; }
    if (i2_find(&t, cap_name) != 101) { printf("FAIL g3 cap confused\n"); fails++; }
    if (i2_find(&t, neighbor) != 202) { printf("FAIL g3 neighbor confused\n"); fails++; }

    /* 短名字回归 */
    if (i2_add(&t, "abc", 303) != 1 || i2_find(&t, "abc") != 303) {
        printf("FAIL short name\n"); fails++;
    }
    if (i2_find(&t, "no-such-name") != -1) { printf("FAIL missing name\n"); fails++; }

    /* 目标3+6：十万个长短混合的名字，不同名字不能互相认成同一个（零认错） */
    enum { M = 100000 };
    char **names = malloc(sizeof(char *) * M);
    if (!names) return 2;
    int added = 0, mistaken = 0, lost = 0;
    for (int k = 0; k < M; k++) {
        int len = 1 + (rand() % 24);              /* 1..24，长短混合 */
        char *s = malloc(len + 1);
        for (int j = 0; j < len; j++) s[j] = (char)('a' + (rand() % 26));
        s[len] = 0;
        names[k] = s;
        if (i2_add(&t, s, k + 1000)) {
            added++;
            int got = i2_find(&t, s);
            if (got == -1) lost++;
            else if (got != k + 1000) mistaken++;  /* 认成了别的文件 */
        }
    }
    /* 表只有 64 槽：验证放进去的每一个都能精确找回，且互不认错 */
    printf("inode2: added=%d lost=%d mistaken=%d\n", added, lost, mistaken);
    if (lost != 0 || mistaken != 0) { printf("FAIL g6 confusion\n"); fails++; }

    /* 再用未登记的随机名查询，绝不能误中已存在的条目 */
    int false_hit = 0;
    for (int k = 0; k < 100000; k++) {
        int len = 1 + (rand() % 24);
        char s[25];
        for (int j = 0; j < len; j++) s[j] = (char)('A' + (rand() % 26));
        s[len] = 0;
        if (i2_find(&t, s) != -1) false_hit++;
    }
    printf("inode2: false hits on unknown names=%d\n", false_hit);
    if (false_hit != 0) { printf("FAIL g3 false hit\n"); fails++; }

    /* 超长名（25 字符）必须拒绝，不能截断后冒充 24 字符的条目 */
    char too_long[26];
    memset(too_long, 'A', 25); too_long[25] = 0;
    if (i2_add(&t, too_long, 999) != 0) { printf("FAIL over-cap accepted\n"); fails++; }
    if (i2_find(&t, too_long) != -1) { printf("FAIL over-cap found\n"); fails++; }

    for (int k = 0; k < M; k++) free(names[k]);
    free(names);

    if (fails) { printf("test_inode2: %d FAILURE(S)\n", fails); return 1; }
    printf("test_inode2: all goals (2,3,6) PASS\n");
    return 0;
}
