#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "objstore.h"

static int fails;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s\n", msg); fails++; } \
                              else printf("ok: %s\n", msg); } while (0)

int main(void) {
    char dir[] = "/tmp/test_objstore_XXXXXX";
    if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }

    objstore_t os;
    CHECK(os_open(dir, &os) == 0, "open object store");

    const char *payload = "flush-record-payload";
    CHECK(os_put(&os, "flush-0000000001", payload, strlen(payload)) == 0, "put object 1");
    CHECK(os_put(&os, "flush-0000000002", payload, strlen(payload)) == 0, "put object 2");
    CHECK(os_put(&os, "flush-0000000001", "x", 1) == -1, "duplicate key rejected");
    CHECK(os_put(&os, "../escape", "x", 1) == -1, "path traversal rejected");
    CHECK(os_put(&os, "a/b", "x", 1) == -1, "slash in key rejected");

    char buf[128];
    size_t len = 0;
    CHECK(os_get(&os, "flush-0000000001", buf, sizeof(buf), &len) == 0, "get object 1");
    CHECK(len == strlen(payload) && memcmp(buf, payload, len) == 0, "object content matches");
    CHECK(os_get(&os, "missing", buf, sizeof(buf), &len) == -1, "missing object fails");
    CHECK(os_get(&os, "flush-0000000001", buf, 4, &len) == -1, "small buffer rejected");

    char keys[16][64];
    int n = os_list(&os, keys, 16);
    CHECK(n == 2 && strcmp(keys[0], "flush-0000000001") == 0
                 && strcmp(keys[1], "flush-0000000002") == 0, "list sorted objects");

    os_close(&os);
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", dir);
    if (system(cmd)) { /* ignore */ }
    printf(fails ? "objstore: %d FAILURE(S)\n" : "objstore: all passed\n", fails);
    return fails ? 1 : 0;
}
