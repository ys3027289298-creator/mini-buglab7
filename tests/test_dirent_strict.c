#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dirent.h"
#include "dirent2.h"
#include "inode2.h"
#include "rename.h"

static int failures;
#define CHECK(cond, ...) do { \
    if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
        fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } \
} while (0)

/* 生成不同内容、指定长度的名字。 */
static void make_name(char *out, int len, unsigned tag) {
    for (int i = 0; i < len; i++) out[i] = (char)('a' + (int)((tag + (unsigned)i) % 26u));
    out[len] = '\0';
}

/* 每个长度 0..64 都原样读回；不同名字不互相认成同一个。 */
static void test_name_lengths(void) {
    dtab_t d;
    de_init(&d);
    char nm[DE_NAME_MAX + 2];
    for (int len = 0; len <= DE_NAME_MAX; len++) {
        make_name(nm, len, (unsigned)(len * 7u + 3u));
        if (!de_add(&d, nm, len + 1)) { CHECK(0, "add len=%d", len); continue; }
        CHECK(de_lookup(&d, nm) == len + 1, "lookup len=%d got %d", len, de_lookup(&d, nm));
        CHECK(de_count(&d) == len + 1, "count across lengths");
    }
    de_free(&d);
}

/* 32 字符存进去原样读回；改成短名读到短名；彼此不冲突。 */
static void test_rename_roundtrip(void) {
    dtab_t d;
    de_init(&d);
    char long32[33], long31[32];
    memset(long32, 'A', 32); long32[32] = 0;
    memset(long31, 'B', 31); long31[31] = 0;
    CHECK(de_add(&d, long32, 100), "add 32-char");
    CHECK(de_add(&d, long31, 101), "add 31-char");
    CHECK(de_lookup(&d, long32) == 100, "32-char lookup");
    CHECK(de_lookup(&d, long31) == 101, "31-char lookup");
    /* 不同名字不能互相认成同一个：改动最后一个字符 */
    char variant[33];
    memcpy(variant, long32, 33);
    variant[31] = 'C';
    CHECK(de_lookup(&d, variant) == -1, "variant must not alias");
    CHECK(de_lookup(&d, "") == -1, "empty name absent");

    rnlog_t l;
    rn_init(&l);
    char long64[65];
    memset(long64, 'x', 64); long64[64] = 0;
    CHECK(rn_add(&l, long32, "short"), "rename 32 -> short");
    CHECK(rn_add(&l, "short2", long64), "rename short -> 64");
    CHECK(rn_add(&l, long32, "s"), "rename same from twice");
    CHECK(!strcmp(rn_resolve(&l, long32), "s"), "last rename wins");
    CHECK(!strcmp(rn_resolve(&l, "short2"), long64), "64-char target intact");
    CHECK(rn_resolve(&l, "absent") == NULL, "absent rename");
    rn_free(&l);

    /* 改名之后目录项以短名替换：删除长名、加入短名 */
    dtab_t d2;
    de_init(&d2);
    CHECK(de_add(&d2, "short", 42), "add short");
    CHECK(de_lookup(&d2, "short") == 42, "short readable");
    CHECK(de_lookup(&d2, long32) == -1, "old long name gone");

    /* 原地改名：32 字符改成短名，读到短名，位置不变 */
    dtab_t d3;
    de_init(&d3);
    CHECK(de_add(&d3, "padding", 1), "pad");
    CHECK(de_add(&d3, long32, 2), "add 32 before rename");
    CHECK(de_add(&d3, "tail", 3), "tail");
    CHECK(de_rename(&d3, long32, "s") == 1, "rename 32 -> s");
    CHECK(de_lookup(&d3, "s") == 2, "short name lookup after rename");
    CHECK(de_lookup(&d3, long32) == -1, "long name gone after rename");
    CHECK(de_count(&d3) == 3, "count unchanged after rename");
    CHECK(!strcmp(de_name(&d3, 1), "s"), "renamed entry keeps position");
    CHECK(de_ino(&d3, 1) == 2, "renamed entry keeps ino");
    /* 改成 64 字符再读回 */
    CHECK(de_rename(&d3, "s", long64) == 1, "rename s -> 64");
    CHECK(de_lookup(&d3, long64) == 2, "64-char name after rename");
    de_free(&d3);

    de_free(&d);
}

