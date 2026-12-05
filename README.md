# 击剑训练营 · 单败淘汰签表修订器

在网页里编排 8–32 人单败淘汰练习：按标准镜像签位放入最小二次幂签表，
空位作为轮空自动晋级；教练录入每场比分与弃权，预览修订影响后再提交。
当上游误填的胜者已经传导到下游并被确认时，系统会列出受影响对阵，
要求逐场撤销成绩，绝不把新选手替进旧比分。

- 后端：Go 标准库（`net/http`、`encoding/json`、`httptest`），无第三方依赖。
- 前端：原生 JavaScript + HTML/CSS，无框架、无构建步骤。
- 数据保存在服务内存中，重启即回到演示初始状态。

## 目录结构

```
cmd/server/          HTTP 服务入口（含全栈 httptest 测试）
cmd/genfixtures/     导出固定参考值到 fixtures/generated/
internal/bracket/    签表领域核心：镜像签位、轮空、双空位、状态、修订阻塞
internal/app/        应用服务：内存存储、深拷贝试算预览、HTTP JSON 接口
internal/demo/       十三人签表与半决赛上游纠错的固定剧本
web/static/          前端页面、样式、原生 JS（含 Node 可跑的纯函数测试）
fixtures/sample.json 原始输入材料的公开约定
fixtures/generated/  由代码确定性生成的参考值（git 已提交，便于人工核对）
tools/               原始输入材料的检查与预览脚本
```

## 运行

需要 Go 1.27+（仅用标准库）。

```bash
go run ./cmd/server                 # 默认 http://127.0.0.1:8080
PORT=9090 go run ./cmd/server       # 改端口
STATIC_DIR=web/static go run ./cmd/server
```

打开首页即可看到预载的十三人演示签表（id `demo-13`，纠错前状态）。
固定规则说明：<http://127.0.0.1:8080/static/RULES.html>。

## 测试

```bash
go test ./...                       # 全部 Go 测试（领域、应用、HTTP、演示剧本）
go test -race ./...                 # 含竞态检测
node --test web/static/             # 前端纯函数测试（Node 18+）
go run ./cmd/genfixtures            # 重新生成 fixtures/generated/
node tools/check-materials.mjs      # 原始输入材料检查（保持可用）
```

测试覆盖的关键不变量：

- 8/16/32 位镜像序列固定值；人数 8–32、种子唯一等输入校验。
- 轮空链：13 人恰好 3 个轮空（`r1m0`→1 号、`r1m4`→2 号、`r1m6`→3 号）并自动下传。
- 双空位：白盒构造双空位场，验证不产生选手、不可录入、下游槽位保持空。
- 弃权 ≠ 未录入：弃权无比分、撤回后回到 pending 并重算依赖。
- 成绩来源：首轮种子位、轮空晋级、比分/弃权晋级均可追溯。
- 修订阻塞：改判列出 `r2m0`、`r3m0` 两场，直接提交 409；逐场撤销后放行；
  另一半签表半决赛全程保持原样。

## HTTP 接口

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| `POST` | `/api/brackets` | 建表，body：`{"id","players":[{"seed","name"}]}` |
| `GET` | `/api/brackets/{id}` | 签表快照（含一致性告警） |
| `POST` | `/api/brackets/{id}/preview` | 试算录入，不改数据；返回 allowed/阻塞清单/前后快照 |
| `POST` | `/api/brackets/{id}/entries` | 正式提交比分或弃权 |
| `POST` | `/api/brackets/{id}/revert` | 撤销一场成绩，body：`{"round","index"}` |
| `GET` | `/api/brackets/{id}/sources?round=&index=` | 两槽位的来源说明 |
| `GET` | `/api/demo/transcript` | 固定纠错剧本的逐步记录 |
| `POST` | `/api/demo/reset` | 重置演示签表到纠错前状态 |

录入 body：比分 `{"round","index","scoreA","scoreB"}`；
弃权 `{"round","index","walkover":true,"loserSeed":<弃权方种子>}`。
被阻塞的提交返回 `409` 与 `{"code":"blocked"}`。

## 完整演示步骤（十三人签表 · 半决赛上游纠错）

