"""
store.py —— 优先级系统的两份持久化存储（职责分离）。

1. WeightDB（权重调度表，默认 priority.db）：
   表 sched_weights 记录每个 (cls, level) 档位的生效权重，是调度器
   权重的数据库底稿；设置接口每次 upsert，一万次设置后可直接 SQL 核对。

2. RecordStore（调度记录另存一份，默认 sched_records.db）：
   表 sched_records 保存每一次读请求的档位、权重、出队序号、
   入队/出队/完成时间戳与等待/服务/总耗时；被拒的非法档位也留痕
   （status='rejected'）。它与权重表是*不同的数据库文件*，
   并可同时追加一份 JSONL（sched_records.jsonl）作为另一份副本。
"""

from __future__ import annotations

import json
import os
import sqlite3
import threading
import time
from typing import Optional


def _now_ns() -> int:
    return time.time_ns()


def _connect(path: str) -> sqlite3.Connection:
    parent = os.path.dirname(os.path.abspath(path))
    os.makedirs(parent, exist_ok=True)
    conn = sqlite3.connect(path, check_same_thread=False, timeout=30)
    conn.row_factory = sqlite3.Row
    conn.execute("PRAGMA journal_mode=WAL")
    conn.execute("PRAGMA synchronous=NORMAL")
    conn.execute("PRAGMA busy_timeout=5000")
    return conn


class WeightDB:
    """权重调度表 sched_weights。"""

    def __init__(self, path: str, scheme: str):
        self.path = path
        self.scheme = scheme
        self._lock = threading.RLock()
        self._conn = _connect(path)
        with self._lock:
            self._conn.execute(
                """
                CREATE TABLE IF NOT EXISTS sched_weights (
                    cls           INTEGER NOT NULL,
                    level         INTEGER NOT NULL,
                    weight        INTEGER NOT NULL,
                    scheme        TEXT    NOT NULL,
                    updated_at_ns INTEGER NOT NULL,
                    PRIMARY KEY (cls, level)
                )
                """
            )
            self._conn.execute(
                "CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT NOT NULL)"
            )
            self._conn.execute(
                "INSERT OR REPLACE INTO meta(key, value) VALUES('weight_scheme', ?)",
                (scheme,),
            )
            self._conn.commit()

    def upsert(self, cls: int, level: int, weight: int) -> None:
        with self._lock:
            self._conn.execute(
                "INSERT INTO sched_weights(cls, level, weight, scheme, updated_at_ns) "
                "VALUES(?,?,?,?,?) "
                "ON CONFLICT(cls, level) DO UPDATE SET weight=excluded.weight, "
                "scheme=excluded.scheme, updated_at_ns=excluded.updated_at_ns",
                (cls, level, weight, self.scheme, _now_ns()),
            )
            self._conn.commit()

    def upsert_many(self, rows: list[tuple[int, int, int]]) -> None:
        with self._lock:
            self._conn.executemany(
                "INSERT INTO sched_weights(cls, level, weight, scheme, updated_at_ns) "
                "VALUES(?,?,?,?,?) "
                "ON CONFLICT(cls, level) DO UPDATE SET weight=excluded.weight, "
                "scheme=excluded.scheme, updated_at_ns=excluded.updated_at_ns",
                [(c, lv, w, self.scheme, _now_ns()) for c, lv, w in rows],
            )
            self._conn.commit()

    def get(self, cls: int, level: int) -> Optional[int]:
        with self._lock:
            row = self._conn.execute(
                "SELECT weight FROM sched_weights WHERE cls=? AND level=?",
                (cls, level),
            ).fetchone()
            return None if row is None else int(row["weight"])

    def all_weights(self) -> list[dict]:
        with self._lock:
            rows = self._conn.execute(
                "SELECT cls, level, weight FROM sched_weights "
                "ORDER BY cls, level"
            ).fetchall()
            return [{"cls": r["cls"], "level": r["level"], "weight": r["weight"]}
                    for r in rows]

    def table_names(self) -> list[str]:
        with self._lock:
            rows = self._conn.execute(
                "SELECT name FROM sqlite_master WHERE type='table' ORDER BY name"
            ).fetchall()
            return [r["name"] for r in rows]

    def close(self) -> None:
        with self._lock:
            self._conn.close()


class JsonlSink:
    """调度记录的 JSONL 副本：每条记录一行，追加并立即 flush。"""

    def __init__(self, path: Optional[str]):
        self.path = path
        self._lock = threading.Lock()
        self._fh = None
        if path:
            parent = os.path.dirname(os.path.abspath(path))
            os.makedirs(parent, exist_ok=True)
            self._fh = open(path, "a", encoding="utf-8")

    def append(self, record: dict) -> None:
        if self._fh is None:
            return
        line = json.dumps(record, ensure_ascii=False, sort_keys=True)
        with self._lock:
            self._fh.write(line + "\n")
            self._fh.flush()
            os.fsync(self._fh.fileno())

    def line_count(self) -> int:
        if not self.path or not os.path.exists(self.path):
            return 0
        with open(self.path, "rb") as f:
            return sum(1 for _ in f)

    def close(self) -> None:
        if self._fh is not None:
            with self._lock:
                self._fh.close()
                self._fh = None


