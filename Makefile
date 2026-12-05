.PHONY: run test race replay verify fmt vet materials-check

# 启动本地排练口令台（默认 127.0.0.1:8080，可用 PORT 覆盖）
run:
	go run ./cmd/server

# 运行全部 Go 测试
test:
	go test ./...

# 带竞态检测运行测试
race:
	go test -race ./...

# 运行三段可控消息回放验证（人类可读报告，失败时退出码非 0）
replay:
	go run ./cmd/replay

# 回放 JSON 报告
replay-json:
	go run ./cmd/replay --json

# 一键完整验证
verify:
	bash scripts/verify.sh

fmt:
	gofmt -w cmd internal

vet:
	go vet ./...

# 任务附带输入材料的自检（Node 工具，与本应用实现无关）
materials-check:
	node tools/check-materials.mjs
