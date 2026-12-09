# ioprio_system —— 参与读路径的 IO 优先级子系统

修复仓库 C 组件 `include/ioprio.h` / `src/ioprio.c` 的优先级缺陷后，补齐任务书
描述的服务端系统层：**优先级真实参与 1MiB 读路径调度、权重落 SQLite 调度表、
前端按接口显示每个请求的档位、调度记录分库另存一份、启动参数可换一套**。

仅需 Python 3.10+ 标准库 + sqlite3（无需 pip 安装、无需外网）。

```
调用方/前端 ──HTTP──> server.py（ThreadingHTTPServer）
                        │  POST /api/priority/set {cls,level}
                        │    校验 cls 0..3 / level 0..7（level=8 → 400 EINVAL）
                        │    TierTable 原子更新（立即生效，无需重启）
                        │    └─> SQLite 权重调度表 priority.db : sched_weights
                        │
                        │  POST /api/read {cls,level}（1MiB 读）
                        ▼
                 PriorityScheduler 优先堆（strict：权重降序，同权 FIFO）
                        │  单 worker 串行执行：真实 os.pread 1MiB + CRC32
                        │  + 可配置设备服务量子 device_service_us
                        ▼
                 RecordStore 独立库 sched_records.db : sched_records
                        └─ 同步追加 sched_records.jsonl（另一份副本）
                        │
                        ▼
        static/index.html 轮询 /api/records /api/stats /api/priority/weights
                  按接口渲染每个请求的 类别/级别 档位徽标、权重与耗时
```

## 权重契约（C 与 Python 逐值一致）

| 方案 | 公式 | cls=1, level 0..7 的权重 |
|---|---|---|
| `linear`（默认，与 C 核心一致） | `cls*8 + (8-level)` | 16,15,14,13,12,11,10,9 |
| `bitpack`（另一套启动参数） | `(cls<<8) \| (8-level)`，仅合法档位 | 264,263,…,257 |

四个类别 × 八个级别共 32 档权重两两不同；同一类别内 level 越小优先级越高；
非法档位（level=8、cls 越界等）在 C 侧返回 `-1`、在 HTTP 侧返回 400，
绝不返回“成功”的权重。`acceptance/run_acceptance.sh` 用 C 门的 `dump`
输出与运行中服务的 `/api/priority/weights` 逐值交叉比对。

## 运行

一键冒烟（起服务 → 全部门客户端校验 → 关服务）：

```bash
bash ioprio_system/run_smoke.sh                 # 默认 127.0.0.1:18092
IOPRIO_PORT=18721 bash ioprio_system/run_smoke.sh
```

手动分步：

```bash
cd ioprio_system
python3 server.py --config config/default.conf          # 默认参数
python3 server.py --config config/alt_boot.conf          # 另一套启动参数（bitpack/2ms/独立库）
python3 verify.py --base-url http://127.0.0.1:18092 \
  --weight-db data/priority.db \
  --records-db data/sched_records.db \
  --jsonl data/sched_records.jsonl \
  --c-dump ../build/accept/ioprio_gate_o2
# 浏览器打开 http://127.0.0.1:18092/
```

启动参数优先级：**命令行 > 环境变量 `IOPRIO_*` > `--config` 文件 > 内置默认**。
常用参数：`--host --port --scheme {linear,bitpack} --sched-mode {strict,fifo}`
（`fifo` 是忽略权重的旧行为，仅用于负面对照）、`--workers`、
`--device-service-us`、`--data-file`、`--weight-db`、`--records-db`、
`--records-jsonl`、`--jitter-batches`、`--jitter-per-batch`、`--mix-per-tier`。

> 回环压测若环境有 HTTP 代理，客户端已用空 `ProxyHandler` 绕过；
> 脚本也会设置 `NO_PROXY=127.0.0.1,localhost`。

## HTTP 接口

