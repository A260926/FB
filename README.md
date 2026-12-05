# 定向越野的分叉路线公平编排（离线）

离线网页 + Go 标准库求解器，用于定向越野社团训练接力的分叉路线编排：给每队每棒分配一条从起点到终点的合法路线，使**整队跑完后每一训练段的累计使用次数在各队之间完全相同**。本项目不是导航系统，也不是报名系统；不联网、不依赖外部素材。

## 运行

```sh
GOCACHE="$TMPDIR/gocache" go run ./cmd/forkrelay -addr 127.0.0.1:8080
# 打开 http://127.0.0.1:8080/
```

页面与全部 JavaScript 通过 `go:embed` 编译进单一二进制；Go 端只用标准库，且从不发起外部请求。默认只监听回环地址。

## 领域规则

- **硬上限**：8 队、4 棒、30 条训练段。校验失败会返回 `Issue` 列表而不是求解。
- **路线**：每棒从起点到终点的**简单路线**（不重复检查点）；每次通过都记录训练段编号与方向。
- **方向必须显式声明**：每条训练段必须写 `forward` 和/或 `reverse`，缺失即为校验错误。求解器绝不默认某段可以反向使用。
- **编号先于几何**：几何重合但编号不同的训练段是两条独立资源，使用次数分别统计；路线编号 `L{棒}:{边}{f|r}>...` 也按编号区分。同一段能否反向，完全由 `directions` 决定。
- **公平**：按**逐段累计使用次数**判定，等价于所有队在所有段上的 count 向量相同；总距离相等**不是**公平的判定依据，页面会显式提示总距离相等但段次不均衡的情况。
- **禁连**：`forbiddenPairs` 是**有向**二元组 `(before, after)`，只在同一棒内禁止该顺序连续通过；`(after, before)` 是另一条约束，需另行声明。禁连在路线枚举阶段即生效，因此也影响锁定合法性。
- **锁定**：`locks` 把某队某棒钉在一条具体路线。求解器**永不**自动改写、删除或放宽锁定；无解时返回 `status=unsat`，并在 `conflicts`、`unbalancedEdges` 中列出冲突项与失衡路段。

### 无解报告

- `conflicts.individuallyBlockingLocks`：单独释放其中任一条即可恢复公平的锁定。
- `conflicts.minimalReleaseSet`：一组**包含极小**的候选释放集合（仅供教练确认，系统不会自动执行）。
- `conflicts.intrinsicUnfairness`：即使释放全部锁定也不存在公平组合，说明问题来自课程本身。
- `unbalancedEdges`：逐段列出各队次数、差值与共同可取值，并区分“锁定迫使 / 冲突锁定 / 组合选择 / 课程本身”。
- `reference`：锁定不变时最接近公平的合法组合，仅用于解释，不是求解结果。

## 接口

`POST /api/validate`、`POST /api/routes`、`POST /api/solve`，请求体为 `{"scenario": ...}`；`GET /api/health`、`GET /api/fixtures`、`GET /api/fixtures/{name}`。场景格式见 `fixtures/*.json`。

## 测试

```sh
sh tools/test.sh
```

- Go：模型校验、路线枚举（方向、禁连、几何重合独立编号）、公平求解、锁定冲突、无解诊断、所有内置 fixture 的预期结果。
- JavaScript：状态变更、SVG 几何（含重合段分开绘制与反向路径）、面板渲染、锁定网格、报告渲染、预演时间线。

## 示例

| fixture | 用途 |
| --- | --- |
| `fixtures/fair_swap.json` | 两棒共享四段，互换分叉后每段被每队使用一次（公平参考解） |
| `fixtures/equal_total_unbalanced.json` | **反例**：总距离完全相等（每队 720 m）但逐段次数失衡；锁定被原样保留 |
| `fixtures/solve_lock_conflict.json` | 锁定导致无解，给出单条阻塞锁定与最小释放候选 |
| `fixtures/forbidden_pair.json` | 禁连使预设锁定路线非法，报告 `invalid-lock-route` |
| `fixtures/reverse_direction.json` | 仅反向段与几何重合的独立编号段 |
| `fixtures/three_teams_four_legs.json` | 3 队 4 棒的组合求解 |
| `fixtures/max_eight_teams.json` | 8 队 4 棒 20 段，各队拿到互不相同的公平分叉组合 |
| `fixtures/symmetric_control.json` | 对称控制：无锁定且课程对称时必然公平 |

`fixtures/sample.json` 与 `materials.json` 是题目自带的原始输入材料，保留不动；示例下拉框不会把它们当作可载入场景。

## 测试覆盖要点

- 方向仅反向、双向、未声明（未声明在校验阶段即拒绝）。
- 禁连有向性：只禁 `(前,后)`；反序路线仍存在。
- 禁连与锁定互动：锁定命中被禁路线 → `invalid-lock-route`，不替换锁定。
- 几何重合段：不同编号生成不同路线与不同段次统计。
- **总距离相等但段次失衡反例**：`unsat` + `equalTotals=true` + `countsEqual=false` + 4 条失衡路段。
- 锁定冲突：单条阻塞锁定、最小释放候选、非法锁定、跨棒错误锁定。
- 每队拿到不同分叉组合（`fairness.distinctAssignments` / `allDistinct`）。
- 8 队 4 棒 20 段并发求解与确定性输出。

## 目录

```
cmd/forkrelay/       HTTP 服务入口（离线）
cmd/solvecheck/      开发用：打印单个场景的求解摘要
internal/model/      JSON 模型与结构校验
internal/route/      合法简单路线枚举（方向 + 禁连）
internal/fair/       profile 组合、交集公平判定、冲突与失衡诊断
internal/httpapi/    JSON 接口与静态资源（httptest 覆盖）
web/                 离线编辑器（SVG 画布 + 面板 + 逐队逐棒预演）
fixtures/            合成场景（嵌入二进制）
tools/               test.sh；保留原有的材料检查与预览脚本
```

## 许可

原输入材料与通用脚手架为 CC0-1.0；新增实现同样以 CC0-1.0 发布，见 LICENSE。
