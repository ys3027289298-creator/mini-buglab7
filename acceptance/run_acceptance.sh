#!/usr/bin/env bash
#
# run_acceptance.sh —— ioprio 优先级八道门验收（与任务书八条目标一一对应）。
#
# 产出（全部在 artifacts/acceptance/）：
#   record_1_c_gate_asan.txt          C 核心全量门（-O1 -g + ASan+UBSan，168 项断言）
#   record_2_c_perf_o2.txt            门5 单次设置 <=20us 权威计时（-O2，21 轮批量中位数）
#   record_3_c_gate_o2.txt            C 核心全量门（-O2）
#   record_4_make_ioprio_modes.txt    仓库 Makefile 的 asan / plain 两种模式构建并运行 test_ioprio
#   record_5_e2e_default.txt          默认启动参数下 verify.py 全部门（G1-G8 中的 G1-G7 + 架构 + C 交叉比对）
#   record_6_e2e_alt_boot.txt         另一套启动参数（bitpack 方案/独立库/不同测量规模）下全部门
#   record_7_system_negative_noop.txt 负面对照：--sched-mode=fifo（优先级不参与调度）必须被差异化门判负
#   record_8_c_baseline_rejected.txt  负面对照：修复前 old_ioprio_buggy.c 跑同一套 C 门必须 FAIL
#
# 每份记录自带 VERDICT: PASS/FAIL；负面对照记录在“旧实现确实被拒”时判 PASS。
# 八份记录全部 PASS 时脚本以 ACCEPTANCE: PASS 结束并返回 0，否则返回 1。
#
# 用法: bash acceptance/run_acceptance.sh
set -u

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$ROOT/artifacts/acceptance"
RT="$OUT/runtime"
BUILD="$ROOT/build/accept"
CC="${CC:-gcc}"
PY="${PYTHON:-python3}"
SAN_PAT='ERROR: AddressSanitizer|runtime error:|UndefinedBehaviorSanitizer|ThreadSanitizer|LeakSanitizer|heap-buffer-overflow|stack-buffer-overflow|use-after-free'
PY_ERR_PAT='Traceback \(most recent call last\)'

