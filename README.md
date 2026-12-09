# mini-buglab7

文件系统与 IO 组件，缺陷在运行时暴露。

```bash
make run          # 构建并运行全部 20 个组件的测试（默认 MODE=asan）
make              # 仅构建全部测试
make MODE=plain run   # 无消毒、-O0 构建运行
```

## ioprio：IO 优先级（本次任务）

`include/ioprio.h` / `src/ioprio.c` 修复了“优先级设了等于没设”：

- 权重映射改为 `weight(cls,level) = cls*8 + (8-level)`，
  类别 0..3 × 级别 0..7 共 32 档权重两两不同、级别 0 最高；
- 级别 8 及一切越界入参一律拒绝（`ioprio_valid` 返回 0、
  `ioprio_weight` 返回 -1、`ioprio_resolve` 返回 -1），
  消除旧实现 level=8 返回 256、负 cls 有符号左移 UB 的问题；
- `tests/test_ioprio.c` 是 168 项断言的八道门 C 套件
  （`verdict=PASS/FAIL`，支持 `perf` 计时与 `dump` 权重导出）。

任务书要求的服务端系统层在 `ioprio_system/`（Python 标准库 + SQLite）：
权重优先堆参与 1MiB 读路径调度、权重落 `sched_weights` 调度表、
调度记录分库 `sched_records.db` + JSONL 另存、单文件前端按接口显示
每个请求的档位、启动参数可整套更换（含 bitpack 映射 / 设备量子 /
独立库路径）。详见 `ioprio_system/README.md`。

一键八道门验收（C O2/ASan 计时与断言、默认参数与另一套启动参数的
端到端全门、C 与系统两层负面对照、Makefile 回归，记录写入
`artifacts/acceptance/`）：

```bash
bash acceptance/run_acceptance.sh
```

验收方法与每条门的证据对应见 `acceptance/README.md`。
