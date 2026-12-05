# 排球教学的轮转与自由人替换板

一块训练用排球轮转板（纯本地、不接入任何正式赛事系统）。把**轮转序号**和**实际接发站位**
分成两层：六个号位按轮转规则推进，实际接发站位可以单独拖开，拖动不改变轮转序号。

## 页面上写明的简化训练规则

1. 获得发球权时全队顺时针轮转一次（6 号位队员轮转到 1 号位发球）；继续发球的一方不轮转。
2. 普通换人按换人组合登记，同一局里该组合只能由固定的原搭档互换，不能换人或换位置。
3. 自由人仅可替换后排队员，不能发球；上场时保留被替队员身份，随其轮转位置一起移动。
4. 自由人轮转到前排或发球位之前必须先换回；自由人在场时不能用普通换人洗掉替换链。
5. 拖动接发站位只改变实际站位，不改变六个轮转序号。
6. 撤销一次得分会同时恢复发球方、轮转、接发站位以及依赖那次轮转的合法性提示。
7. 一局结束后归档本局回放并清空本局替换资格；上一局的逐回合回放仍可查看。

规则同时是服务端 `engine` 的实际判定逻辑（不是只写在页面上的文案），前端只做渲染与请求，
所有冲突由服务端返回 `409` 并附中文原因。

## 两个页面

- 教练编辑页 `/`：记分、撤销、自由人上场/换回、普通换人、接发站位拖拽、局归档、保存与逐回合回放。
- 只读场地图 `/view`：打开已保存的板或查看编辑页当前板，只能按局、按回合回看队形，没有任何编辑控件，
  拖拽也处于禁用状态。

## 技术栈与结构

只用 Go 标准库（`net/http`、`encoding/json`、`embed`、`os`）和原生 JavaScript（ESM，无框架、
无构建步骤、无第三方依赖）。

```
main.go                     HTTP 服务与 JSON API（go:embed 内嵌 web/）
internal/engine/
  engine.go                 领域规则：轮转、自由人、换人搭档链、撤销、局归档、合法性提示
  store.go                  本地 JSON 文件存储（原子写入，防路径穿越）
  demo.go                   一局含自由人和普通换人的示例训练过程（内置自检）
  *_test.go                 领域规则单元测试
main_test.go                经 httptest.Recorder 驱动的 HTTP 端到端测试
web/
  index.html / app.js       教练编辑页
  view.html  / view.js      只读场地图
  board.js                  两页共用的球场渲染与拖拽（纯 ESM）
  styles.css
tools/test-board.mjs        前端纯逻辑的 Node 测试
tools/preview.mjs           原始输入材料预览（开发输入，非目标应用）
```

## 运行

```sh
go run . -addr 127.0.0.1:8080 -data data
```

然后打开：

- 编辑页 http://127.0.0.1:8080/
- 只读场地图 http://127.0.0.1:8080/view

打开编辑页后点「载入示例训练过程」即可看到一局完整演示：普通换人 → 自由人后排替换 →
自由人发球/前排拦截 → 替换链保护拦截 → 原搭档限制拦截 → 接发站位拖动 → 撤局归档 →
新一局换人资格清空。每次操作（含被拦截的尝试）都列在「示例操作日志」表中。

> 注：受限沙箱可能禁止绑定本地端口（`bind: operation not permitted`）。
> 这种情况下测试仍可全部运行，因为 HTTP 测试用 `httptest.NewRecorder` 直接驱动路由，不经过套接字。

## 测试

```sh
go test ./...          # 18 个 Go 测试：引擎规则 + HTTP 端到端
node tools/test-board.mjs   # 前端纯逻辑（占用人、视图归一化、号位分类）
node tools/check-materials.mjs  # 原始输入材料检查（保持可用）
```

关键覆盖点对应需求：

| 需求 | 测试 |
| --- | --- |
| 撤销一次得分同时恢复发球方、轮转与合法性提示 | `TestUndoScoreRestoresEverything` |
| 自由人到前排/发球位拦截与换回 | `TestLiberoFrontRowAndServe`、`TestBlockedScoreLeavesNoSnapshot` |
| 自由人身份保留、替换链不能被普通换人洗掉 | `TestLiberoIdentitySurvivesRotation`、`TestNormalSubCannotWashLiberoChain` |
| 普通换人同局只能原搭档互换 | `TestPairingLockedWithinSet` |
| 站位拖动不改轮转序号 | `TestPlacementDragKeepsRotation` |
| 局结束清空资格但保留回放 | `TestEndSetClearsEligibilityKeepsReplay` |
| 保存后按回合查看当时队形 | `TestStoreRoundTripAndReplay`、`TestAPIFullWorkflow` |
| 公开参考值（[a..f] 顺时针轮转） | `TestRotateCWFixture` |

## 数据模型要点

- `Rotation[6]` 是六个轮转序号（1~6 号位），只有「夺得发球权」会让它顺时针转动。
- `Subs` 是生效中的替换：普通换人挂在固定组合 `PairKey` 上；自由人替换额外保存 `CourtID`
  （被替队员身份），并随轮转一起移动位置。
- `Placement` 是接发站位槽位到队员的映射，独立于 `Rotation`；夺权轮转会把它复位为与号位
  对应的默认排列，教练随后可再次拖开。
- 每个得分生成一个不可变 `Turn` 快照（含当时的轮转、替换、站位、比分、发球方、合法性提示），
  撤销就是回退并整体恢复快照；局结束把全部快照归档进 `Sets`，回放按局 + 回合号查看。

输入材料许可：CC0-1.0。应用代码与输入材料相互独立。
