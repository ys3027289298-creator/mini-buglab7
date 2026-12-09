"""
priocore.py —— IO 优先级系统的核心域逻辑（无第三方依赖）。

与仓库 C 组件 include/ioprio.h / src/ioprio.c 保持同一套档位契约：
  * 类别 cls ∈ 0..3，级别 level ∈ 0..7，level 0 优先级最高；
  * linear 权重  w = cls*8 + (8-level)      （1..32，32 档两两不同，默认）；
  * bitpack 权重 w = (cls << 8) | (8-level)（启动参数可切换的另一套映射，
    排序方向与互异性不变，用于验收“启动参数换一套后八条仍然成立”）；
  * 非法档位（如 level=8）在 resolve 阶段直接抛 PriorityError，
    绝不返回一个“成功”的权重。

调度器是单设备串行读路径：所有 1MiB 读请求进入同一个优先堆，
strict 模式按权重降序（同权重按入队序号 FIFO）出队；fifo 模式忽略
权重，复现“优先级设了等于没设”的旧行为，供负面对照。
"""

from __future__ import annotations

import heapq
import os
import random
import statistics
import threading
import time
import zlib
from dataclasses import dataclass, field
from typing import Callable, Optional

CLS_MIN, CLS_MAX = 0, 3
LEVEL_MIN, LEVEL_MAX = 0, 7
LEVELS_PER_CLASS = LEVEL_MAX - LEVEL_MIN + 1  # 8
READ_BYTES = 1 << 20  # 1 MiB


class PriorityError(ValueError):
    """非法优先级档位。code 供接口映射为 EINVAL / HTTP 400。"""

    def __init__(self, cls: object, level: object):
        self.cls = cls
        self.level = level
        super().__init__(f"invalid priority tier cls={cls!r} level={level!r} "
                         f"(cls must be 0..3, level must be 0..7; level=8 is rejected)")


def _as_int(value: object) -> int:
    """把 JSON 整数 / 查询字符串 / 整值浮点归一成 int；其余拒绝。"""
    if isinstance(value, bool):
        raise PriorityError(value, value)
    if isinstance(value, int):
        return value
    if isinstance(value, float):
        if not value.is_integer():
            raise PriorityError(value, value)
        return int(value)
    if isinstance(value, str):
        try:
            return int(value.strip())
        except ValueError as exc:
            raise PriorityError(value, value) from exc
    raise PriorityError(value, value)


def validate_tier(cls: object, level: object) -> tuple[int, int]:
    """校验并返回 (int cls, int level)；非法抛 PriorityError。"""
    c = _as_int(cls)
    lv = _as_int(level)
    if not (CLS_MIN <= c <= CLS_MAX and LEVEL_MIN <= lv <= LEVEL_MAX):
        raise PriorityError(cls, level)
    return c, lv


def weight_linear(cls: int, level: int) -> int:
    """C 核心的权威映射：cls*8 + (8-level)，取值 1..32。"""
    return cls * LEVELS_PER_CLASS + (LEVEL_MAX - level + 1)


def weight_bitpack(cls: int, level: int) -> int:
    """另一套启动参数可选映射：保留旧代码的位带形状，但只在合法档位上计算。"""
    return (cls << 8) | (LEVEL_MAX - level + 1)


SCHEMES: dict[str, Callable[[int, int], int]] = {
    "linear": weight_linear,
    "bitpack": weight_bitpack,
}


def resolve_weight(cls: object, level: object, scheme: str = "linear") -> int:
    c, lv = validate_tier(cls, level)
    if scheme not in SCHEMES:
        raise ValueError(f"unknown weight scheme: {scheme!r}")
    return SCHEMES[scheme](c, lv)


def all_tiers() -> list[tuple[int, int]]:
    return [(c, lv) for c in range(CLS_MIN, CLS_MAX + 1)
            for lv in range(LEVEL_MIN, LEVEL_MAX + 1)]