| 方法 | 路径 | 说明 |
|---|---|---|
| GET | `/` | 前端仪表盘（单文件，无外部依赖） |
| GET | `/api/health` | 存活、pid、生效 scheme/mode/设备量子 |
| GET | `/api/config` | 全部生效启动参数 |
| POST | `/api/priority/set` | `{cls,level}` 设置档位权重；非法 → 400 `EINVAL` |
| GET | `/api/priority/weight?cls=&level=` | 读单个档位当前权重 |
| GET | `/api/priority/weights` | 32 档权重全表（前端矩阵数据源） |
| POST | `/api/read` | `{cls,level,tag?}` 走优先读路径执行 1MiB 读，返回权重与等待/服务/总耗时 |
| POST | `/api/bench/mix` | `{cls,per_tier}` 全量预入队的八档混合压测，返回逐档中位数与真实出队顺序 |
| POST | `/api/bench/jitter` | `{cls,level,batches,per_batch}` 同档同读批次平均耗时样本（5% 波动门） |
| GET | `/api/records?limit=&cls=&level=&tag=` | 调度记录（含 rejected 留痕） |
| GET | `/api/stats` | 按档位聚合的计数与耗时中位数（前端柱状图） |

## 两份存储

- **权重调度表** `<weight-db>`（默认 `data/priority.db`）：表 `sched_weights`
  主键 `(cls,level)`，列 `weight/scheme/updated_at_ns`；启动时写入整套 32 档，
  每次 set 做 upsert。门 7 的一万次设置可直接 SQL 核对。
- **调度记录另存一份** `<records-db>`（默认 `data/sched_records.db`，
  与权重库是不同文件）：表 `sched_records` 记录每个请求的 `req_id/tag/
  cls/level/weight/status/dispatch_seq/enqueue/dequeue/finish 时间戳/
  wait/service/total_us/bytes/checksum/reason`；非法档位以 `status='rejected'`
  留痕。可选 `<records-jsonl>` 逐行 JSON 副本，行数与表一致。

## 八道门与代码位置

| 任务书条件 | 权威证据 |
|---|---|
| 1 级别 0..7 权重互不相同 | C 门 G1（`tests/test_ioprio.c`）+ `verify.py` G1/G4 矩阵 + record_1/3/5/6 |
| 2 级别 8 必须拒绝 | C 门 G2 + verify G2（HTTP 400、库中无非法行、rejected 留痕）+ 负面对照 record_8 |
| 3 同档同读波动 ≤5% | `verify.py` G3（cls=1 八档，批次平均耗时稳健 CV）record_5/6 |
| 4 类别 0..3 各满足前三 | `verify.py` G4（32 档互异 + 全类拒绝 + 32 档波动）record_5/6 |
| 5 单次设置 ≤20us | C `perf` 记录 record_2（-O2 中位 ~ns）+ verify G5 Python 核心（~0.5us） |
| 6 设置立即生效不重启 | verify G6：set 后同进程读请求携带新权重、pid 前后不变、记录可查 |
| 7 一万次设置读回一致 | C 门 G7（10000 次序列）+ verify G7（10000 次 keep-alive HTTP set + API + SQLite 三方核对） |
| 8 换一套启动参数前七条仍成立 | `acceptance/run_acceptance.sh` record_6：`alt_boot.conf`（bitpack/2ms/独立库/不同批次）跑同一套 full |
| 缺陷修复：七档不再同速 | verify G-DIFF：192 作业严格按权重出队，各档等待中位数单调阶梯，L7/L0 通常 8–20×；record_7 fifo 负面对照证明门能抓住“优先级空转” |
| 架构：服务端读路径/DB 表/前端档位/记录另存 | verify ARCH-* 一组检查（页面标记、API、分库表名、记录一致性、JSONL 行数） |

完整一键验收与实测记录：`../acceptance/run_acceptance.sh`，
记录在 `../artifacts/acceptance/record_*.txt`。