mkdir -p "$OUT" "$BUILD" "$RT/default" "$RT/alt" "$RT/noop"
rm -rf "$RT/default"/* "$RT/alt"/* "$RT/noop"/* 2>/dev/null || true

env_header() {
  echo "# generated: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "# host: $(uname -srm)"
  echo "# compiler: $($CC --version 2>/dev/null | head -1)"
  echo "# python: $($PY --version 2>&1)"
  echo "# cpu: $(grep -m1 'Model name' /proc/cpuinfo | cut -d: -f2 | sed 's/^ //') ($(grep -c processor /proc/cpuinfo) CPUs)"
  echo "# loadavg: $(cut -d' ' -f1-3 /proc/loadavg)"
  echo "# root: $ROOT"
  echo
}

# 通用：把一条命令的输出包成带 exit_code / VERDICT 的记录。
# $1=记录文件名 $2=标题 $3=原始输出文件 $4=退出码 $5=required_exit(0 要求通过 / 1 要求被判负)
write_record() {
  local rec="$1" title="$2" raw="$3" rc="$4" required="${5:-0}"
  local tmp="$OUT/${rec}.tmp" verdict="FAIL"
  env_header > "$tmp"
  echo "## $title" >> "$tmp"
  echo "# command output captured from the gate run" >> "$tmp"
  echo >> "$tmp"
  cat "$raw" >> "$tmp"
  echo >> "$tmp"
  echo "exit_code=$rc" >> "$tmp"
  if [ "$required" -eq 0 ]; then
    if [ "$rc" -eq 0 ] && grep -q '^verdict=PASS' "$raw" \
       && ! grep -qE "$SAN_PAT|$PY_ERR_PAT" "$raw"; then
      verdict="PASS"
    fi
  else
    if [ "$rc" -ne 0 ] && grep -q '^verdict=FAIL' "$raw" \
       && ! grep -qE "$SAN_PAT" "$raw"; then
      verdict="PASS"
    fi
  fi
  echo "VERDICT: $verdict" >> "$tmp"
  mv "$tmp" "$OUT/$rec"
  rm -f "$raw"
  echo "---- $rec -> $verdict (rc=$rc) ----"
}

free_port() {
  "$PY" -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1]);s.close()'
}

# 启动一个 ioprio 服务实例：$1=label $2=port，其余为 server.py 参数。
# 成功返回 0；pid 写入 $RT/$label/pid，日志在 $RT/$label/server.log。
start_server() {
  local label="$1" port="$2"; shift 2
  local dir="$RT/$label"
  mkdir -p "$dir"
  (
    cd "$ROOT" || exit 1
    export NO_PROXY="127.0.0.1,localhost,${NO_PROXY:-}"
    export no_proxy="$NO_PROXY"
    exec "$PY" "$ROOT/ioprio_system/server.py" "$@"
  ) > "$dir/server.log" 2>&1 &
  local pid=$!
  echo "$pid" > "$dir/pid"
  local i
  for i in $(seq 1 150); do
    if "$PY" - "$port" <<'PYCHECK' 2>/dev/null
import sys, urllib.request
op = urllib.request.build_opener(urllib.request.ProxyHandler({}))
try:
    with op.open(f"http://127.0.0.1:{sys.argv[1]}/api/health", timeout=2) as r:
        sys.exit(0 if r.status == 200 else 1)
except Exception:
    sys.exit(1)
PYCHECK
    then
      return 0
    fi
    if ! kill -0 "$pid" 2>/dev/null; then
      echo "[acceptance] server '$label' exited early; log:" >&2
      cat "$dir/server.log" >&2 || true
      return 1
    fi
    sleep 0.2
  done
  echo "[acceptance] server '$label' health timeout; log tail:" >&2
  tail -40 "$dir/server.log" >&2 || true
  return 1
}

stop_server() {
  local label="$1" pid
  pid="$(cat "$RT/$label/pid" 2>/dev/null || true)"
  [ -z "$pid" ] && return 0
  kill -TERM "$pid" 2>/dev/null || true
  local i
  for i in $(seq 1 50); do
    kill -0 "$pid" 2>/dev/null || break
    sleep 0.1
  done
  kill -KILL "$pid" 2>/dev/null || true
}
cleanup_all() { stop_server default; stop_server alt; stop_server noop; }
trap cleanup_all EXIT

echo "== [build] C 门二进制（O2 / ASan / 负面对照） =="
"$CC" -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -O2 \
  -I"$ROOT/include" "$ROOT/tests/test_ioprio.c" "$ROOT/src/ioprio.c" \
  -o "$BUILD/ioprio_gate_o2"
"$CC" -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -O1 -g \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$ROOT/include" "$ROOT/tests/test_ioprio.c" "$ROOT/src/ioprio.c" \
  -o "$BUILD/ioprio_gate_asan"
"$CC" -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -O2 \
  -I"$ROOT/include" "$ROOT/tests/test_ioprio.c" \
  "$ROOT/acceptance/old_ioprio_buggy.c" "$ROOT/acceptance/old_ioprio_shim.c" \
  -o "$BUILD/ioprio_baseline_buggy"
"$PY" -m py_compile "$ROOT/ioprio_system/priocore.py" \
  "$ROOT/ioprio_system/store.py" "$ROOT/ioprio_system/server.py" \
  "$ROOT/ioprio_system/verify.py"
echo "build ok"

# ---------- 记录 1：ASan+UBSan 全量 C 门 ----------
RAW="$OUT/.record_1.raw"
"$BUILD/ioprio_gate_asan" > "$RAW" 2>&1; RC=$?
write_record record_1_c_gate_asan.txt \
  "门1/2/4-C/5/7 C 核心全量套件（-O1 -g + ASan+UBSan）" "$RAW" "$RC" 0

# ---------- 记录 2：-O2 单次设置计时（门5 权威） ----------
RAW="$OUT/.record_2.raw"
"$BUILD/ioprio_gate_o2" perf > "$RAW" 2>&1; RC=$?
write_record record_2_c_perf_o2.txt \
  "门5 单次设置/解析 <= 20us（-O2，21 轮 x 20000 次批量中位数）" "$RAW" "$RC" 0

# ---------- 记录 3：-O2 全量 C 门 ----------
RAW="$OUT/.record_3.raw"
"$BUILD/ioprio_gate_o2" > "$RAW" 2>&1; RC=$?
write_record record_3_c_gate_o2.txt \
  "门1/2/4-C/5/7 C 核心全量套件（-O2）" "$RAW" "$RC" 0

# ---------- 记录 4：仓库 Makefile 两种模式回归 ----------
REC4="$OUT/record_4_make_ioprio_modes.txt"
RAW="$OUT/.record_4.raw"
{
  echo "### make MODE=asan build/asan/test_ioprio"
  make -C "$ROOT" CC="$CC" MODE=asan build/asan/test_ioprio
  echo "make_asan_rc=$?"
  "$ROOT/build/asan/test_ioprio"
  echo "asan_test_rc=$?"
  echo
  echo "### make MODE=plain build/plain/test_ioprio"
  make -C "$ROOT" CC="$CC" MODE=plain build/plain/test_ioprio
  echo "make_plain_rc=$?"
  "$ROOT/build/plain/test_ioprio"
  echo "plain_test_rc=$?"
} > "$RAW" 2>&1
RC4=0
if grep -qE "$SAN_PAT" "$RAW"; then RC4=1; fi
write_record record_4_make_ioprio_modes.txt \
  "仓库 Makefile 回归：MODE=asan（默认）与 MODE=plain 均构建并运行 test_ioprio" \
  "$RAW" "$RC4" 0
# write_record 的通用判定只看到至少一份 verdict=PASS；记录 4 要求两种模式
# 各跑一次且各有一份 verdict=PASS，这里在生成后复核并校正 VERDICT。
if [ -f "$REC4" ]; then
  if ! grep -q 'asan_test_rc=0' "$REC4" || ! grep -q 'plain_test_rc=0' "$REC4" \
     || [ "$(grep -c '^verdict=PASS' "$REC4")" -lt 2 ] \
     || grep -qE "$SAN_PAT" "$REC4"; then
    sed -i 's/^VERDICT: PASS$/VERDICT: FAIL/' "$REC4"
  fi
fi

# ---------- 记录 5：默认启动参数 + 端到端全门 ----------
PORT_D="$(free_port)"
echo "== [record5] 启动默认参数实例 port=$PORT_D =="
if start_server default "$PORT_D" \
     --config "$ROOT/ioprio_system/config/default.conf" \
     --host 127.0.0.1 --port "$PORT_D" \
     --data-file "$ROOT/ioprio_system/data/io_1m.bin" \
     --weight-db "$RT/default/priority.db" \
     --records-db "$RT/default/sched_records.db" \
     --records-jsonl "$RT/default/sched_records.jsonl"; then
  RAW="$OUT/.record_5.raw"
  "$PY" "$ROOT/ioprio_system/verify.py" \
    --base-url "http://127.0.0.1:$PORT_D" --label acceptance-default \
    --scheme linear \
    --weight-db "$RT/default/priority.db" \
    --records-db "$RT/default/sched_records.db" \
    --jsonl "$RT/default/sched_records.jsonl" \
    --c-dump "$BUILD/ioprio_gate_o2" \
    --jitter-batches 16 --jitter-per-batch 12 --mix-per-tier 24 \
    > "$RAW" 2>&1
  RC=$?
  write_record record_5_e2e_default.txt \
    "默认启动参数：G1-G7 端到端 + 优先级阶梯 + 落库/前端/分库架构核对（含 C 交叉比对）" \
    "$RAW" "$RC" 0
else
  echo "record_5 server failed to start" | tee "$OUT/record_5_e2e_default.txt"
  echo "VERDICT: FAIL" >> "$OUT/record_5_e2e_default.txt"
fi
stop_server default

# ---------- 记录 6：另一套启动参数（门8） ----------
PORT_A="$(free_port)"
echo "== [record6] 启动另一套参数实例 port=$PORT_A（bitpack/独立库/不同规模） =="
if start_server alt "$PORT_A" \
     --config "$ROOT/ioprio_system/config/alt_boot.conf" \
     --host 127.0.0.1 --port "$PORT_A" \
     --data-file "$ROOT/ioprio_system/data/io_1m.bin" \
     --weight-db "$RT/alt/priority_alt.db" \
     --records-db "$RT/alt/sched_records_alt.db" \
     --records-jsonl "$RT/alt/sched_records_alt.jsonl"; then
  RAW="$OUT/.record_6.raw"
  "$PY" "$ROOT/ioprio_system/verify.py" \
    --base-url "http://127.0.0.1:$PORT_A" --label acceptance-alt-boot-params \
    --scheme bitpack \
    --weight-db "$RT/alt/priority_alt.db" \
    --records-db "$RT/alt/sched_records_alt.db" \
    --jsonl "$RT/alt/sched_records_alt.jsonl" \
    --jitter-batches 18 --jitter-per-batch 16 --mix-per-tier 24 \
    > "$RAW" 2>&1
  RC=$?
  write_record record_6_e2e_alt_boot.txt \
    "门8 换一套启动参数（scheme=bitpack、独立 DB/JSONL、不同测量批次）后 G1-G7 仍全部成立" \
    "$RAW" "$RC" 0
else
  echo "record_6 server failed to start" | tee "$OUT/record_6_e2e_alt_boot.txt"
  echo "VERDICT: FAIL" >> "$OUT/record_6_e2e_alt_boot.txt"
fi
stop_server alt

# ---------- 记录 7：系统层负面对照（fifo 无优先级） ----------
PORT_N="$(free_port)"
echo "== [record7] 启动 fifo 无优先级对照实例 port=$PORT_N =="
if start_server noop "$PORT_N" \
     --config "$ROOT/ioprio_system/config/default.conf" \
     --host 127.0.0.1 --port "$PORT_N" --scheme linear --sched-mode fifo \
     --data-file "$ROOT/ioprio_system/data/io_1m.bin" \
     --weight-db "$RT/noop/priority_noop.db" \
     --records-db "$RT/noop/sched_records_noop.db" \
     --records-jsonl "$RT/noop/sched_records_noop.jsonl"; then
  RAW="$OUT/.record_7.raw"
  "$PY" "$ROOT/ioprio_system/verify.py" --negative-noop \
    --base-url "http://127.0.0.1:$PORT_N" --label negative-fifo-noop \
    > "$RAW" 2>&1
  RC=$?
  write_record record_7_system_negative_noop.txt \
    "负面对照：sched-mode=fifo（权重不参与调度，复现七档同速），差异化门必须判负" \
    "$RAW" "$RC" 1
else
  echo "record_7 server failed to start" | tee "$OUT/record_7_system_negative_noop.txt"
  echo "VERDICT: FAIL" >> "$OUT/record_7_system_negative_noop.txt"
fi
stop_server noop

# ---------- 记录 8：C 层负面对照（修复前实现） ----------
RAW="$OUT/.record_8.raw"
"$BUILD/ioprio_baseline_buggy" > "$RAW" 2>&1; RC=$?
write_record record_8_c_baseline_rejected.txt \
  "负面对照：修复前 old_ioprio_buggy.c 跑同一套 C 门必须 rc!=0 且 verdict=FAIL" \
  "$RAW" "$RC" 1

# ---------- 总判定 ----------
echo
echo "== 验收记录汇总 =="
overall="PASS"
for rec in "$OUT"/record_*.txt; do
  v="$(grep '^VERDICT:' "$rec" | tail -1 | awk '{print $2}')"
  printf '  %-42s %s\n' "$(basename "$rec")" "${v:-MISSING}"
  [ "$v" = "PASS" ] || overall="FAIL"
done
echo
if [ "$overall" = "PASS" ]; then
  echo "ACCEPTANCE: PASS —— 八条目标同时成立；默认参数与另一套启动参数均通过；"
  echo "C/系统两层负面对照均确认旧缺陷会被门抓住。记录见 $OUT"
  exit 0
else
  echo "ACCEPTANCE: FAIL —— 存在未通过的记录，见 $OUT"
  exit 1
fi
