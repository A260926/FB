#!/usr/bin/env bash
# 一键自检：Go 格式化 / vet / 集成测试（受控消息顺序覆盖三大场景）+ 前端路由核心 Node 校验 + 输入材料检查。
# 仅使用 Go 标准库与 Node 自带能力；不下载任何依赖。
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

# 沙箱/受限环境下把 Go 构建缓存强制放到可写临时目录（忽略预置 GOCACHE）；
# 用户本机可通过显式 GOCACHE 环境变量覆盖。
export GOCACHE="${GOCACHE_OVERRIDE:-${TMPDIR:-/tmp}/relais-gocache}"
export GOTELEMETRY=off
mkdir -p "$GOCACHE"

echo "== [1/6] gofmt =="
UNFORMATTED="$(gofmt -l . || true)"
if [ -n "$UNFORMATTED" ]; then
  echo "格式化以下文件: $UNFORMATTED"
  # shellcheck disable=SC2086
  gofmt -w $UNFORMATTED
fi
echo "gofmt clean"

echo "== [2/6] go vet =="
go vet ./...

echo "== [3/6] go build =="
go build -o "${TMPDIR:-/tmp}/relais-console-bin" .
echo "build ok"

echo "== [4/6] go test（进程内 HTTP 有序消息序列，无需端口绑定） =="
go test ./... -count=1 -v

echo "== [5/6] 浏览器 JS 语法 =="
node --check web/app.js
node --check web/routing-core.js
echo "js syntax ok"

echo "== [6/6] Node 路由核心 + 材料校验 =="
node tools/check-routing.mjs
node tools/check-materials.mjs

echo ""
echo "ALL_CHECKS_OK"
