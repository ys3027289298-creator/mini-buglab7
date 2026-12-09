#ifndef IOPRIO_H
#define IOPRIO_H

/*
 * IO 优先级核心：类别（class）0..3，级别（level）0..7。
 *
 * 语义与 Linux ioprio 一致的方向：同一类别内 level 越小优先级越高
 * （level 0 最高，level 7 最低）。权重越大，调度越优先。
 *
 * 权重映射（linear 方案，与 ioprio_system/priocore.py 逐值一致，
 * 并由 acceptance/run_acceptance.sh 的 C dump 交叉比对）：
 *
 *     weight(cls, level) = cls * 8 + (8 - level)
 *
 * 取值范围 1..32：四个类别各占一个 8 档带，32 个 (cls,level) 权重
 * 两两不同；cls=1 时 level 0..7 的权重依次为
 * 16,15,14,13,12,11,10,9。
 *
 * 非法入参（cls 不在 0..3 或 level 不在 0..7，例如 level=8）一律
 * 拒绝：ioprio_valid 返回 0，ioprio_weight 返回 -1（IOPRIO_WEIGHT_INVALID），
 * 绝不返回一个“看起来成功”的权重。
 */

#define IOPRIO_CLS_MIN   0
#define IOPRIO_CLS_MAX   3
#define IOPRIO_LEVEL_MIN 0
#define IOPRIO_LEVEL_MAX 7
#define IOPRIO_LEVELS    8

#define IOPRIO_WEIGHT_INVALID (-1)

/* 校验类别/级别是否合法。合法返回 1，否则返回 0。 */
int ioprio_valid(int cls, int level);

/*
 * 计算档位权重。合法时返回 1..32 的正权重（越大越优先）；
 * 非法入参返回 IOPRIO_WEIGHT_INVALID(-1)。
 */
int ioprio_weight(int cls, int level);

/*
 * 带错误码的解析入口：成功返回 0 并把权重写入 *weight；
 * 非法入参返回 -1 且不修改 *weight。供服务端设置接口使用。
 */
int ioprio_resolve(int cls, int level, int *weight);

#endif /* IOPRIO_H */
