/*
 * old_ioprio_shim.c —— 仅用于负面对照构建。
 *
 * 修复前的 ioprio 组件只有 ioprio_weight / ioprio_valid 两个接口，
 * 没有 ioprio_resolve。为了让同一份 tests/test_ioprio.c 门套件能链接
 * 到 acceptance/old_ioprio_buggy.c（修复前权重实现）上运行，这里按
 * 旧接口的实际行为补一个 resolve 包装：旧实现对任何入参都返回“成功”
 * （不做拒绝），所以该 shim 永远返回 0 并把旧权重写回 *weight。
 * 门套件中所有“非法必须返回 -1 / 权重必须等于新映射”的断言都会因此
 * 在旧实现上失败，从而证明这套门确实抓得住原缺陷。
 */
#include <stddef.h>

#include "ioprio.h"

int ioprio_resolve(int cls, int level, int *weight) {
    int w = ioprio_weight(cls, level);
    if (weight != NULL) {
        *weight = w;
    }
    return 0;
}
