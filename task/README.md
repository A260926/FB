# Mesh2D 显式轮廓（切角 / 开孔）扩展与验证

本目录是对 STK `Mesh2D` 的任务扩展与证据/验证流水线。库代码改动只有：

- `include/Mesh2D.h` — 新增显式轮廓 API、方向枚举与轮廓引擎状态；
- `src/Mesh2D.cpp` — 新增轮廓散射引擎、原子安装与状态迁移；旧 `tick0/tick1`
  非对称边界路径**逐行保留**，未安装轮廓时行为与原版完全一致。

## 1. 模型（与任务规格逐条对应）

速度结点网格为 `[0, NX-2] × [0, NY-2]`，即结点列数 `W = NX_-1`、行数
`H = NY_-1`（构造 `Mesh2D m(NX, NY)` 后 `W = NX-1`）。

每个活动结点 `(x,y)` 有四个方向端口，方向编号：

| d | 常量 | 邻居 |
|---|---|---|
| 0 | `GRID_NEG_X` | `(x-1, y)`（西 / -x） |
| 1 | `GRID_POS_X` | `(x+1, y)`（东 / +x） |
| 2 | `GRID_NEG_Y` | `(x, y-1)`（南 / -y） |
| 3 | `GRID_POS_Y` | `(x, y+1)`（北 / +y） |

扁平数组布局：`mask[y*W + x]`（非 0 即活动）；
`refl[(y*W + x)*4 + d]` 为该结点该方向的反射系数，必须有限且 ∈ [-1,1]。

每拍散射（`Mesh2D::tickContour`）：

```
v[i]      = 0.5 * (in[i,0] + in[i,1] + in[i,2] + in[i,3])
out[i,d]  = v[i] - in[i,d]
若 (i,d) 的相邻格点活动：  nextIn[neighbor, opposite(d)] = out[i,d]   # 延迟一拍交换
否则：                     nextIn[i,d] = OnePole(i,d).tick(out[i,d])
                          # OnePole pole 固定 0.05，gain = refl[i,d]
```

双缓冲交换使合法相邻端口的波恰好延迟一拍；缺邻居方向（外框、切角斜边、
孔边）各有**独立** `OnePole`。相邻格点可以有不同朝向的边界，因为系数与
滤波器都是逐结点、逐方向的。孔格点不分配任何被读取的状态路径：轮廓引擎
使用独立向量，访问前一律查活动掩码，绝不回退到旧 `vxp_/...` 数组。

### 换轮廓的状态迁移（两次 tick 之间调用 `setContour`）

- 校验全部通过后才改状态；任何非法参数（空指针、尺寸不符、NaN/Inf、
  系数超出 [-1,1]）返回 `false` 并保留整个旧现场（含波变量与滤波器状态）。
- 新旧网格尺寸相同且结点 `(x,y)` 仍活动、该方向连通性（有无活动邻居）
  不变 → 端口身份不变：保留当前来波 `cIn`；边界端口连同 `OnePole`
  延迟状态一起保留（仅刷新 pole/gain）。
- 新出现的结点/端口、连通性改变（内部边 ↔ 边界、邻居出现/消失）→
  来波清零、对应 `OnePole.clear()`，新边从静止开始，不沿用旧滤波状态。

## 2. 新增公共 API（`stk::Mesh2D`）

