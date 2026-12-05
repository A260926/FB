#!/usr/bin/env bash
# 无人机状态演练台的 Go 检查入口：
#   bash tools/go-test.sh            # gofmt 检查 + vet + 全部测试
#   bash tools/go-test.sh -run X     # 透传参数给 go test
#
# 某些受限沙箱中环境预置的 GOCACHE 路径不可创建/访问，
# 此时自动回退到 $TMPDIR 下的可写缓存；正常环境沿用默认 GOCACHE。
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$repo_root"

cache_dir="$(go env GOCACHE 2>/dev/null || true)"
if [ -z "$cache_dir" ] || ! mkdir -p "$cache_dir" 2>/dev/null; then
  export GOCACHE="${TMPDIR:-/tmp}/drill-gocache"
  mkdir -p "$GOCACHE"
  echo "NOTE: 默认 GOCACHE 不可用，回退到 $GOCACHE"
fi

echo "== gofmt =="
unformatted="$(gofmt -l .)"
if [ -n "$unformatted" ]; then
  echo "以下文件未格式化，请运行 gofmt -w:"
  echo "$unformatted"
  exit 1
fi
echo "gofmt OK"

echo "== go vet =="
go vet ./...

echo "== go test =="
go test ./... -count=1 "$@"

echo "== node checks =="
node tools/check-materials.mjs
node tools/frontend-smoke.mjs
node tools/page-smoke.mjs
echo "ALL_CHECKS_OK"
