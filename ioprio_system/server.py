#!/usr/bin/env python3
"""
server.py —— IO 优先级服务端（仅 Python 3.10+ 标准库 + sqlite3）。

读路径：HTTP /api/read -> PriorityScheduler 优先堆 -> 单 worker 执行
1MiB pread -> 调度记录落独立 SQLite（并追加 JSONL）。
权重：/api/priority/set 校验 (cls,level)（level=8 直接 400 拒绝）->
TierTable 立即生效 -> sched_weights 调度表 upsert。
前端：GET / 返回 static/index.html，按接口显示每个请求的档位。

启动参数优先级：命令行 > 环境变量 IOPRIO_* > --config 文件 > 内置默认。
例：
  python3 server.py --config config/default.conf
  IOPRIO_PORT=18092 python3 server.py --scheme bitpack --port 18097
"""

from __future__ import annotations

import argparse
import configparser
import json
import os
import signal
import socket
import sys
import threading
import time
import uuid
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

sys.path.insert(0, str(Path(__file__).resolve().parent))

import priocore  # noqa: E402
from store import JsonlSink, RecordStore, WeightDB  # noqa: E402

HERE = Path(__file__).resolve().parent
STATIC_INDEX = HERE / "static" / "index.html"

DEFAULTS = {
    "host": "127.0.0.1",
    "port": 18092,
    "scheme": "linear",            # linear | bitpack
    "sched_mode": "strict",        # strict | fifo(fifo=旧的无优先级行为，负面对照)
    "workers": 1,
    "device_service_us": 5000,    # 1MiB 读的设备服务时间量子（模型，毫秒尺度）
    "data_file": str(HERE / "data" / "io_1m.bin"),
    "weight_db": str(HERE / "data" / "priority.db"),
    "records_db": str(HERE / "data" / "sched_records.db"),
    "records_jsonl": str(HERE / "data" / "sched_records.jsonl"),
    "jitter_batches": 12,
    "jitter_per_batch": 8,
    "mix_per_tier": 24,
}

INT_KEYS = {"port", "workers", "device_service_us", "jitter_batches",
            "jitter_per_batch", "mix_per_tier"}
ENV_MAP = {
    "host": "IOPRIO_HOST", "port": "IOPRIO_PORT", "scheme": "IOPRIO_SCHEME",
    "sched_mode": "IOPRIO_SCHED_MODE", "workers": "IOPRIO_WORKERS",
    "device_service_us": "IOPRIO_DEVICE_SERVICE_US",
    "data_file": "IOPRIO_DATA_FILE", "weight_db": "IOPRIO_WEIGHT_DB",
    "records_db": "IOPRIO_RECORDS_DB", "records_jsonl": "IOPRIO_RECORDS_JSONL",
    "jitter_batches": "IOPRIO_JITTER_BATCHES",
    "jitter_per_batch": "IOPRIO_JITTER_PER_BATCH",
    "mix_per_tier": "IOPRIO_MIX_PER_TIER",
}


def load_config() -> dict:
    parser = argparse.ArgumentParser(description="IOPrio priority read-path server")
    parser.add_argument("--config", help="INI 配置文件（[ioprio] 段）")
    for key in DEFAULTS:
        if key in INT_KEYS:
            parser.add_argument(f"--{key.replace('_', '-')}", dest=key, type=int,
                                default=None)
        else:
            parser.add_argument(f"--{key.replace('_', '-')}", dest=key, default=None)
    args = parser.parse_args()

    cfg = dict(DEFAULTS)

    if args.config:
        cp = configparser.ConfigParser()
        path = Path(args.config)
        if not path.is_absolute():
            path = Path.cwd() / path
        if not path.exists():
            raise SystemExit(f"config file not found: {path}")
        cp.read(path, encoding="utf-8")
        if cp.has_section("ioprio"):
            for key in DEFAULTS:
                if cp.has_option("ioprio", key):
                    val = cp.get("ioprio", key)
                    cfg[key] = int(val) if key in INT_KEYS else val

    for key, env in ENV_MAP.items():
        if os.environ.get(env) is not None:
            val = os.environ[env]
            cfg[key] = int(val) if key in INT_KEYS else val

    for key in DEFAULTS:
        cli_val = getattr(args, key, None)
        if cli_val is not None:
            cfg[key] = cli_val

    if cfg["scheme"] not in priocore.SCHEMES:
        raise SystemExit(f"bad scheme {cfg['scheme']!r}")
    if cfg["sched_mode"] not in ("strict", "fifo"):
        raise SystemExit(f"bad sched_mode {cfg['sched_mode']!r}")
    cfg["workers"] = max(1, int(cfg["workers"]))
    cfg["device_service_us"] = max(0, min(60000, int(cfg["device_service_us"])))
    cfg["jitter_batches"] = max(1, min(64, int(cfg["jitter_batches"])))
    cfg["jitter_per_batch"] = max(1, min(512, int(cfg["jitter_per_batch"])))
    cfg["mix_per_tier"] = max(1, min(64, int(cfg["mix_per_tier"])))
    return cfg


