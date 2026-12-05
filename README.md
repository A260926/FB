# 温控实训的无扰切换调参台

纯软件单回路 PID 温控调参台（JavaScript + Canvas，不连接任何温控仪），用于自动化课程课堂演示。
被控对象固定为**一阶惯性 + 2 秒纯滞后（FOPDT）**，支持参数整定、手自动无扰切换、
执行器饱和回算抗积分累积、采样周期在线变更与两方案同屏对照。

## 运行

```bash
node tools/preview.mjs          # 默认 http://127.0.0.1:8080/
PORT=8090 node tools/preview.mjs
```

打开根路径即交互调参台；第二个标签页是四组教学材料。服务器仅监听 127.0.0.1，
只对白名单路径（`/web/`、`/src/`、`/tests/materials/` 及材料文件）提供静态服务，
带目录穿越校验（见 `tests/server.test.mjs`）。

> 若运行环境的沙箱禁止本地端口绑定（`listen EPERM`），可在自己的机器上执行上述命令；
> 所有算法与页面逻辑均不依赖网络，测试也不需要监听端口。

## 测试

```bash
node --test tests/             # 20 个测试：核心算法 + 四组材料 + 静态服务器 + 导入图
node tools/check-materials.mjs # 原始输入材料可读性检查
```

## 目录结构

```
src/                       与 DOM 无关的核心算法（浏览器与 node:test 共用）
  defaults.mjs             固定模型参数（K=40, τ=10, θ=2s, T0=20）与两套方案
  delay-queue.mjs          纯滞后队列：存真实时间戳 (t,u)，按时间取回 u(t−θ)
  plant.mjs                FOPDT 对象，ZOH 精确离散（非前向欧拉）
  pid.mjs                  理想式 PID：回算抗饱和、测量值微分、手自动无扰切换
  simulator.mjs            单回路耦合、历史记录、采样周期在线变更
  clock.mjs                播放时钟：墙钟→仿真时间，倍率不改变仿真结果
  chart.mjs                轻量 Canvas 折线图（双方案、饱和区间、阶梯 uMax）
web/                       交互页面（index.html / styles.css / app.mjs）
tests/materials/           四组教学材料（页面与测试共用同一份场景代码）
  saturation.mjs           材料一 饱和恢复：回算 vs 无回算贴边时长
  bumpless.mjs             材料二 手自动切换：零跳变 + fixtures 约定反算值
  period.mjs               材料三 周期变更：状态连续、滞后时刻、终值一致
  playback.mjs             材料四 1×/2×/4× 倍率与单步参考逐点一致
tests/*.test.mjs           node:test 断言
fixtures/sample.json       公开开发约定：I = u − Kp·e − D（u=0.4, P=0.1, D=0 → I=0.3）
```

## 关键模型与公式（页面内同样显式展示）

- 连续对象：`τ·dT/dt + (T−T0) = K·u(t−θ)`，参数固定 `K=40, τ=10s, θ=2s, T0=20°C`
- ZOH 离散，`a = e^(−h/τ)`：`T[k+1] = T0 + a·(T[k]−T0) + K·(1−a)·u(t−θ)`
- PID：`u* = Kp·e + I + D`，`u = sat(u*)`，`D = Kd·(PV[k−1]−PV[k])/h`（微分只作用于测量值）
- 积分与回算：`I[k+1] = I[k] + h·(Ki·e + Kb·(u−u*))`，默认 `Kb = Ki/Kp`
- 手动→自动：`I = u − Kp·e − D`（切换瞬间 D=0），输出当拍保持不变

## 三条容易出错的语义（均有测试锁定）

1. **无扰切换**：手动期间积分冻结；切回自动按当前真实输出反算 I，输出跳变断言为 0，
   且反算值与 `fixtures/sample.json` 的公开约定完全相等。
2. **抗积分饱和**：饱和时回算项把积分拉回可行区间；无回算对照回路 100% 时间贴边、
   积分累积到量程十余倍，回算回路可正常脱离饱和且结束时 `u == u*`。
3. **采样周期变更**：`setDt` 只改后续区间长度，温度、积分状态、滞后队列原样保留
   （断言跳变为 0）；队列按真实秒数工作，开环阶跃首个响应点恒落在 `(θ, θ+dt]`。

输入材料许可：CC0-1.0。
