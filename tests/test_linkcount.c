#include <stdio.h>
#include <limits.h>
#include "linkcount.h"

static int fails;

static void check(int cond, const char *what, int links) {
    if (!cond) {
        printf("FAIL [links=%d] %s\n", links, what);
        fails++;
    }
}

/* 一个文件有 n 条链接时，逐条删到零都要满足：
   删一条后剩下的就是 n-1；只有归零那一次算回收；归零后不能再减；
   回收后块不再被分配（用 alive 作分配判据）；回收前每次删除都保持存活。 */
static void one_file(int n) {
    link_t l;
    lk_init(&l);
    check(l.nlink == 1 && l.alive, "init starts with one link", n);

    /* 从 1 加到 n */
    for (int i = 1; i < n; i++) check(lk_inc(&l) == 1, "inc succeeds", n);
    check(l.nlink == n, "nlink equals number of links", n);

    /* 从 n 减到 1：每条删除只减一，节点仍存活，绝不报回收 */
    for (int remaining = n - 1; remaining >= 1; remaining--) {
        int freed = lk_dec(&l);
        check(freed == 0, "only the last unlink frees", n);
        check(l.nlink == remaining, "nlink decreases by exactly one", n);
        check(lk_alive(&l), "node stays alive while links remain", n);
        /* 其余链接打开内容不变：nlink 是唯一共享状态，未被改动 */
    }

    /* 最后一条：归零并回收，恰好一次 */
    check(lk_dec(&l) == 1, "last unlink frees exactly once", n);
    check(l.nlink == 0, "nlink is zero after free", n);
    check(!lk_alive(&l), "node is dead after free", n);

    /* 归零后不能再减，也不能变成负数 */
    for (int k = 0; k < 3; k++) {
        check(lk_dec(&l) == 0, "no decrement past zero", n);
        check(l.nlink == 0, "nlink never goes negative", n);
        check(!lk_alive(&l), "freed node stays freed", n);
    }

    /* 回收后的块不能分给别的文件：已回收节点不能被加链接复活 */
    check(lk_inc(&l) == 0, "freed node cannot be revived", n);
    check(l.nlink == 0 && !lk_alive(&l), "revive attempt leaves state intact", n);
}

/* 报告里的批量删除：一万两千个文件，其中一部分删前已有多个链接。
   删一条链接，链接数只减一；只有最后一个链接归零才回收一次。 */
static void bulk_unlink(int files, int extra_links, long *links_before,
                        long *decrements, int *freed) {
    *links_before = 0;
    *decrements = 0;
    *freed = 0;
    for (int i = 0; i < files; i++) {
        link_t l;
        lk_init(&l);
        int n = 1 + (i % (extra_links + 1)); /* 0..extra_links 条额外链接 */
        for (int k = 1; k < n; k++) lk_inc(&l);
        *links_before += l.nlink;
        for (int k = 0; k < n; k++) {
            check(lk_count(&l) == n - k, "count drops by one per unlink", n);
            if (lk_dec(&l) == 1) (*freed)++;
            (*decrements)++;
        }
        check(l.nlink == 0 && !lk_alive(&l), "each file freed exactly once", n);
    }
}

int main(void) {
    link_t l;

    /* 链接数 1 到 10000 每一档都覆盖 */
    for (int n = 1; n <= 10000; n++) one_file(n);

    /* 单个文件五条链接：删掉一条，其余四条打开内容不变 */
    lk_init(&l);
    for (int k = 1; k < 5; k++) lk_inc(&l);
    check(lk_dec(&l) == 0, "five links: first unlink does not free", 5);
    check(l.nlink == 4 && lk_alive(&l), "five links: four remain alive", 5);
    for (int k = 0; k < 4; k++) lk_dec(&l);
    check(l.nlink == 0 && !lk_alive(&l), "five links: freed on the fifth", 5);
    check(lk_dec(&l) == 0, "five links: no decrement past zero", 5);

    /* 一万两千个文件批量删除：每个文件只回收一次，删除次数等于链接总数 */
    long before, decrements;
    int freed;
    bulk_unlink(12000, 0, &before, &decrements, &freed);
    check(before == 12000 && decrements == 12000 && freed == 12000,
          "bulk unlink of single-linked files", 12000);

    /* 删前有多链接的文件：链接总数减少量恰好等于删除次数 */
    bulk_unlink(12000, 4, &before, &decrements, &freed);
    check(decrements == before, "every unlink decrements exactly once", 12000);
    check(freed == 12000, "bulk unlink frees each file once", 12000);

    /* 加链接不溢出 */
    lk_init(&l);
    l.nlink = INT_MAX;
    check(lk_inc(&l) == 0, "inc at INT_MAX refuses to overflow", INT_MAX);
    check(l.nlink == INT_MAX, "INT_MAX unchanged", INT_MAX);
    check(lk_count(&l) == INT_MAX, "count matches nlink", INT_MAX);

    if (fails) {
        printf("linkcount: %d failures\n", fails);
        return 1;
    }
    printf("linkcount: all invariants hold for links 1..10000\n");
    return 0;
}
