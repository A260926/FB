#!/usr/bin/env bash
# 本地冒烟：在仓库内构建二进制 → 临时端口启动 → 验证健康检查/首页/状态 API → 关闭。
# 若沙箱禁止绑定本地端口，server.log 中会出现 bind: operation not permitted，
# 此时请在普通终端运行 `bash scripts/run.sh` 后用浏览器访问。
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
export GOCACHE="${GOCACHE_OVERRIDE:-${TMPDIR:-/tmp}/relais-gocache}"
export GOTELEMETRY=off

PORT="${SMOKE_PORT:-8099}"
BASE="http://127.0.0.1:${PORT}"
BIN="$ROOT/.smoke/relais-console"
DATA="$ROOT/.smoke-data"
LOG="$ROOT/.smoke/server.log"
mkdir -p "$ROOT/.smoke" "$DATA"

echo "== build =="
go build -o "$BIN" .

echo "== start on $BASE =="
"$BIN" -addr "127.0.0.1:${PORT}" -data "$DATA" >"$LOG" 2>&1 &
PID=$!
cleanup() { kill "$PID" 2>/dev/null || true; wait "$PID" 2>/dev/null || true; }
trap cleanup EXIT

UP=0
for _ in $(seq 1 40); do
  if curl -sf "$BASE/api/health" >/dev/null 2>&1; then UP=1; break; fi
  if ! kill -0 "$PID" 2>/dev/null; then break; fi
  sleep 0.25
done

if [ "$UP" != "1" ]; then
  echo "SERVER_DID_NOT_START —— 服务日志："
  cat "$LOG" || true
  exit 1
fi

echo "== /api/health =="
curl -sS "$BASE/api/health"; echo
echo "== / 首页标题 =="
curl -sS "$BASE/" | grep -o '离线同传控制台' | head -1
echo "== /api/state 摘要 =="
curl -sS "$BASE/api/state" | python3 -c 'import sys,json; d=json.load(sys.stdin); print("revision=",d["revision"]," seats=",len(d["seats"])," routes.ja=",d["routes"]["ja"])'
echo "== 环方案拒绝 =="
CYCLE_JSON="${TMPDIR:-/tmp}/smoke-cycle.json"
curl -sS -o "$CYCLE_JSON" -w 'HTTP %{http_code}\n' -H 'Content-Type: application/json' \
  -X POST "$BASE/api/plans" \
  -d '{"operator":"smoke","baseRevision":1,"changes":[{"seat":"en","source":"ja"},{"seat":"ja","source":"en"}]}'
python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print("code=",d.get("code")," cycles=",d.get("cycles"))' "$CYCLE_JSON"
echo "SMOKE_OK"
