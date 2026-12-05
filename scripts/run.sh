#!/usr/bin/env bash
# 启动离线同传控制台。默认监听 127.0.0.1:8080，可用 ADDR / PORT 覆盖。
# 启动后用浏览器打开 http://127.0.0.1:8080 ，点击页面里的「执行下一步」观看完整演示。
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
export GOCACHE="${GOCACHE_OVERRIDE:-${TMPDIR:-/tmp}/relais-gocache}"
export GOTELEMETRY=off
ADDR="${ADDR:-${CONSOLE_ADDR:-}}"
if [ -z "$ADDR" ] && [ -n "${PORT:-}" ]; then ADDR="127.0.0.1:${PORT}"; fi
exec go run . -addr "${ADDR:-127.0.0.1:8080}" -data "${DATA_DIR:-data}"