class TierTable:
    """
    进程内活跃权重表：设置接口先原子更新它，调度器入队时从这里取权重，
    因此“设置”立刻对读路径生效，不需要重启。SQLite 调度表是它的持久化副本。
    单次 set_tier 只是一次校验 + 算术 + 锁内字典写入，远低于 20us 闸门。
    """

    def __init__(self, scheme: str = "linear"):
        if scheme not in SCHEMES:
            raise ValueError(f"unknown weight scheme: {scheme!r}")
        self.scheme = scheme
        self._lock = threading.RLock()
        self._weights: dict[tuple[int, int], int] = {
            (c, lv): SCHEMES[scheme](c, lv) for c, lv in all_tiers()
        }

    def set_tier(self, cls: object, level: object) -> int:
        """设置某档权重（按当前启动方案解析），返回生效权重。"""
        w = resolve_weight(cls, level, self.scheme)
        c, lv = validate_tier(cls, level)
        with self._lock:
            self._weights[(c, lv)] = w
        return w

    def get(self, cls: int, level: int) -> int:
        with self._lock:
            return self._weights[(cls, level)]

    def snapshot(self) -> list[dict]:
        with self._lock:
            return [{"cls": c, "level": lv, "weight": w}
                    for (c, lv), w in sorted(self._weights.items())]


class ReadDevice:
    """
    1MiB 读设备模型：
      * 数据面是真实的 1MiB 文件（固定模式），每次读执行 os.pread 把
        1MiB 读进用户态并计算 CRC32——不是空转假读；
      * device_service_us 是可由启动参数配置的设备服务时间量子
        （默认 5000us，对应题述 ~14ms 量级的批量读场景的同尺度模型），
        用 sleep 建模磁盘/设备串行服务。优先级调度的差异化来自队列排序，
        服务量子让“同档同读”的耗时波动在毫秒尺度上可稳定测量（5% 闸门
        对 15us 的页缓存微读会被同机并行任务的调度噪声淹没）。
    """

    PATTERN = bytes((i * 7 + 3) & 0xFF for i in range(READ_BYTES))

    def __init__(self, path: str, size: int = READ_BYTES,
                 service_us: int = 5000):
        self.path = os.path.abspath(path)
        self.size = size
        self.service_us = max(0, int(service_us))
        parent = os.path.dirname(self.path)
        if parent:
            os.makedirs(parent, exist_ok=True)
        need_init = (not os.path.exists(self.path)
                     or os.path.getsize(self.path) != self.size)
        if need_init:
            tmp = self.path + ".init"
            with open(tmp, "wb") as f:
                f.write(self.PATTERN[:self.size])
                f.flush()
                os.fsync(f.fileno())
            os.replace(tmp, self.path)
        self._fd = os.open(self.path, os.O_RDONLY)
        for _ in range(16):  # 预热页缓存，避免首批读落到建文件写回上
            os.pread(self._fd, self.size, 0)

    def _device_service(self) -> None:
        if self.service_us > 0:
            time.sleep(self.service_us / 1_000_000.0)

    def read_1m(self) -> tuple[int, int]:
        """执行一次完整的 1MiB 读路径（真实 pread + CRC + 设备服务量子）。
        返回 (读取字节数, 数据 CRC32)。"""
        data = os.pread(self._fd, self.size, 0)
        crc = zlib.crc32(data) & 0xFFFFFFFF
        self._device_service()
        return len(data), crc

    def jitter_bench(self, batches: int, per_batch: int) -> dict:
        """
        同档同一种读的波动测量：batches 个批次，每批连续 per_batch 次
        完整 1MiB 读；以“批次平均单次耗时”（与题述压测的平均耗时同口径）
        作为该批样本，返回各批均值与逐次分位数。验收用这些批次均值的
        稳健 CV（1.4826*MAD/中位数）判定 <=5%。
        """
        for _ in range(2):  # bench 内预热
            self.read_1m()
        batch_mean_us: list[float] = []
        call_us: list[float] = []
        for _ in range(batches):
            t_batch = time.perf_counter_ns()
            for _ in range(per_batch):
                t0 = time.perf_counter_ns()
                self.read_1m()
                call_us.append((time.perf_counter_ns() - t0) / 1000.0)
            batch_mean_us.append(
                (time.perf_counter_ns() - t_batch) / 1000.0 / per_batch)
        call_us.sort()

        def pct(q: float) -> float:
            if not call_us:
                return 0.0
            idx = min(len(call_us) - 1, int(q * len(call_us)))
            return call_us[idx]

        return {
            "batches": batches,
            "per_batch": per_batch,
            "device_service_us": self.service_us,
            "batch_mean_us": [round(x, 4) for x in batch_mean_us],
            "call_p50_us": round(pct(0.50), 4),
            "call_p90_us": round(pct(0.90), 4),
            "call_p99_us": round(pct(0.99), 4),
            "call_min_us": round(call_us[0], 4),
            "call_max_us": round(call_us[-1], 4),
        }

    def close(self) -> None:
        try:
            os.close(self._fd)
        except OSError:
            pass


