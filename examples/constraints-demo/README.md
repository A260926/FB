# 像素尺寸约束 · 嵌套布局交互示例

这个示例演示 Golden Layout 在异步内容、Tab 切换和分隔条拖拽场景下的**像素级尺寸约束**能力。
它是 `test/specs/size-constraints-tests.ts` 中真实 DOM / 真实指针事件测试的可交互版本，
布局结构与测试中的夹具一致（root column → main row → editor stack + side column
（toolbar / inspector）→ console stack）。

## 运行

```bash
# 在仓库根目录安装依赖后
npm run demo:constraints          # 启动 webpack-dev-server，打开 http://127.0.0.1:3120
# 或只构建一次，产物在 examples/constraints-demo/dist/（含 index.html 与 demo.bundle.js）
npm run demo:constraints:build
```

开发服务器绑定 `127.0.0.1:3120`。构建产物也可以用任意静态服务器托管
`examples/constraints-demo/dist/`（不要直接用 `file://` 打开时依赖的资源路径以服务器为准）。

## 组件容器报告约束

组件工厂拿到 `ComponentContainer` 后，调用：

```ts
container.reportSizeConstraints({
    minWidth: 320,     // 像素，缺省 0
    maxWidth: 360,     // 像素，缺省 Number.POSITIVE_INFINITY
    minHeight: 300,    // 像素，缺省 0
    maxHeight: Number.POSITIVE_INFINITY, // 缺省 Infinity
});
```

- 报告是**整次原子校验**：任何一个轴非法（负数、NaN、非数字、`min > max`、`-Infinity`
  作为最大值等）都会抛出 `ApiError`，**整份报告被拒绝**，容器保留上一次生效的约束，
  其他面板完全不受影响。
- 约束描述的是 Golden Layout 分配给组件外层盒子的 CSS 像素；嵌套组合时会自动计入
  stack header（顶部/底部 header 占高度，左/右 header 占宽度，按实测尺寸、回退到
  `dimensions.headerHeight = 20`）与 row/column 分隔条（`dimensions.borderWidth = 5`，
  按 splitter 实际尺寸）的占用。

## 示例里可以尝试的操作

1. **切换 Tab**：点击“编辑器”的两个 Tab（长文本编辑器 / 异步长文本），或“工具条”的两个 Tab。
   Stack 只把**当前活动 Tab** 的约束向上传递；隐藏 Tab（`display:none`）的大最小值
   不会挤占空间。切换后布局立即重新分配。
2. **拖动分隔条**：拖动 main row / side column / root column 的分隔条。拖拽过程中
   可行区间按当前像素几何与最新聚合约束实时计算并钳制，不会跳回拖动开始的比例，
   也不会写出负尺寸。
3. **拖拽途中改变约束**：拖动分隔条不松手时，点击工具栏的“收紧最小尺寸 / 放宽约束 /
   恢复初始报告”，或切换 Tab；手柄会从**当前手势位置**重新钳制到新区间。
4. **缩小宿主**：用预设 `640×480` / `520×420` 或输入尺寸后点“应用尺寸”。
   当所有最小值之和超过可用轨道时，对应 row/column 进入明确的**溢出布局**
   （出现 `lm_constraints-overflow` 类、flex 不收缩、容器沿主轴滚动），
   每个面板保住最小值；状态栏会显示 `⚠ 溢出 +Npx 可滚动`。
5. **恢复尺寸**：回到 `1100×720`，溢出类移除，布局恢复到**最后一次可行比例**；
   临时溢出的最小尺寸不会被 `saveLayout()` 保存。
6. **保存 / 重新加载**：点“保存布局”记录当前可行比例，再点“重新加载已保存”
   （内部走 `LayoutConfig.fromResolved(saved)` + `loadLayout`），比例与各面板约束
   （随 `componentState` 持久化）恢复。
7. **模拟异步内容**：点“模拟异步内容”，编辑器约束会分阶段变化（长文到达 → 超长文本
   触发溢出 → 收敛），对应真实业务中异步内容改变 `min/max` 报告的场景。

页面底部的日志区会记录每次报告是否被接受（非法报告会以红色显示拒绝原因），
状态栏实时显示每个 row/column 的子节点实际像素宽度/高度与溢出状态。

页面还暴露了 `window.constraintsDemo`（含 `layout`、`panels`、`refreshStatus`），
可供自动化脚本或控制台检查实际 DOM 尺寸。

## 相关测试

`test/specs/size-constraints-tests.ts` 是上述场景的 karma + Jasmine 版本，
在真实 Chrome 中断言：

- 报告 API 的默认值、原子拒绝与面板隔离；
- 真实 Tab 点击后只传播活动 Tab 约束；
- 嵌套 row/column 沿两轴组合约束并计入 header/splitter；
- 真实 `PointerEvent` 驱动的分隔条拖拽、拖拽中 Tab 切换 / 报告的重算钳制；
- 溢出时真实 `scrollWidth/scrollHeight` 与滚动行为；
- `saveLayout()` → `LayoutConfig.fromResolved()` → `loadLayout()` 后的比例；
- 连续 7 次 Tab 切换后的收敛与稳定性。

运行：

```bash
npm run build        # 生成 dist/types、dist/cjs、test/dist 与 CSS
npm test             # karma + ChromeHeadless 运行全部规格
```