```cpp
bool setContour(const unsigned char* active, const StkFloat* reflect); // 主入口
bool setContour(const bool* active, const StkFloat* reflect);
bool setContour(const char* active, const StkFloat* reflect);
bool setContour(const int* active, const StkFloat* reflect);
bool setContour(const std::vector<unsigned char>& active,
                const std::vector<StkFloat>& reflect);
bool setContour(const std::vector<bool>& active,
                const std::vector<StkFloat>& reflect);
bool setContour(const std::vector<char>& active,
                const std::vector<StkFloat>& reflect);
bool setContour(const std::vector<int>& active,
                const std::vector<StkFloat>& reflect);
bool setContour(const std::vector<unsigned char>& active,
                const std::vector<float>& reflect);

bool hasContour() const;
void clearContour();                 // 回到旧矩形非对称边界路径
bool isGridActive(int x, int y) const;
StkFloat gridReflection(int x, int y, int d) const;
std::vector<unsigned char> contourMask() const;
std::vector<StkFloat> contourReflections() const;

void strikeGrid(int x, int y, StkFloat amplitude);   // 孔点/越界静默忽略
StkFloat sampleGrid(int x, int y) const;               // 最近一拍该结点速度；孔=0
StkFloat strikeGridTick(int x, int y, StkFloat amp);  // 敲击+推进一拍，返回该点速度
void setGridSamplePosition(int x, int y);              // contour 模式 tick() 的输出格点
int gridSampleX() const; int gridSampleY() const;

// 别名：setMask / setExplicitContour；strike / hit / strikeAtGrid / hitGrid；
//       sample / gridSample / gridVelocity / sampleAtGrid
```

`strikeGrid` 沿用旧 `noteOn` 的两口耦合约定：脉冲加到该结点的 `-x` 与
`-y` 两个入射通道（下一拍散射生效）。轮廓启用时标量 `tick()` 推进一轮
轮廓散射，返回 `setGridSamplePosition` 所指格点的结点速度（默认
`(W-1,H-1)`，孔点返回 0）；`tick(StkFrames&, channel)` 与 `inputTick`、
`energy`、`clear` 均已分流适配。未启用轮廓时所有旧调用（`setNX/setNY`、
`noteOn`、标量/StkFrames `tick`、`controlChange`）走原代码路径。

## 3. 复现验证

```bash
bash task/run_all.sh        # 一键：基线探针 + API 冒烟 + 演示 + Python 逐格参考对比
```

依赖：`c++`（C++11）、`python3`（仅标准库）。脚本等价于依次执行：

```bash
bash task_baseline/baseline.sh
c++ -std=c++11 -O2 -Wall -Iinclude task/api_smoke.cpp \
    src/Mesh2D.cpp src/OnePole.cpp src/Stk.cpp -o task/out/api_smoke
task/out/api_smoke
c++ -std=c++11 -O2 -Wall -Iinclude task/drum_demo.cpp \
    src/Mesh2D.cpp src/OnePole.cpp src/Stk.cpp -o task/out/drum_demo
task/out/drum_demo task/out
python3 task/ref_mesh.py task/out
python3 task/compare.py task/out
```

`task/api_smoke.cpp` 覆盖：非法参数原子性（失败后轨迹与对照逐样本相同）、
孔/屏障门控、系数 ±1/0 极值稳定性、重装轮廓在 K=0/1/2/3/7 奇偶相位下
与未编辑基线**逐样本相等**、StkFrames、旧 API 兼容与 `_STK_DEBUG_` 编译。

## 4. 产物（`task/out/`）

- `EVIDENCE.md` — 自动生成的对比与到达/尾音指标表（结论见 `REPORT.md`）。
- `l_shape.csv` / `hole.csv` / `rect_holepts.csv` — L 形、带孔、同点矩形
  的两个取样点逐拍结点速度（17 位有效数字）。
- `l_probe*.wav` / `hole_probe*.wav` — 四个取样点的 44.1 kHz 16-bit 尾音。
- `barrier.csv` / `ref_barrier.csv` — 完整孔列分隔两岛的不传声证明。
- `parity_base.csv`、`parity_same_k{2,3}.csv`、`parity_chamfer_k{2,3}.csv`、
  `parity_barrier_k120.csv` 及对应 `ref_*.csv` — 单/双缓冲轮次换轮廓。
- `grid_cpp.csv` / `ref_grid.csv` — 短脉冲后 24 拍 × 121 格的逐格速度转储。
- `ref_mesh.py` 本身就是那份“逐格更新的短参考”（独立实现，约 200 行）。
- `run.log` — 最近一次完整流水线日志（`ALL_TASK_CHECKS_OK`）。

最近一次运行：C++ 与 Python 逐格参考在全部 10 组轨迹 + 2904 个格点上的
最大偏差 ≤ `5e-17`（机器精度）；屏障右岛 4096 拍严格为 0；同轮廓奇偶
重装与基线差为 0。
