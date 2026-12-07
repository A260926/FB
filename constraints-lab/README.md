# Constraints Lab — 像素级尺寸约束示例与测试

本目录是 Golden Layout 新增的**组件容器像素约束（pixel size constraints）**能力的可交互示例与配套测试。

## 1. 新 API

组件工厂收到的 `ComponentContainer` 新增报告接口：

```ts
import type { SizeConstraintsReport } from 'golden-layout';

container.reportSizeConstraints({
    minWidth: 420,      // 像素；缺省 0
    maxWidth: Infinity, // 像素；缺省 Infinity（无限）
    minHeight: 44,      // 像素；缺省 0
    maxHeight: 56,      // 像素；缺省 Infinity
});

// 当前生效的约束（max 可能为 Number.POSITIVE_INFINITY）
const constraints = container.sizeConstraints;
```

- 报告按**整次校验、整次生效**：非法区间（NaN、负数、`min > max`、非数字）抛出
  `ConstraintReportError`，上一次约束保持不变，其他面板不受影响。
- 组件内容异步变化时（长文本加载、工具条按钮增减）再次调用即可，布局立即重算。
- 事件：`container.on('sizeConstraintsChanged', constraints => ...)`；
  布局管理器在溢出状态变化时发出 `layout.on('constraintOverflowChanged', state => ...)`。

### 约束如何沿树组合

- **Stack 只把当前活动 Tab 的约束传给布局**；隐藏 Tab 的报告照常保存但不参与挤占。
  切换 Tab（`stack.setActiveComponentItem(...)` 或点击 Tab）后立即重新聚合。
- **Row**（主轴为宽）：`minWidth/maxWidth = Σ 子项宽度约束 + (n-1) × splitter 实际厚度`；
  交叉轴（高）取所有子项区间的**交集**（`max(min)`、`min(max)`）。
- **Column**（主轴为高）对称：高度求和并计入 splitter，宽度取交集。
- **Stack** 在活动组件约束上叠加 header 的**实际占用**：上/下 header 加高度
  （优先读 DOM 内联/测量值，回退 `dimensions.headerHeight = 20`），左/右 header 加宽度。
- Splitter 厚度优先取 `splitter.element.offsetWidth/Height`，回退
  `dimensions.borderWidth = 5`。

### 拖动分隔条

拖动会话在每次 `pointermove`（以及 `dragStop`）时，用**当前**两侧实际像素尺寸与
**当前**聚合约束重新计算相邻区间：

```
B ∈ [max(0, before.min, total - after.max),
     min(total, before.max, total - after.min)]
```

指针位移被换算到当前布局帧（Tab 切换/新报告触发的重排会移动流边缘），随后钳制。
因此拖动期间切 Tab 或收到新报告时：指示器从当前手势位置重新钳制，**不会跳回拖动
开始的比例**，也不会写出负尺寸。

### 溢出布局与比例保持

当容器视口小于根树聚合最小值时，`LayoutManager.setSize` 把布局盒放大到最小需求尺寸，
容器加 `lm_constraints_overflow[_x|_y]` 类并切换为 `overflow: auto`——所有面板保住
最小值、容器可滚动。溢出期间**不会改写**任何 `item.size` 百分比，`saveLayout()`
序列化的仍是用户比例；视口恢复可行后按原百分比（最后一次可行比例）重新分配。
保存/加载的标准路径是 `LayoutConfig.fromResolved(layout.saveLayout())` 后
`layout.loadLayout(config)`。

## 2. 可交互示例

```bash
npm install
npm run constraints-lab:serve   # http://localhost:3100
# 或仅构建：
npm run constraints-lab:build   # 产物在 constraints-lab/dist
```

页面左侧控制面板可以：

- 用滑杆/预设按钮**受控改变宿主尺寸**（1100×720 → 480×320），观察溢出徽标、
  滚动条与面板最小尺寸；
- 给工具条 A 增减按钮、给长文 A 增减行、模拟 1.2s 异步内容到达；
- 对当前面板提交**非法区间**，观察整次拒绝与日志；
- 开启“自动连续切 Tab”，观察 doc-1 的三个 Tab（长文 / 宽工具条 / 高文本）切换时
  约束与 DOM 尺寸立即收敛；
- 保存布局（显示比例树）→ 调整 → 加载已保存配置，验证比例恢复；
- 右侧舞台中可直接拖动任意分隔条；拖动过程中用左侧切换 Tab 或触发约束报告，
  可验证区间重算与钳制。

示例源码：`constraints-lab/demo.ts`、`index.html`、`demo.css`、`webpack.config.js`。

## 3. 测试

### Karma + ChromeHeadless（仓库主测试套件，真实浏览器布局）

新增 `test/specs/constraints-tests.ts`，通过仓库既有 Karma 流程运行：

```bash
npm run build          # 生成 dist/types 与 test/dist
npm test               # karma start --single-run --browsers ChromeHeadless
# 或只编译规格：
npm run test:build
```

该规格检查**真实 DOM**（`getBoundingClientRect`）：

1. 报告默认值（max = Infinity）与非法报告整次拒绝、事件、其他面板不受影响；
2. 嵌套 row/column 的精确组合值（725 / 654 等，含 20px header 与 5px splitter）；
3. 1100×720 下实际 DOM 尺寸满足各报告最小值；
4. 仅活动 Tab 约束参与，连续切换立即更新；
5. 缩小到 500×400 进入溢出：类名、`overflow`、`scrollWidth/Height`、根盒 725×654、
   各面板最小尺寸；恢复 1100×720 后比例尺寸回归；
6. 用合成 `PointerEvent` 真实驱动 Splitter/DragListener 拖拽，提交比例，
   `saveLayout()` → JSON → `LayoutConfig.fromResolved` → 新布局加载，
   断言重载后的 DOM 比例；
7. 拖拽途中切换到 minWidth=520 的 Tab，断言分隔条按新区间从当前手势钳制
   （偏移从约 -507 重算到约 -247，而非跳回起点或旧钳制），提交后两侧满足新最小值；
8. 连续 12 次 Tab 切换后回到 A，几何收敛到首次 A 的测量值，重复 `updateRootSize`
   结果稳定。

### Node + jsdom 集成场景（无浏览器/无端口绑定环境的验证）

```bash
npm run build:cjs
npm run test:constraints:jsdom
```

`constraints-lab/run-jsdom-tests.js` 加载真实编译产物 `dist/cjs`，在 jsdom 中驱动
同一套端到端流程（真实树、真实事件链、save/load、切 Tab、拖拽）。jsdom 无布局引擎，
其 `offsetWidth/Height` 被垫片为布局引擎写入的显式内联像素值；真实像素布局以上面的
Karma 规格为准。运行结果写入 `.verify/jsdom-report.json`。

> 注：本任务的执行沙箱禁止绑定 TCP/Unix socket，因此 Karma 与 headless Chrome
> （ProcessSingleton 需要 Unix socket）在该环境中无法启动；jsdom 套件与
> `tsc`/ESLint/webpack 构建已在该环境中全部通过。