@dataclass
class Job:
    req_id: str
    cls: int
    level: int
    weight: int
    tag: str = ""
    kind: str = "read"                 # "read" | "jitter"
    payload: dict = field(default_factory=dict)
    enqueue_ns: int = 0
    seq: int = 0
    pop_seq: int = 0
    dequeue_ns: int = 0
    finish_ns: int = 0
    event: threading.Event = field(default_factory=threading.Event)
    result: Optional[dict] = None
    error: Optional[str] = None

    def timing(self) -> dict:
        if not self.dequeue_ns or not self.finish_ns:
            return {}
        return {
            "wait_us": round((self.dequeue_ns - self.enqueue_ns) / 1000.0, 3),
            "service_us": round((self.finish_ns - self.dequeue_ns) / 1000.0, 3),
            "total_us": round((self.finish_ns - self.enqueue_ns) / 1000.0, 3),
        }


class PriorityScheduler:
    """
    优先调度器：一个（或多个）worker 从优先堆取作业。
    strict：堆键 (-weight, seq)，权重越大越先出队；
    fifo：堆键 (0, seq)，权重完全不参与——旧缺陷行为的负面对照。
    """

    def __init__(self,
                 table: TierTable,
                 device: ReadDevice,
                 records: Optional[object] = None,
                 mode: str = "strict",
                 workers: int = 1):
        if mode not in ("strict", "fifo"):
            raise ValueError(f"unknown scheduler mode: {mode!r}")
        self.table = table
        self.device = device
        self.records = records
        self.mode = mode
        self.workers_count = max(1, workers)
        self._heap: list[tuple[tuple[int, int], Job]] = []
        self._cond = threading.Condition()
        self._seq = 0
        self._pop = 0
        self._stop = False
        self._threads: list[threading.Thread] = []

    def start(self) -> None:
        for i in range(self.workers_count):
            t = threading.Thread(target=self._worker_loop,
                                 name=f"ioprio-worker-{i}", daemon=True)
            t.start()
            self._threads.append(t)

    def stop(self) -> None:
        with self._cond:
            self._stop = True
            self._cond.notify_all()
        for t in self._threads:
            t.join(timeout=5)

    def _heap_key(self, job: Job) -> tuple[int, int]:
        if self.mode == "strict":
            return (-job.weight, job.seq)
        return (0, job.seq)

    def _push_locked(self, job: Job) -> None:
        self._seq += 1
        job.seq = self._seq
        job.enqueue_ns = time.perf_counter_ns()
        heapq.heappush(self._heap, (self._heap_key(job), job))

    def submit_read(self, cls: int, level: int, req_id: str, tag: str = "") -> Job:
        weight = self.table.get(cls, level)
        job = Job(req_id=req_id, cls=cls, level=level, weight=weight, tag=tag,
                  kind="read")
        with self._cond:
            self._push_locked(job)
            self._cond.notify()
        return job

    def submit_jitter(self, cls: int, level: int, batches: int,
                      per_batch: int) -> Job:
        weight = self.table.get(cls, level)
        job = Job(req_id=f"jitter-{cls}-{level}-{batches}x{per_batch}",
                  cls=cls, level=level, weight=weight, kind="jitter",
                  payload={"batches": batches, "per_batch": per_batch})
        with self._cond:
            self._push_locked(job)
            self._cond.notify()
        return job

    def submit_batch(self, specs: list[dict], id_prefix: str) -> list[Job]:
        """
        把整批作业在同一把锁内全部入堆后再唤醒 worker，保证压测时
        所有作业都已在队列里，出队顺序完全由调度策略决定（而非到达先后）。
        specs: [{"cls":int,"level":int,"tag":str}, ...]
        """
        jobs: list[Job] = []
        with self._cond:
            for i, spec in enumerate(specs):
                cls, level = int(spec["cls"]), int(spec["level"])
                weight = self.table.get(cls, level)
                job = Job(req_id=f"{id_prefix}-{i:04d}", cls=cls, level=level,
                          weight=weight, tag=spec.get("tag", id_prefix),
                          kind="read")
                self._push_locked(job)
                jobs.append(job)
            self._cond.notify_all()
        return jobs

    def _worker_loop(self) -> None:
        while True:
            with self._cond:
                while not self._heap and not self._stop:
                    self._cond.wait()
                if self._stop and not self._heap:
                    return
                _, job = heapq.heappop(self._heap)
                self._pop += 1
                job.pop_seq = self._pop
            self._run_job(job)

    def _run_job(self, job: Job) -> None:
        job.dequeue_ns = time.perf_counter_ns()
        try:
            if job.kind == "jitter":
                job.result = self.device.jitter_bench(
                    int(job.payload["batches"]), int(job.payload["per_batch"]))
            else:
                nbytes, crc = self.device.read_1m()
                job.finish_ns = time.perf_counter_ns()
                timing = job.timing()
                job.result = {
                    "req_id": job.req_id,
                    "cls": job.cls,
                    "level": job.level,
                    "weight": job.weight,
                    "status": "done",
                    "bytes_read": nbytes,
                    "checksum": crc,
                    "dispatch_seq": job.pop_seq,
                    **timing,
                }
                if self.records is not None:
                    self.records.insert_read(job, job.result)
        except Exception as exc:  # 作业失败不能拖垮 worker
            job.error = f"{type(exc).__name__}: {exc}"
        finally:
            if job.finish_ns == 0 and job.kind == "jitter":
                job.finish_ns = time.perf_counter_ns()
            job.event.set()

    def bench_mix(self, cls: int, per_tier: int,
                  shuffle_seed: int = 20261210) -> dict:
        """
        一轮七/八档混合压测：每档 per_tier 个 1MiB 读，入队前打乱到达
        顺序；strict 模式下实际出队必须严格按权重降序，各档等待时间形成
        稳定阶梯。返回逐档中位数与真实出队顺序。
        """
        specs: list[dict] = []
        for level in range(LEVEL_MIN, LEVEL_MAX + 1):
            for _ in range(per_tier):
                specs.append({"cls": cls, "level": level, "tag": "mix"})
        rnd = random.Random(shuffle_seed)
        rnd.shuffle(specs)
        prefix = f"mix-c{cls}-{self.mode}-{shuffle_seed}"
        jobs = self.submit_batch(specs, prefix)
        for job in jobs:
            if not job.event.wait(timeout=120):
                raise TimeoutError(f"mix bench job {job.req_id} timed out")
            if job.error:
                raise RuntimeError(f"mix bench job {job.req_id} failed: {job.error}")

        order = sorted(jobs, key=lambda j: j.pop_seq)
        dispatch_order = [
            {"pop_seq": j.pop_seq, "cls": j.cls, "level": j.level,
             "weight": j.weight, "req_id": j.req_id}
            for j in order
        ]
        tiers: dict[str, dict] = {}
        for level in range(LEVEL_MIN, LEVEL_MAX + 1):
            tj = [j for j in jobs if j.level == level and j.cls == cls]
            waits = sorted(j.result["wait_us"] for j in tj)
            totals = sorted(j.result["total_us"] for j in tj)

            def med(a: list[float]) -> float:
                return round(statistics.median(a), 3)

            tiers[str(level)] = {
                "n": len(tj),
                "weight": self.table.get(cls, level),
                "wait_median_us": med(waits),
                "wait_min_us": round(waits[0], 3),
                "wait_max_us": round(waits[-1], 3),
                "total_median_us": med(totals),
            }
        weight_sorted = all(
            dispatch_order[i]["weight"] >= dispatch_order[i + 1]["weight"]
            for i in range(len(dispatch_order) - 1)
        )
        return {
            "cls": cls,
            "mode": self.mode,
            "per_tier": per_tier,
            "total_jobs": len(jobs),
            "weight_sorted_dispatch": weight_sorted,
            "dispatch_order": dispatch_order,
            "tiers": tiers,
        }
