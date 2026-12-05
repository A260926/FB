# 口试追问控制台 —— 常用命令
# 仅依赖 Go 标准库与原生 JavaScript，无需 npm install。

GO ?= go
export GOTELEMETRY ?= off

.PHONY: help run build test vet fmt smoke materials clean

help:
	@echo "make run        启动控制台服务（默认 127.0.0.1:8080，可用 ADDR=... 或 PORT=... 覆盖）"
	@echo "make test       运行 Go 全部测试（含共享证据撤回/等价追问/分支预算/保存恢复/HTTP）"
	@echo "make smoke      运行前端 DOM 冒烟（node scripts/frontend-smoke.mjs，无需依赖）"
	@echo "make vet        go vet"
	@echo "make fmt        gofmt -w"
	@echo "make materials  校验任务输入材料（node tools/check-materials.mjs）"
	@echo "make build      编译二进制到 ./examconsole"

run:
	$(GO) run .

build:
	$(GO) build -o examconsole .

test:
	$(GO) test ./... -count=1

vet:
	$(GO) vet ./...

fmt:
	$(GO) fmt ./...

smoke:
	node scripts/frontend-smoke.mjs

materials:
	node tools/check-materials.mjs

clean:
	rm -f examconsole
	rm -f data/sessions/*.json data/graph.edited.json
