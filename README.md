# 原创合成织造输入与完整求解契约
此数据仅模拟升综式织造草图，不连接机械。warp列、pick行均从0开始。threading[warp]指定此经线属于哪个综框；tieup[treadle][shaft]为0或1，表示此踏板是否提升该综框；treadling[pick]指定该纬次只按一个踏板。成布格cloth[pick][warp]=tieup[treadling[pick]][threading[warp]]，1表示经线在上，0表示纬线在上。不做真实织物力学或图形渲染算法。

GET /api/project返回当前草图。POST /api/solve接受{target:矩形0/1/null数组,locks:{tieup:[{treadle,shaft,value}],treadling:[{pick,treadle}]}}，基于当前threading和原始tieup/treadling求候选，不写回当前草图。null格无要求，其余格必须满足。locks要求指定位置为指定值，不一定等于原值。cost=与当前tieup不同的位数+与当前treadling不同的纬次数；返回全局最小cost。多个最优解按踏板优先、综框次优先展开的tieup位串字典序，再按treadling数字数组字典序取最小，0先于1。成功返回{feasible:true,cost,proposal:{tieup,treadling},cloth}；不可实现返回{feasible:false,reason,contradictionRows:[...]},不提供猜测候选。contradictionRows至少含一组使失败可复查的目标纬次，不要求最小核；普通非法输入返回422。

支持1..4综框、1..4踏板、1..12纬次、1..24经线；超出范围明确422，不以超时返回不可实现。同综框经线在同一纬次必须同上同下，故目标同一行对同综框列给相反值必不可实现。treadling锁定与tieup锁定共同参与，不能先独立求每一行再拼成可能不一致的踏盘。POST /api/apply接受整个proposal并校验后替换当前tieup/treadling，不能改threading或尺寸。GET /api/export给完整项目，用相同格式重载。

样例当前成布是两种交替行。target要求第0/2纬经线全在上，第1/3纬保持原行；只需把tieup[0][1]从0改1，最小cost=1，treadling不变。这里只给输入和独立小样例期望，不提供求解算法。起点只读API和页面，其余API明确501。

## 启动与操作

只用 Go 标准库与原生浏览器界面，无 npm、无 module 依赖、不连接真实机械。

```bash
# 启动服务（默认监听 127.0.0.1 的随机端口，进程启动时打印 APP_URL）
go run .

# 指定端口
APP_ADDR=127.0.0.1:8080 go run .

# 构建后运行
go build -o loom-app .
APP_ADDR=127.0.0.1:8080 ./loom-app
```

浏览器打开打印的 `APP_URL`，同一工作面有四个联动区域：

- **穿综**：每根经线选综框；点按、↑↓ 或数字键修改。列与成布列按经线编号对齐。
- **踏盘矩阵**：点按翻转 `tieup[treadle][shaft]`；Shift+点击 / 右键 / L 键（或开启“锁定模式”后点按）切换该踏盘位锁定，锁定格不可改。
- **逐纬踏板**：每个纬次选一个踏板；点按、↑↓ 或数字键修改，同样可锁定整个纬次的踏板。
- **目标层 / 实际成布**：目标格在 `null（不约束）→ 1（经在上）→ 0（纬在上）` 间循环；成布完全按
  `cloth[pick][warp]=tieup[treadling[pick]][threading[warp]]` 逐格计算，无预制图片。点选成布格
  （方向键移动选区）会显示它由哪根经线、哪个综框、本纬哪个踏板共同决定。

任一设计项修改后其余区域立即反映同一设计，并回传服务端保持逐格一致。顶部按钮：

- **求解最小改动候选**：对当前目标层与锁定调用 `POST /api/solve`。候选只预览，不改当前设计；
  不可实现时给出原因与受影响纬次，不返回近似图。
- **应用候选 / 取消预览**：只有明确应用才写回；取消则原设计原样保留。预览期间禁止编辑。
- **导出 / 导入 JSON**：导出完整项目（设计、目标、锁定），导入时服务端重新校验，可用同一格式重开。

### HTTP API

| 方法与路径 | 作用 |
| --- | --- |
| `GET /api/project` | 当前完整草图 |
| `POST /api/solve` | 入参 `{target, locks}`，固定 threading 与尺寸，全局最小改动候选，不写回 |
| `POST /api/apply` | 入参整个 `proposal`，校验（含锁定）后替换当前 tieup/treadling，不改 threading 与尺寸 |
| `GET /api/export` | 导出完整项目 JSON |
| `POST /api/import` | 同格式完整项目重载，非法尺寸/索引/取值返回 422 |

非法尺寸、越界索引、非 0/1/null 取值、冲突锁定一律 `422`；尺寸超出 4 综框 / 4 踏板 / 12 纬次 / 24 经线
也是 `422`，不会以超时伪装成无解。

### 求解器如何保证全局最优

踏盘最多 4×4=16 位，枚举全部踏盘（按“踏板优先、综框次之”的位串字典序，0 先于 1）；给定踏盘后，
每个纬次的踏板选择相互独立地取满足目标的最小代价选项，代价相同时取最小踏板号（即 treadling 数字数组
字典序最小）。同一踏盘被所有纬次共享，枚举覆盖共享踏盘，因此不是逐行各自拼踏板。代价
= 与当前 tieup 不同的位数 + 与当前 treadling 不同的纬次数；同代价按 README 约定的字典序取唯一候选。

### 测试与自检

```bash
go test -count=1 -v . -run '^TestEditor(Target|RoundTrip|Failure|Integration)$'
node --test tests/editor.test.mjs
bash sanity/target.sh
```

- `editor_target_test.go` 的四组测试覆盖契约样例、apply/export/import 往返、422 与无解原因、
  锁定可实现、同代价候选、同综框矛盾、非方形尺寸。
- 小尺寸最优性由 `bruteForceReference` 独立联合穷举（遍历全部踏盘 × 全部 treadling 组合）对照，
  不调用生产求解器生成期望。
- `tests/editor.test.mjs` 用 Node 内置测试器检查设计到成布的计算与界面状态模型。
- `fixtures/examples.json` 是五个可人工复查的交互样例（锁定可实现、锁定无解、同代价候选、
  同综框矛盾、非方形尺寸）。
- `sanity/consumer.mjs` 会真实构建并启动服务做端到端校验，需要本机允许监听 TCP 端口。