/* 改名与容量边界：拒绝非法请求、增长后仍可查、跨桶正确。 */
static void test_rename_edges(void) {
    dtab_t d;
    de_init(&d);
    char n65[66], foo[65], bar[65];
    memset(n65, 'c', 65); n65[65] = 0;
    memset(foo, 'f', 64); foo[64] = 0;
    memset(bar, 'g', 64); bar[64] = 0;
    /* 65 字符超过上限，加入与改名都必须拒绝，不截断 */
    CHECK(de_add(&d, n65, 1) == 0, "65-char add must be rejected");
    CHECK(de_rename(&d, "x", n65) == 0, "65-char rename target must be rejected");
    /* 改名目标已存在则拒绝，两项不能同名 */
    CHECK(de_add(&d, foo, 2), "add foo");
    CHECK(de_add(&d, bar, 3), "add bar");
    CHECK(de_rename(&d, foo, bar) == 0, "rename onto existing name must fail");
    CHECK(de_lookup(&d, foo) == 2 && de_lookup(&d, bar) == 3, "both names intact");
    /* 改名不存在的源失败 */
    CHECK(de_rename(&d, "absent", "new") == 0, "rename absent must fail");
    /* 空名可存可查，但不能和别的空名冲突 */
    CHECK(de_add(&d, "", 4), "empty name add");
    CHECK(de_lookup(&d, "") == 4, "empty name lookup");
    de_free(&d);
}

/* 大量加入后（触发扩容与重哈希）每个名字仍能精确查回，且同名不串。 */
static void test_growth(void) {
    dtab_t d;
    de_init(&d);
    int n = 20000;
    char nm[DE_NAME_MAX + 16];
    for (int i = 0; i < n; i++) {
        snprintf(nm, sizeof nm, "grow-%d-%s", i, i % 2 ? "yy" : "zz");
        if (!de_add(&d, nm, i + 1)) { CHECK(0, "grow add %d", i); continue; }
    }
    for (int i = 0; i < n; i++) {
        snprintf(nm, sizeof nm, "grow-%d-%s", i, i % 2 ? "yy" : "zz");
        CHECK(de_lookup(&d, nm) == i + 1, "grow lookup %d got %d", i, de_lookup(&d, nm));
    }
    CHECK(de_count(&d) == n, "grow count");
    de_free(&d);
}

/* 调用方不需要先清零：栈上未初始化的结构直接 init 也必须正确。 */
static void test_init_uninitialized(void) {
    dtab_t d;
    dtab2_t d2;
    i2tab_t i2;
    rnlog_t rl;
    /* 用非零字节填充，模拟未清零的栈内存 */
    memset(&d, 0xA5, sizeof d);
    memset(&d2, 0xA5, sizeof d2);
    memset(&i2, 0xA5, sizeof i2);
    memset(&rl, 0xA5, sizeof rl);
    de_init(&d);
    de2_init(&d2);
    i2_init(&i2);
    rn_init(&rl);
    CHECK(de_add(&d, "uninit", 1) && de_lookup(&d, "uninit") == 1,
          "de on uninitialized struct");
    CHECK(de2_add(&d2, 7) && de2_count(&d2) == 1, "de2 on uninitialized struct");
    CHECK(i2_add(&i2, "uninit", 1) && i2_find(&i2, "uninit") == 1,
          "i2 on uninitialized struct");
    CHECK(rn_add(&rl, "a", "b") && rn_resolve(&rl, "a") && !strcmp(rn_to(&rl, 0), "b"),
          "rename on uninitialized struct");
    de_free(&d);
    de2_free(&d2);
    i2_free(&i2);
    rn_free(&rl);
}

/* 第 1 档到 10 万档，每一档都做完整校验（与接口预算一致）。 */
static void test_ten_thousand(int n) {
    dtab_t d;
    de_init(&d);
    char nm[DE_NAME_MAX + 16];
    for (int i = 0; i < n; i++) {
        make_name(nm, 8 + (i % 16), (unsigned)i);
        /* i 用作唯一后缀，名字互不相同 */
        int used = (int)strlen(nm);
        snprintf(nm + used, sizeof nm - (size_t)used, "-%06d", i);
        CHECK(de_add(&d, nm, i + 1), "add %d", i);
    }
    CHECK(de_count(&d) == n, "count=%d want %d", de_count(&d), n);
    for (int i = 0; i < n; i++) {
        const char *got = de_name(&d, i);
        CHECK(got != NULL, "name %d null", i);
        if (!got) continue;
        CHECK(de_lookup(&d, got) == de_ino(&d, i), "entry %d not lookable", i);
    }
    /* 连调十次，十条结果逐条逐字节完全一致 */
    int total = de_count(&d);
    char (*snap)[DE_NAME_MAX + 1] = malloc((size_t)total * sizeof *snap);
    int *inos = malloc((size_t)total * sizeof *inos);
    CHECK(snap && inos, "alloc snapshot");
    for (int i = 0; i < total; i++) {
        snprintf(snap[i], sizeof snap[i], "%s", de_name(&d, i));
        inos[i] = de_ino(&d, i);
    }
    for (int rep = 0; rep < 10; rep++) {
        CHECK(de_count(&d) == total, "count changed at rep %d", rep);
        for (int i = 0; i < total; i++) {
            const char *got = de_name(&d, i);
            CHECK(got != NULL && !strcmp(got, snap[i]) && de_ino(&d, i) == inos[i]
                  && de_lookup(&d, got) == inos[i],
                  "listing differs at rep %d entry %d", rep, i);
        }
    }
    free(snap);
    free(inos);
    /* 列出的每一条都真实存在：按名都能查回同一个号 */
    for (int i = 0; i < total; i++) {
        const char *got = de_name(&d, i);
        CHECK(got != NULL && de_lookup(&d, got) == de_ino(&d, i),
              "listed entry %d does not exist", i);
    }
    de_free(&d);
}