页面顶部“查看固定演示剧本”可看到同样的 11 步记录；以下为可复现操作。

**背景**：13 人放入 16 位镜像签表，3 个轮空。首轮 `r1m1` 是
8 号王瀚 vs 9 号冯磊，教练误记冯磊 15:13 获胜；此后八强 `r2m0`、
半决赛 `r3m0` 均已确认。实际胜者应是王瀚。

1. 打开首页，概况区显示 13 人、容量 16、轮空 3 场。
2. 点 `r1m7`（吴昊 vs 褚越），录一场弃权再点“撤销本场成绩”——
   观察状态从“弃权”回到“未录入”，二者是不同状态；随后正常录入 11:15。
   （服务预载数据已包含这一步，用于固定演示。）
3. 点 `r1m1`，在工作台把比分改为王瀚 15:13 冯磊，点“预览修订影响”。
4. 预览区红色阻塞面板列出 2 场受影响对阵：
   - `r2m0`（赵锋 vs 冯磊，已录入 15:10）
   - `r3m0`（赵锋 vs 周霆，已录入 15:12）
   系统拒绝把王瀚替进冯磊的旧比分。
5. 直接“确认提交”会收到 409 错误提示（API 层面同样拒绝）。
6. 在阻塞面板逐场点“撤销此场”：先 `r3m0`，再 `r2m0`。
   每撤销一场，重新预览的阻塞清单缩短一场。
7. 阻塞清空后预览变绿，显示逐场差异表（`r1m1` 胜者 9→8、`r2m0` 阵容更新）。
8. 点“确认提交”：改判生效，`r2m0` 变为赵锋(1) vs 王瀚(8) 的未录入场。
9. 查看 `r3m1`：钱锐(2) 15:13 褚越(11) 的确认成绩保持原样——
   另一半签表不在受影响路径上。
10. 点 `r2m0` 查看“各轮来源”：左槽位是赵锋的轮空自动晋级，
    右槽位是王瀚在 `r1m1` 改判后的获胜晋级。
11. 重赛两场：`r2m0` 王瀚 15:14 赵锋，`r3m0` 王瀚 15:11 周霆；
    决赛 `r4m0` 自动更新为王瀚(8) vs 钱锐(2)，等待录入。
12. 顶部“重置演示签表”可随时回到第 1 步前的状态。

### 用 curl 复现核心纠错

```bash
# 预览改判（allowed=false，blocked 含 r2m0、r3m0）
curl -s localhost:8080/api/brackets/demo-13/preview -d \
  '{"round":1,"index":1,"scoreA":15,"scoreB":13}'
# 直接提交 -> 409 blocked
curl -s -i localhost:8080/api/brackets/demo-13/entries -d \
  '{"round":1,"index":1,"scoreA":15,"scoreB":13}'
# 逐场撤销
curl -s localhost:8080/api/brackets/demo-13/revert -d '{"round":3,"index":0}'
curl -s localhost:8080/api/brackets/demo-13/revert -d '{"round":2,"index":0}'
# 再预览 -> allowed=true，然后提交
curl -s localhost:8080/api/brackets/demo-13/entries -d \
  '{"round":1,"index":1,"scoreA":15,"scoreB":13}'
```

## 核心规则（摘要，完整版见 web/static/RULES.html）

- 镜像签位：容量翻倍时在每个旧种子对面放补数种子，
  16 位序列为 `1,16,8,9,4,13,5,12,2,15,7,10,3,14,6,11`。
- 轮空是结构派生状态：槽位补齐自动解除、槽位清空自动重建，不可手工编辑。
- 双空位保持空胜者，向下游传空槽位，系统不凭空生成选手。
- 四态：`pending` 未录入 / `finished` 已确认比分 / `walkover` 弃权 / `bye` 轮空。
- 改判胜者且下游已有确认成绩时，必须从下游向上逐场撤销后方可提交。

## 输入材料与许可

原始输入材料（`REQUEST.md`、`fixtures/sample.json`、`materials.json`）为 CC0-1.0；
本项目代码与生成材料随仓库 LICENSE 发布。
