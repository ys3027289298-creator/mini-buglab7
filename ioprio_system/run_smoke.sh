#!/usr/bin/env bash
#
# run_smoke.sh —— ioprio_system 一键端到端冒烟（手动快速验证）：
#   语法检查 -> 清理上次运行库 -> 以 default.conf 启动服务 ->
#   等待健康 -> verify.py 跑全部门（含 C dump 交叉比对）-> 关闭服务。
# 完整八道门验收（C O2/ASan、默认参数、另一套启动参数、负面对照、
# Makefile 回归、记录归档）请运行仓库根目录的 acceptance/run_acceptance.sh。
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
PORT="${IOPRIO_PORT:-18092}"
BASE="http://127.0.0.1:${PORT}"

# 本机回环绕过环境里的 HTTP 代理（127.* 通配对 urllib 不可靠）。
export NO_PROXY="127.0.0.1,localhost,${NO_PROXY:-}"
export no_proxy="$NO_PROXY"

mkdir -p "$HERE/data"
rm -f "$HERE/data/priority.db" "$HERE/data/priority.db-wal" "$HERE/data/priority.db-shm" \
      "$HERE/data/sched_records.db" "$HERE/data/sched_records.db-wal" "$HERE/data/sched_records.db-shm" \
      "$HERE/data/sched_records.jsonl"

python3 -m py_compile "$HERE/priocore.py" "$HERE/store.py" "$HERE/server.py" "$HERE/verify.py"
echo "== py_compile ok =="

C_DUMP=""
if [[ -x "$ROOT/build/accept/ioprio_gate_o2" ]]; then
  C_DUMP="--c-dump $ROOT/build/accept/ioprio_gate_o2"
fi

SERVER_PID=""
cleanup() {
  if [[ -n "$SERVER_PID" ]] && kill -0 "$SERVER_PID" 2>/dev/null; then
    kill -TERM "$SERVER_PID" 2>/dev/null || true
    for _ in $(seq 1 50); do kill -0 "$SERVER_PID" 2>/dev/null || break; sleep 0.1; done
    kill -KILL "$SERVER_PID" 2>/dev/null || true
  fi
}
trap cleanup EXIT

cd "$HERE"
python3 server.py --config config/default.conf --port "$PORT" > "$HERE/data/server.log" 2>&1 &
SERVER_PID=$!

for i in $(seq 1 100); do
  if python3 - "$BASE/api/health" <<'PY' 2>/dev/null
import sys, urllib.request
op = urllib.request.build_opener(urllib.request.ProxyHandler({}))
try:
    with op.open(sys.argv[1], timeout=2) as r:
        sys.exit(0 if r.status == 200 else 1)
except Exception:
    sys.exit(1)
PY
  then break; fi
  if ! kill -0 "$SERVER_PID" 2>/dev/null; then
    echo "server exited early; data/server.log:" >&2
    cat "$HERE/data/server.log" >&2 || true
    exit 1
  fi
  sleep 0.2
done

python3 verify.py --base-url "$BASE" --label smoke-default \
  --scheme linear \
  --weight-db "$HERE/data/priority.db" \
  --records-db "$HERE/data/sched_records.db" \
  --jsonl "$HERE/data/sched_records.jsonl" \
  --jitter-batches 10 --jitter-per-batch 8 \
  $C_DUMP

echo "IOPRIO SMOKE ALL PASS"
