# 康乐活动室 · 手柄训练台

一个**不含游戏**的双人手柄训练台，用原生 JavaScript（零运行时依赖、零网络请求）实现：

- **玩家一 · 方向指示**：摇杆（逐轴校准 + 径向死区 + 八方位分类）、十字键、键盘方向键/WASD、离线虚拟方向台，共同驱动屏幕罗盘与摇杆叠加图。
- **玩家二 · 动作灯**：手柄按钮 0–3、键盘 `K / L / J / ;`、离线虚拟动作按钮，共同驱动四盏动作灯；同一动作支持多来源同时按住，按来源计数释放。
- **教员台**：重绑按钮（捕获下一次按下沿，重绑期间旧键释放照常收尾）、交换左/右摇杆轴、交换 X/Y 轴、反转 X/Y、径向死区与方向阈值调节、分步校准向导（中心/左/右/上/下逐轴区间）。
- **真实 Gamepad API**：轮询 `navigator.getGamepads()`，按槽位 + 连接代次（generation）隔离会话；断开立即释放该代次拥有的动作与绑定，同槽位新手柄得到 `pad1#g2` 式新命名空间，不继承旧会话。
- **完全离线虚拟设备面板**：Pointer Events 虚拟摇杆/十字键/动作按钮，没有手柄也能完整训练。
- **输入图**：8 个实时节点展示 `原始采样 → 逐轴校准 → 轴变换 → 径向死区 → 方向分类 → 绑定解析 → 多来源持有 → 最终动作`。
- **原始 vs 最终对比**：滚动画布叠加原始轴/校准轴/死区输出曲线与 8 条动作时间条，并有数值差量胶囊；摇杆画布同时绘制原始（琥珀）、校准（青）、最终（绿）三个点。
- **回放器**：录制原始快照 + 动作摘要为纯 JSON，可播放/暂停/拖动/变速、导出/导入；回放把原始快照重新流过完整输入图，并在时间线画布上显示游标。
- **训练材料**：偏心摇杆、多来源同按（与 `fixtures/sample.json` 同构）、槽位复用、重绑收尾四份可播放材料，每份带逐条断言验证。
- **内置测试**：页面“自检”标签、`tests/browser-tests.html`、`npm test`（Node 内置 test runner，零依赖）。

## 快速运行

本项目不需要安装任何依赖。

```bash
# 运行全部核心测试（16 条共享用例 + 材料检查，共 17 项）
npm test

# 启动静态服务器（默认 127.0.0.1:8080，可用 PORT=9000 覆盖）
npm run serve
# 打开 http://127.0.0.1:8080/
# 浏览器内测试页：http://127.0.0.1:8080/tests/browser-tests.html

# 零依赖 DOM 冒烟（fake DOM + vm 加载全部脚本并驱动主循环/材料/接线）
node tools/smoke-dom.mjs

# 公开材料检查（任务环境自带）
node tools/check-materials.mjs
```

也可以直接用浏览器打开 `index.html`：所有脚本都是经典 `<script>`（UMD），不使用 ES Module 跨文件加载，`file://` 下可运行（仅材料卡的 `fetch('fixtures/sample.json')` 在 `file://` 受限时自动回退到内嵌同构常量）。推荐用 `npm run serve` 获得完整功能。

真实手柄使用提示：浏览器要求至少一次用户手势后才暴露 Gamepad——点击页面任意位置或按一下手柄按键即可；也可在“设备 / 虚拟面板”页点“重新扫描”。

## 输入处理的关键约定

来源 ID 是全系统的持有/绑定/清理键，与公开材料 `fixtures/sample.json` 的风格一致：

| 来源 | ID 形式 | 示例 |
| --- | --- | --- |
| 键盘 | `keyboard:<键名>`（优先按 `code` 归一） | `keyboard:k`、`keyboard:arrowup`、`keyboard:;` |
| 手柄（第一代） | `pad<槽位1基>:b<按钮>` / `:stick<n>:dir:<方向>` | `pad1:b0` |
| 手柄（槽位复用后） | `pad<槽位1基>#g<代次>:...` | `pad1#g2:b0` |
| 虚拟面板 | `virtual:<控件id>` | `virtual:p2-actionA`、`virtual:p1-dpad-up` |

### 校准与径向死区

1. 每根轴按各自校准区间 `{min, center, max}` 分段归一：正半程 `(raw-center)/(max-center)`，负半程 `(raw-center)/(center-min)`，两端映射到 ±1，因此中心漂移、左右/上下量程不对称的偏心摇杆也能推满。
2. 二维向量先把方形量程压回单位圆（斜向满推 `(1,1)` → `(√2/2,√2/2)`，模长 1），再做径向死区：`r <= dz` 输出零；否则强度 `t=(r-dz)/(1-dz)` 沿原方向重映射并钳到 ≤1。
3. 性质保证：正向满推 `(1,0)` 与斜向满推 `(1,1)` 的最终模长都为 1——**斜向推满不会比正向更快**，同时方向保持 45°。

