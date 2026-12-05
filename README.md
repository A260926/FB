# 无线电课堂的半双工抢话演练

局域网网页版的半双工通话演练：学员每人一个「按住说话」按钮，教员页实时显示频道占用、
席位状态和呼叫时间线。发射只用 WebAudio 振荡器合成的短提示音模拟，**不访问麦克风，
也不连接真实电台**。后端用 Go 标准库维护确定性的模拟时钟与通道状态机，前端为原生
JavaScript（无框架、无外部依赖）。

## 通道规则（全部在 Go 引擎内裁决）

| 规则 | 实现位置 |
| --- | --- |
| 普通发射只有频道空闲才成功 | `internal/radio/engine.go` 的 `press` |
| 同一逻辑时刻的请求按席位编号裁决（低编号优先） | `Engine.ApplyBatch` 先按 `(At, Station)` 排序，输出仍与输入对齐 |
| 紧急呼叫可中止普通发射，被中止者必须重新按下 | `emergency` 置 `aborted`、清空 `pressed`；再次 `press` 才可能获准 |
| 紧急呼叫之间不可互相中止 | 持有者已是紧急呼叫时，新紧急请求返回 `emergency-busy` |
| 松开后保留 200ms 尾音窗口，此间普通呼叫判 `busy-tail` | `release`/`disconnect` 设 `tailUntil = now + tailMs` |
| 紧急呼叫可压过尾音窗口 | `emergency` 清空 `tailUntil` 后获准 |
| 断线结束发射但仍走尾音，频道不被永久占用 | `disconnect` 结束通话、照常安排尾音，到期 `advance` 自动释放 |
| 重连后旧按下事件不能复活 | 每次断线/重连/重置递增 `session`，旧令牌事件返回 `stale` |
| 时间倍率只影响演示速度 | `internal/radio/clock.go` 在每次变速时锚定，逻辑事件顺序与时长不变 |

通话以 `Call{Start, End, TailEnd, EndReason, AbortedBy}` 区间记录，测试直接断言
「后一段 `Start` 不得早于前段 `TailEnd`」，保证交叠区间与按钮反馈一致。

## 目录结构

```
cmd/radiodrill/main.go        HTTP/SSE 服务器入口（embed 打包前端）
cmd/drill/main.go             三组脚本的确定性回放 CLI
internal/radio/               模拟时钟 + 半双工通道引擎（核心规则与单元测试）
internal/scenario/            同时抢话 / 紧急插入 / 断线三组脚本及断言
internal/server/              HTTP API、SSE 广播、会话令牌、静态资源
internal/server/web/          学员台、教员台页面与原生 JS（含提示音、画布时间线）
tools/e2e/run.mjs             对运行中服务器走真实 HTTP 的端到端脚本
fixtures/sample.json          公开输入约定（尾音语义参考：b-busy-until-300）
```

## 运行

```bash
# 启动演练服务器（仅监听本机回环，可用 -addr 改为局域网地址）
go run ./cmd/radiodrill -addr 127.0.0.1:8080
#   首页选席：     http://127.0.0.1:8080/
#   学员台：       http://127.0.0.1:8080/station/1/
#   教员台：       http://127.0.0.1:8080/instructor/
# 可选参数：-tail 200（尾音毫秒）、-seats 1:一席,2:二席,...

# 确定性回放三组脚本（无需联网/端口，直接驱动引擎）
go run ./cmd/drill                 # 全部三组
go run ./cmd/drill -script emergency
go run ./cmd/drill -script contention -json   # JSON 时间线

# 真实 HTTP 端到端（需先启动服务器；同一逻辑时刻走 /api/batch 裁决）
node tools/e2e/run.mjs http://127.0.0.1:8080 all
```

## 测试

```bash
go test -race ./...        # 引擎规则、三组脚本、HTTP/SSE（httptest 进程内，不绑端口）
node --check tools/e2e/run.mjs internal/server/web/static/*.js
node tools/check-materials.mjs
```

HTTP 测试用 `httptest.NewRecorder` 与内存 SSE writer 驱动，不监听端口；`-race` 下通过。

## 前端反馈如何与规则保持一致

- 学员台按钮的高亮/复位完全以服务端推送的席位状态（`transmitting`、`aborted`、
  `pressed`、`session`）为准，被拒按下只播放忙音并抖动，不会点亮按钮。
- 被紧急中止后显示「必须重新按下」横幅，松开仅复位，不会自动恢复发射。
- 学员台持有的 `session` 令牌随断线/重连轮换；旧令牌的按下与松起都会被服务端拒绝。
- 教员台画布按 `Call` 区间绘制实色发射段与半透明尾音段，中止处带白色三角标记；
  时间倍率按钮只改演示速度，不改变任何逻辑裁决。

## 说明

本项目为纯演练模拟器：音频由 `OscillatorNode` 实时合成，代码中不存在
`getUserMedia`/`MediaRecorder`/`RTCPeerConnection` 等麦克风或网络电台接口。
输入材料许可：CC0-1.0。