class Ctx:
    def __init__(self, cfg: dict):
        self.cfg = cfg
        self.started_ns = time.time_ns()
        self.table = priocore.TierTable(cfg["scheme"])
        self.weight_db = WeightDB(cfg["weight_db"], cfg["scheme"])
        # 启动即把整套 32 档权重写入调度表，保证“权重记录落数据库”。
        self.weight_db.upsert_many(
            [(w["cls"], w["level"], w["weight"]) for w in self.table.snapshot()]
        )
        self.jsonl = JsonlSink(cfg["records_jsonl"] or None)
        self.records = RecordStore(cfg["records_db"], self.jsonl)
        self.device = priocore.ReadDevice(
            cfg["data_file"], service_us=cfg["device_service_us"])
        self.scheduler = priocore.PriorityScheduler(
            self.table, self.device, self.records,
            mode=cfg["sched_mode"], workers=cfg["workers"],
        )
        self.scheduler.start()


def make_handler(ctx: Ctx) -> type[BaseHTTPRequestHandler]:
    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"
        server_version = "IOPrioServer/1.0"

        def setup(self) -> None:
            super().setup()
            # 响应由状态行/多个头/体多次 write 组成；关闭 Nagle，避免
            # 回环上与延迟 ACK 叠加出 ~40ms/请求 的 keep-alive 停顿
            # （一万次设置压测会被放大到数百秒）。
            try:
                self.connection.setsockopt(socket.IPPROTO_TCP,
                                            socket.TCP_NODELAY, 1)
            except OSError:
                pass

        # 安静的访问日志；审计轨迹在 sched_records 表 / JSONL。
        def log_message(self, fmt: str, *args) -> None:  # noqa: A003
            return

        def _send_json(self, obj: dict, status: int = 200) -> None:
            body = json.dumps(obj, ensure_ascii=False).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def _send_html(self, html: bytes, status: int = 200) -> None:
            self.send_response(status)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(html)))
            self.end_headers()
            self.wfile.write(html)

        def _read_json_body(self) -> dict:
            length = int(self.headers.get("Content-Length", 0) or 0)
            raw = self.rfile.read(length) if length > 0 else b""
            if not raw:
                return {}
            try:
                data = json.loads(raw.decode("utf-8"))
            except (json.JSONDecodeError, UnicodeDecodeError) as exc:
                raise ValueError(f"invalid JSON body: {exc}") from exc
            if not isinstance(data, dict):
                raise ValueError("JSON body must be an object")
            return data

        def _reject_tier(self, where: str, cls, level, exc: Exception) -> None:
            req_id = f"rej-{uuid.uuid4().hex[:12]}"
            try:
                ctx.records.insert_rejected(req_id, cls, level, str(exc),
                                             tag=f"rejected-{where}")
            except Exception:  # 审计失败不应掩盖拒绝本身
                pass
            self._send_json({"ok": False, "error": "EINVAL",
                             "message": str(exc), "where": where}, status=400)

        def do_GET(self) -> None:  # noqa: N802
            parsed = urlparse(self.path)
            path = parsed.path
            q = parse_qs(parsed.query)
            try:
                if path in ("/", "/index.html"):
                    if not STATIC_INDEX.exists():
                        self._send_json({"ok": False, "error": "NO_FRONTEND"}, 500)
                    else:
                        self._send_html(STATIC_INDEX.read_bytes())
                    return
                if path == "/favicon.ico":
                    self.send_response(204)
                    self.end_headers()
                    return
                if path == "/api/health":
                    self._send_json({"ok": True, "pid": os.getpid(),
                                     "started_at_ns": ctx.started_ns,
                                     "scheme": ctx.cfg["scheme"],
                                     "sched_mode": ctx.cfg["sched_mode"],
                                     "workers": ctx.cfg["workers"],
                                     "read_bytes": priocore.READ_BYTES,
                                     "device_service_us": ctx.cfg["device_service_us"]})
                    return
                if path == "/api/config":
                    self._send_json({"ok": True, "config": ctx.cfg})
                    return
                if path == "/api/priority/weights":
                    self._send_json({"ok": True, "scheme": ctx.table.scheme,
                                     "weights": ctx.table.snapshot()})
                    return
                if path == "/api/priority/weight":
                    try:
                        cls = q.get("cls", [""])[0]
                        level = q.get("level", [""])[0]
                        c, lv = priocore.validate_tier(cls, level)
                        w = ctx.table.get(c, lv)
                    except priocore.PriorityError as exc:
                        self._reject_tier("weight-get", cls, level, exc)
                        return
                    self._send_json({"ok": True, "cls": c, "level": lv, "weight": w})
                    return
                if path == "/api/records":
                    def qint(name: str, default):
                        try:
                            return int(q.get(name, [str(default)])[0])
                        except (TypeError, ValueError):
                            return default
                    limit = max(1, min(1000, qint("limit", 200)))
                    cls = q.get("cls", [None])[0]
                    level = q.get("level", [None])[0]
                    tag = q.get("tag", [None])[0]
                    rows = ctx.records.recent(
                        limit=limit,
                        cls=int(cls) if cls not in (None, "") else None,
                        level=int(level) if level not in (None, "") else None,
                        tag=tag if tag else None,
                    )
                    self._send_json({"ok": True, "records": rows})
                    return
                if path == "/api/stats":
                    self._send_json({"ok": True, "tiers": self._tier_stats()})
                    return
                self._send_json({"ok": False, "error": "NOT_FOUND", "path": path}, 404)
            except Exception as exc:  # 兜底，保证连接有响应
                self._send_json({"ok": False, "error": "INTERNAL",
                                 "message": f"{type(exc).__name__}: {exc}"}, 500)

        def _tier_stats(self) -> list[dict]:
            rows = ctx.records.all_done()
            agg: dict[tuple[int, int], dict] = {}
            for r in rows:
                key = (r["cls"], r["level"])
                a = agg.setdefault(key, {"cls": r["cls"], "level": r["level"],
                                         "weight": r["weight"], "waits": [],
                                         "totals": [], "services": []})
                if r.get("wait_us") is not None:
                    a["waits"].append(float(r["wait_us"]))
                    a["totals"].append(float(r["total_us"]))
                    a["services"].append(float(r["service_us"]))

            def med(xs):
                xs = sorted(xs)
                n = len(xs)
                return round(xs[n // 2] if n % 2 else (xs[n // 2 - 1] + xs[n // 2]) / 2, 3)

            out = []
            for a in agg.values():
                out.append({"cls": a["cls"], "level": a["level"], "weight": a["weight"],
                            "count": len(a["totals"]),
                            "wait_median_us": med(a["waits"]) if a["waits"] else None,
                            "service_median_us": med(a["services"]) if a["services"] else None,
                            "total_median_us": med(a["totals"]) if a["totals"] else None})
            return sorted(out, key=lambda x: (x["cls"], x["level"]))

        def do_POST(self) -> None:  # noqa: N802
            parsed = urlparse(self.path)
            path = parsed.path
            try:
                body = self._read_json_body()
            except ValueError as exc:
                self._send_json({"ok": False, "error": "BAD_JSON", "message": str(exc)}, 400)
                return
            try:
                if path == "/api/priority/set":
                    cls, level = body.get("cls"), body.get("level")
                    try:
                        w = ctx.table.set_tier(cls, level)
                        c, lv = priocore.validate_tier(cls, level)
                    except priocore.PriorityError as exc:
                        self._reject_tier("set", cls, level, exc)
                        return
                    ctx.weight_db.upsert(c, lv, w)
                    self._send_json({"ok": True, "cls": c, "level": lv,
                                     "weight": w, "scheme": ctx.table.scheme})
                    return

                if path == "/api/read":
                    cls, level = body.get("cls"), body.get("level")
                    tag = str(body.get("tag", "http-read"))[:64]
                    try:
                        c, lv = priocore.validate_tier(cls, level)
                    except priocore.PriorityError as exc:
                        self._reject_tier("read", cls, level, exc)
                        return
                    req_id = f"req-{uuid.uuid4().hex[:12]}"
                    job = ctx.scheduler.submit_read(c, lv, req_id, tag=tag)
                    if not job.event.wait(timeout=30):
                        self._send_json({"ok": False, "error": "TIMEOUT",
                                         "req_id": req_id}, 504)
                        return
                    if job.error:
                        self._send_json({"ok": False, "error": "READ_FAILED",
                                         "message": job.error, "req_id": req_id}, 500)
                        return
                    self._send_json({"ok": True, **job.result})
                    return

                if path == "/api/bench/jitter":
                    cls, level = body.get("cls"), body.get("level")
                    try:
                        c, lv = priocore.validate_tier(cls, level)
                    except priocore.PriorityError as exc:
                        self._reject_tier("jitter", cls, level, exc)
                        return
                    rounds = int(body.get("batches", ctx.cfg["jitter_batches"]))
                    per_round = int(body.get("per_batch", ctx.cfg["jitter_per_batch"]))
                    rounds = max(1, min(64, rounds))
                    per_round = max(1, min(512, per_round))
                    job = ctx.scheduler.submit_jitter(c, lv, rounds, per_round)
                    if not job.event.wait(timeout=300):
                        self._send_json({"ok": False, "error": "TIMEOUT"}, 504)
                        return
                    if job.error:
                        self._send_json({"ok": False, "error": "BENCH_FAILED",
                                         "message": job.error}, 500)
                        return
                    self._send_json({"ok": True, "cls": c, "level": lv,
                                     "weight": job.weight, **job.result})
                    return

                if path == "/api/bench/mix":
                    cls = body.get("cls", 1)
                    try:
                        c, _ = priocore.validate_tier(cls, 0)
                    except priocore.PriorityError as exc:
                        self._reject_tier("mix", cls, 0, exc)
                        return
                    per_tier = int(body.get("per_tier", ctx.cfg["mix_per_tier"]))
                    per_tier = max(1, min(64, per_tier))
                    report = ctx.scheduler.bench_mix(c, per_tier)
                    self._send_json({"ok": True, **report})
                    return

                self._send_json({"ok": False, "error": "NOT_FOUND", "path": path}, 404)
            except Exception as exc:  # 兜底
                self._send_json({"ok": False, "error": "INTERNAL",
                                 "message": f"{type(exc).__name__}: {exc}"}, 500)

    return Handler


def main() -> int:
    cfg = load_config()
    ctx = Ctx(cfg)
    handler_cls = make_handler(ctx)
    httpd = ThreadingHTTPServer((cfg["host"], int(cfg["port"])), handler_cls)
    actual_port = httpd.server_address[1]

    stop_event = threading.Event()

    def _signal(_signum, _frame):
        stop_event.set()

    signal.signal(signal.SIGTERM, _signal)
    signal.signal(signal.SIGINT, _signal)

    serve_thread = threading.Thread(target=httpd.serve_forever, daemon=True)
    serve_thread.start()
    print(f"IOPRIO_SERVER_READY host={cfg['host']} port={actual_port} "
          f"scheme={cfg['scheme']} mode={cfg['sched_mode']} pid={os.getpid()}",
          flush=True)
    try:
        stop_event.wait()
    finally:
        httpd.shutdown()
        httpd.server_close()
        ctx.scheduler.stop()
        ctx.weight_db.close()
        ctx.records.close()
        ctx.jsonl.close()
        ctx.device.close()
    print("IOPRIO_SERVER_STOPPED", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