### 多来源持有与热插拔

- `HoldRegistry` 以 `(actionId, sourceId)` 为一条持有，动作激活 iff 来源集合非空；重复 press 幂等，release 未知条目 no-op。
- 管线每帧把“当前按住来源 → 当前绑定动作”作为期望集合与登记表对账，天然容忍丢事件、重绑换绑。
- 设备断开时 `Station` 立即按命名空间前缀 `releaseSourcePrefix` + `unbindSourcePrefix` 清理该代次；新代次命名空间不同，槽位复用不继承旧持有/绑定/重绑会话。

### 重绑

`RebindSession` 只捕获下一次**按下沿**；release 边沿照常进入管线对账。捕获后 `BindingMap.rebind(action, newSource, { replacePrefix })` 替换同一设备代次的来源，保留键盘/虚拟/其它设备来源——多来源同按语义不变。

## 目录结构

```
index.html                  单页应用结构（六个标签页 + 校准向导弹窗）
styles.css                  全部样式（无外部字体/图片/CDN）
src/core/                   纯逻辑核心（UMD，浏览器经典脚本与 Node require 共用）
  sources.js                来源 ID 约定与解析/可读标签
  math.js                   逐轴校准归一、径向死区、方向分类、摇杆链
  HoldRegistry.js           多来源持有计数 + 前缀代次清理 + 对账
  BindingMap.js             多对多绑定表 + RebindSession 捕获会话
  Actions.js                动作目录与默认布局（键盘/虚拟/手柄代次）
  DeviceManager.js          槽位 + 连接代次会话管理、快照转换
  InputPipeline.js          帧管线：快照→处理→边沿→绑定→对账→帧
  Recorder.js               记录器、ReplayPlayer、时间线构建
  Station.js                门面：组合以上全部 + ManualFeed + 校准表
  Scenarios.js              四份训练材料脚本、步骤执行器、同步运行/验证
  index.mjs                 核心库 ESM 命名导入桶入口
src/browser/                浏览器层（经典脚本，挂 window.TS）
  dom.js                    hyperscript/选择器/Toast/Canvas DPR 工具
  keyboard-source.js        键盘 Feed（失焦清键）
  gamepad-source.js         真实 Gamepad API 适配 + 模拟手柄接入
  virtual-panel.js          离线虚拟摇杆/十字键/动作按钮
  stage-view.js             动作灯面板、方向罗盘+摇杆画布、设备列表
  graph-view.js             输入图 8 节点实时视图
  comparison-view.js        原始 vs 最终滚动对比图 + 回放时间线图
  calibration-wizard.js      校准向导
  replay-ui.js              回放器 UI/传输/导入导出
  materials-ui.js           材料卡与定时播放器
  selftest.js               页面内自检
  app.js                    总装、主循环、标签页、设置持久化、自动化钩子
tests/
  core-cases.js             16 条共享测试用例（Node 与浏览器共用，UMD）
  core.test.js              node:test 注册入口 + 材料检查
  browser-tests.html        浏览器直接运行的测试页
tools/
  preview.mjs               零依赖静态服务器（npm run serve）
  check-materials.mjs       任务材料检查（环境自带，保留）
  smoke-dom.mjs             零依赖 fake-DOM 冒烟（加载全部脚本驱动真实 app）
fixtures/sample.json        公开最小输入约定（actionA = keyboard:k + pad1:b0）
materials.json / REQUEST.md 任务材料与需求
```

## 自动化驱动钩子

页面加载后在控制台或评测脚本中可用：

```js
window.station;                 // 核心 Station 门面（设备/绑定/持有/管线/记录器）
window.TrainingStation;         // { TS, app, station, press, release, runSelfTests, ... }
window.TS;                      // 全部核心类与浏览器模块

TrainingStation.press('keyboard:k');          // 经手动来源按住（下一帧生效）
TrainingStation.release('keyboard:k');
station.devices.connect({ slot: 0, id: 'FakePad', station: 'p2', buttons: [] });
station.devices.updateSlot(0, { buttons: [{ pressed: true }] });
station.beginRebind('actionA', { acceptKinds: ['button'] });
TrainingStation.runSelfTests();               // 返回 { total, passed, failed, results }
```

Node ESM 侧可 `import { Station, normalizeAxis, runScenarioVerification, Scenarios } from './src/core/index.mjs'`。

## 测试覆盖

`tests/core-cases.js` 的 16 条用例覆盖：标准/偏心轴归一化、径向死区斜向不超速与单调性、完整摇杆链与轴交换、fixture 原样的多来源释放、前缀/代次清理、绑定更换与精确替换、重绑捕获/取消、来源约定解析、槽位代次隔离、管线逐帧对账、热插拔立即释放、重绑端到端收尾、四份材料断言、记录回放 JSON 往返与秒级时间轴、边沿可观察性。`npm test` 另含 `tools/check-materials.mjs` 材料校验，共 17 项全部通过。