class RecordStore:
    """调度记录表 sched_records（独立数据库文件）。"""

    def __init__(self, path: str, jsonl: Optional[JsonlSink] = None):
        self.path = path
        self._jsonl = jsonl
        self._lock = threading.RLock()
        self._conn = _connect(path)
        with self._lock:
            self._conn.execute(
                """
                CREATE TABLE IF NOT EXISTS sched_records (
                    id            INTEGER PRIMARY KEY AUTOINCREMENT,
                    req_id        TEXT    NOT NULL UNIQUE,
                    tag           TEXT    NOT NULL DEFAULT '',
                    cls           INTEGER NOT NULL,
                    level         INTEGER NOT NULL,
                    weight        INTEGER NOT NULL,
                    status        TEXT    NOT NULL,
                    dispatch_seq  INTEGER,
                    enqueue_ns    INTEGER,
                    dequeue_ns    INTEGER,
                    finish_ns     INTEGER,
                    wait_us       REAL,
                    service_us    REAL,
                    total_us      REAL,
                    bytes_read    INTEGER,
                    checksum      INTEGER,
                    reason        TEXT,
                    created_at_ns INTEGER NOT NULL
                )
                """
            )
            self._conn.execute(
                "CREATE INDEX IF NOT EXISTS idx_records_tier "
                "ON sched_records(cls, level)"
            )
            self._conn.execute(
                "CREATE INDEX IF NOT EXISTS idx_records_tag ON sched_records(tag)"
            )
            self._conn.commit()

    def _append(self, rec: dict) -> None:
        cols = ("req_id", "tag", "cls", "level", "weight", "status",
                "dispatch_seq", "enqueue_ns", "dequeue_ns", "finish_ns",
                "wait_us", "service_us", "total_us", "bytes_read",
                "checksum", "reason", "created_at_ns")
        values = [rec.get(k) for k in cols]
        placeholders = ",".join("?" for _ in cols)
        with self._lock:
            self._conn.execute(
                f"INSERT OR IGNORE INTO sched_records ({','.join(cols)}) "
                f"VALUES ({placeholders})",
                values,
            )
            self._conn.commit()
        if self._jsonl is not None:
            self._jsonl.append(rec)

    def insert_read(self, job, result: dict) -> None:
        rec = {
            "req_id": job.req_id,
            "tag": job.tag,
            "cls": job.cls,
            "level": job.level,
            "weight": job.weight,
            "status": "done",
            "dispatch_seq": job.pop_seq,
            "enqueue_ns": job.enqueue_ns,
            "dequeue_ns": job.dequeue_ns,
            "finish_ns": job.finish_ns,
            "wait_us": result.get("wait_us"),
            "service_us": result.get("service_us"),
            "total_us": result.get("total_us"),
            "bytes_read": result.get("bytes_read"),
            "checksum": result.get("checksum"),
            "reason": None,
            "created_at_ns": _now_ns(),
        }
        self._append(rec)

    def insert_rejected(self, req_id: str, cls, level, reason: str,
                        tag: str = "rejected") -> None:
        rec = {
            "req_id": req_id,
            "tag": tag,
            "cls": int(cls) if isinstance(cls, (int, float)) and not isinstance(cls, bool) else -1,
            "level": int(level) if isinstance(level, (int, float)) and not isinstance(level, bool) else -1,
            "weight": -1,
            "status": "rejected",
            "dispatch_seq": None,
            "enqueue_ns": None,
            "dequeue_ns": None,
            "finish_ns": None,
            "wait_us": None,
            "service_us": None,
            "total_us": None,
            "bytes_read": None,
            "checksum": None,
            "reason": reason[:200],
            "created_at_ns": _now_ns(),
        }
        # 原始越界值可能无法落 INTEGER 之外？SQLite 允许存任意 int；
        # 上面归一化为 -1 会丢失原始值，故 reason 里保留原文。
        self._append(rec)

    def recent(self, limit: int = 200, cls: Optional[int] = None,
               level: Optional[int] = None, tag: Optional[str] = None) -> list[dict]:
        sql = "SELECT * FROM sched_records WHERE 1=1"
        args: list = []
        if cls is not None:
            sql += " AND cls=?"
            args.append(cls)
        if level is not None:
            sql += " AND level=?"
            args.append(level)
        if tag is not None:
            sql += " AND tag=?"
            args.append(tag)
        sql += " ORDER BY id DESC LIMIT ?"
        args.append(int(limit))
        with self._lock:
            rows = self._conn.execute(sql, args).fetchall()
        return [dict(r) for r in rows]

    def count(self, status: Optional[str] = None) -> int:
        with self._lock:
            if status:
                row = self._conn.execute(
                    "SELECT COUNT(*) c FROM sched_records WHERE status=?", (status,)
                ).fetchone()
            else:
                row = self._conn.execute("SELECT COUNT(*) c FROM sched_records").fetchone()
            return int(row["c"])

    def all_done(self, tag_prefix: Optional[str] = None) -> list[dict]:
        sql = "SELECT * FROM sched_records WHERE status='done'"
        args: list = []
        if tag_prefix:
            sql += " AND tag LIKE ?"
            args.append(tag_prefix + "%")
        with self._lock:
            rows = self._conn.execute(sql, args).fetchall()
        return [dict(r) for r in rows]

    def table_names(self) -> list[str]:
        with self._lock:
            rows = self._conn.execute(
                "SELECT name FROM sqlite_master WHERE type='table' ORDER BY name"
            ).fetchall()
            return [r["name"] for r in rows]

    def close(self) -> None:
        with self._lock:
            self._conn.close()
