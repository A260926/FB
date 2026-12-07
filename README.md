# 本地接缝配准工作台（Seam Registration Workbench）

服装纸样两条边界沿缺口标记缝合并分配吃势长度的本地工具。原创折线示意见
`fixtures/seam.json`（A 总长 10、B 总长 12、反向配对 0↔12 / 5↔6 / 10↔0）。
只使用 Node 内置模块、SVG 与浏览器原生 ESM，不引入任何曲线或优化库。

## 运行

```sh
node server.mjs
# 打开 http://127.0.0.1:3000/
```

可用环境变量：`PORT`（默认 3000）、`HOST`（默认 127.0.0.1）、
`SEAM_DATA_DIR`（默认 `./data`，版本保存在 `seam-store.json`）。

页面能力：

- 左右并排 SVG 显示 A/B 两条折线；在任一折线上移动/点击即可按弧长联动高亮
  另一侧对应位置（`mapSeamPosition`，两侧查询互逆，支持 reverse）。
- 拖动方形顶点修改轮廓（缺口 `distance` 保持原数值；越界即报具体位置并要求
  显式重新绑定，不做最近点吸附）。
- 拖动菱形缺口到对侧缺口建立/改配，或用右侧下拉框精确编辑；重复配对、交叉、
  越界、零长段、边界不连续等都返回带 `path` 的具体错误。
- 编辑 B 各细分段的 `minRatio/maxRatio/preferredRatio/weight`，实时候选求解；
  候选有效后点「应用候选」才进入当前版本并 `POST /api/versions` 保存到服务端；
  支持撤销/重做（Ctrl/Cmd+Z、Ctrl+Shift+Z）与放弃候选。
- 草稿非法时保留上次成功方案及其版本号，不在新轮廓上绘制旧映射。

## 检查

```sh
sh taskcheck.sh
```

依次运行固定消费者 `node contract-consumer.mjs` 与完整测试
`node --test --test-reporter=tap test/task.test.mjs`（26 个用例）。
测试覆盖同向/反向、不同长度、非轴向折线、触上下界、不可行区间（含目标与
可达 min/max）、交叉/重复/越界/零长段、正反查询互逆、非法草稿后恢复，以及
真实 HTTP 的版本保存与重启重载。HTTP 用例优先绑定 `127.0.0.1:0` 走真实 TCP；
若运行环境禁止 listen，则退化为直接驱动同一个 HTTP handler（存储与跨实例重载
仍走真实磁盘文件）。

## 核心 API（`src/core.mjs`，浏览器与 Node 共用同一实现）

```js
import { fitSeam, mapSeamPosition } from './src/core.mjs';

const result = fitSeam(seamInput);
// { segments, knots, errors }
// 成功：errors=[]；segments 每项含 { index, from, to, originalLength,
//   minRatio, maxRatio, preferredRatio, weight, ratio, targetLength,
//   intervalIndex, atLowerBound, atUpperBound }
// knots 按 A 弧长递增：{ aDistance, bDistance, aId, bId, matchIndex }
// 失败：segments/knots 为 []，errors 为结构化错误（code/message/path + 数值）。

mapSeamPosition(result, { side: 'a', distance: 2.5 });
// -> { otherDistance }   （side 只能是 'a' | 'b'，distance 限定该侧弧长区间）
```

求解方式：每个相邻配对缺口区间独立满足 `Σ l_i = T` 与
`d_i·minRatio ≤ l_i ≤ d_i·maxRatio`，最小化
`Σ weight_i·(l_i/d_i − preferredRatio_i)²`；用拉格朗日水位夹逼
`r_i(t)=clamp(pref_i − t·d_i/weight_i, min_i, max_i)` 配合二分与牛顿细化。
所有比例下界 > 0，映射严格单调；计算全程使用原始浮点值，判据为
绝对 1e-9 + 相对 1e-9，不先四舍五入长度。区间不可行时错误中给出
`targetLength / minLength / maxLength`，不返回近似接齐结果。

## HTTP 接口

- `GET /api/state`：当前版本 + 版本摘要列表（首次以 `fixtures/seam.json` 播种）。
- `GET /api/versions`：全部版本（含 seam 与 plan）。
- `POST /api/versions`：`{ seam, label? }`，服务端 `fitSeam` 校验通过才落盘，
  返回 `{ ok, version }`；非法返回 400 `{ ok:false, errors }`。
- `GET /api/versions/:id`：单个版本。
- `POST /api/restore`：`{ id }` 切换当前版本指针。
- 静态：`/`、`/app.js`、`/styles.css`、`/src/core.mjs`、`/fixtures/seam.json`。