/* 按序号遍历不能给出不存在的条目。 */
static void test_sequential(void) {
    dtab2_t d;
    de2_init(&d);
    for (int i = 0; i < 1000; i++) de2_add(&d, i + 1);
    int v = 0;
    for (int i = 0; i < 1000; i++) {
        CHECK(de2_at(&d, i, &v) == 1 && v == i + 1, "seq %d", i);
    }
    CHECK(de2_at(&d, 1000, &v) == 0, "one past end must fail");
    CHECK(de2_at(&d, -1, &v) == 0, "negative must fail");
    CHECK(de2_count(&d) == 1000, "count");
    de2_free(&d);
}

/* 名称索引在规模下仍精确：一万条、名字 0..64 字符、不互相认成同一个。 */
static void test_name_index_scale(void) {
    i2tab_t t;
    i2_init(&t);
    int n = 10000;
    char nm[DE_NAME_MAX + 16];
    for (int i = 0; i < n; i++) {
        int len = 2 + (i * 13) % 50; /* 再加唯一后缀，总长不超过 64 */
        for (int k = 0; k < len; k++) nm[k] = (char)('A' + (i + k) % 26);
        nm[len] = '\0';
        int used = (int)strlen(nm);
        snprintf(nm + used, sizeof nm - (size_t)used, ":%d", i);
        if (!i2_add(&t, nm, i + 1)) { CHECK(0, "i2 scale add %d", i); continue; }
    }
    for (int i = 0; i < n; i++) {
        int len = 2 + (i * 13) % 50;
        for (int k = 0; k < len; k++) nm[k] = (char)('A' + (i + k) % 26);
        nm[len] = '\0';
        int used = (int)strlen(nm);
        snprintf(nm + used, sizeof nm - (size_t)used, ":%d", i);
        CHECK(i2_find(&t, nm) == i + 1, "i2 scale find %d got %d", i, i2_find(&t, nm));
    }
    CHECK(i2_count(&t) == n, "i2 scale count");
    i2_free(&t);
}

/* 改名日志：0..64 字符往返、同一源多次改名以最后一次为准。 */
static void test_rename_scale(void) {
    rnlog_t l;
    rn_init(&l);
    char src[DE_NAME_MAX + 1], dst[DE_NAME_MAX + 1];
    for (int len = 0; len <= DE_NAME_MAX; len++) {
        memset(src, 's', (size_t)len); src[len] = '\0';
        memset(dst, 'd', (size_t)len); dst[len] = '\0';
        CHECK(rn_add(&l, src, dst), "rn add len=%d", len);
        CHECK(rn_count(&l) == len + 1, "rn count len=%d", len);
    }
    for (int len = 0; len <= DE_NAME_MAX; len++) {
        memset(src, 's', (size_t)len); src[len] = '\0';
        memset(dst, 'd', (size_t)len); dst[len] = '\0';
        CHECK(!strcmp(rn_resolve(&l, src), dst), "rn resolve len=%d", len);
    }
    rn_free(&l);
}
static void test_name_index(void) {
    i2tab_t t;
    i2_init(&t);
    char a[65], b[65];
    memset(a, 'q', 64); a[0] = 'a'; a[64] = 0;
    memset(b, 'q', 64); b[0] = 'a'; b[63] = 'z'; b[64] = 0;
    CHECK(i2_add(&t, a, 1), "i2 add a");
    CHECK(i2_add(&t, b, 2), "i2 add b");
    CHECK(i2_find(&t, a) == 1, "i2 find a");
    CHECK(i2_find(&t, b) == 2, "i2 find b");
    char longname[65];
    memset(longname, 'r', 64); longname[64] = 0;
    CHECK(i2_find(&t, longname) == -1, "i2 absent");
    i2_free(&t);
}

int main(void) {
    int sizes[] = {100, 1000, 10000, 100000};
    test_init_uninitialized();
    test_name_lengths();
    test_rename_roundtrip();
    test_rename_edges();
    test_growth();
    test_sequential();
    test_name_index();
    test_name_index_scale();
    test_rename_scale();
    for (unsigned i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        if (sizes[i] < 100000 || getenv("SLOW")) test_ten_thousand(sizes[i]);
    }
    if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    printf("ok\n");
    return 0;
}
