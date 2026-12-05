#!/usr/bin/env bash
# 一键验证：格式检查 + vet + 竞态测试 + 可控消息回放。
# 仅依赖 Go 标准库工具链，无需联网、无需第三方依赖。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

# 构建缓存放到可写的临时目录，避免受限环境中预置 GOCACHE 不可写；
# 如需自定义可设置 STAGECUE_GOCACHE。
export GOCACHE="${STAGECUE_GOCACHE:-${TMPDIR:-/tmp}/stagecue-gocache}"
mkdir -p "$GOCACHE"

echo "==> [1/4] gofmt 检查"
UNFORMATTED="$(gofmt -l cmd internal)"
if [[ -n "$UNFORMATTED" ]]; then
  echo "以下文件未格式化，正在自动 gofmt -w："
  echo "$UNFORMATTED"
  gofmt -w cmd internal
else
  echo "gofmt 通过"
fi

echo "==> [2/4] go vet"
go vet ./...

echo "==> [3/4] go test -race ./..."
go test -race ./...

echo "==> [4/4] 可控消息回放（停演×开始同时到达 / 替换搭档 / 道具交接）"
go run ./cmd/replay

echo
echo "VERIFY_OK：全部测试与回放断言通过。"
echo "启动网页：go run ./cmd/server 然后打开 http://127.0.0.1:8080"
