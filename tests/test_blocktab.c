#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "blocktab.h"

static int fails;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s\n", msg); fails++; } \
                              else printf("ok: %s\n", msg); } while (0)

int main(void) {
    char dir[] = "/tmp/test_blocktab_XXXXXX";
    if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
    char path[256];
    snprintf(path, sizeof(path), "%s/bt.db", dir);

    blocktab_t bt;
    CHECK(bt_create(path, 1000, 64, &bt) == 0, "create block table");
    CHECK(bt_mark_dirty(&bt, 7) == 0, "mark 7 dirty");
    CHECK(bt_mark_dirty(&bt, 7) == 0, "mark 7 again (idempotent)");
    CHECK(bt_mark_dirty(&bt, 999) == 0, "mark 999 dirty");
    CHECK(bt_mark_dirty(&bt, 1000) == -1, "mark 1000 rejected (out of range)");
    CHECK(bt_dirty_count(&bt) == 2, "dirty count is 2 after dedup");

    bt_info_t info;
    bt_info(&bt, 7, &info);
    CHECK(info.dirty == 1 && info.id == 7, "row 7 dirty");
    bt_info(&bt, 8, &info);
    CHECK(info.dirty == 0, "row 8 clean");

    uint32_t ids[] = {7, 999};
    CHECK(bt_apply_flush(&bt, ids, 2, 42) == 0, "flush apply");
    CHECK(bt_dirty_count(&bt) == 0, "dirty count zero after flush");
    bt_info(&bt, 999, &info);
    CHECK(info.seq == 42 && info.dirty == 0, "row 999 seq=42 clean");

    /* 流式枚举脏块 */
    bt_mark_dirty(&bt, 3); bt_mark_dirty(&bt, 4); bt_mark_dirty(&bt, 500);
    uint32_t got_ids[8], got = 0;
    long next = bt_list_dirty(&bt, 0, got_ids, 2, &got);
    CHECK(got == 2 && got_ids[0] == 3 && got_ids[1] == 4, "list dirty batch 1");
    CHECK(next > 0, "list dirty has continuation");
    got = 0;
    next = bt_list_dirty(&bt, (uint32_t)next, got_ids, 8, &got);
    int found500 = 0;
    for (uint32_t i = 0; i < got; i++) if (got_ids[i] == 500) found500 = 1;
    CHECK(found500, "list dirty batch 2 contains 500");
    CHECK((uint32_t)next == 1000, "list dirty reaches end");

    bt_close(&bt);

    /* 重开持久化 */
    blocktab_t bt2;
    CHECK(bt_open(path, &bt2) == 0, "reopen block table");
    CHECK(bt2.nblocks == 1000 && bt2.block_size == 64, "metadata persisted");
    CHECK(bt_dirty_count(&bt2) == 3, "dirty column persisted across reopen");
    bt_close(&bt2);

    char cmd[320];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", dir);
    if (system(cmd)) { /* ignore */ }
    printf(fails ? "blocktab: %d FAILURE(S)\n" : "blocktab: all passed\n", fails);
    return fails ? 1 : 0;
}
