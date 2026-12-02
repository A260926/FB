# 精确内切圆中心线（Medial Axis / Centerline）

本目录在 PolyPartition 之外新增了一个**与三角剖分完全无关**的 C++17 模块，
从一条简单、无孔、逆时针的多边形边界直接计算真正的内切圆中心线（中轴）：

- `src/centerline.h` / `src/centerline.cpp`：核心接口与精确算法（仅依赖标准库）。
- `src/centerline_svg.h` / `src/centerline_svg.cpp`：把结果写成 SVG
  （抛物线弧输出为**精确二次贝塞尔路径**，不是采样折线）。
- `tools/centerline_demo.cpp`：自测程序 + 三个手算样本 + 凹口距离审计 +
  旋转/起点/三角剖分不变性 + 拒绝路径 + 网格完备性对照 + SVG 生成。
  （放在 `tools/` 而非 `test/`，避免与 PolyPartition 原有 `test/test.cpp`
  的 `main` 在 SCons 的 `test/*.cpp` 通配构建中冲突。）
- `task_support/centerline_check.sh`：一条命令完成编译、全部检查、SVG 输出，
  并顺带回归原始 PolyPartition baseline。

```bash
bash task_support/centerline_check.sh
# 等价于：
c++ -O2 -std=c++17 -Wall -Wextra -I src \
    tools/centerline_demo.cpp src/centerline.cpp \
    src/centerline_svg.cpp src/polypartition.cpp \
    -o build/centerline_demo
./build/centerline_demo artifacts
```

运行后 `artifacts/` 下生成：

| 文件 | 内容 |
| --- | --- |
| `square.svg` | 边长 4 正方形：中心四叉对称分叉（4 条直线段 + 中心 4 度结点 + 4 个半径 0 凸角末端） |
| `rectangle.svg` | 4×2 长方形：y=1、x∈[1,3] 的等半径（r=1）中央直线 + 4 条角平分分支、两个三度结点 |
| `notch.svg` / `notch_labeled.svg` | 凹口六边形（`task_support/baseline.cpp` 同一组点）：含一条**真实抛物线弧** `E0 ↔ V3` |
| `notch_rotated.svg` | 同一凹口旋转 0.73 rad 后的结果（空间曲线不变） |
| `notch_distance_audit.txt` | 沿抛物线 5 个内部位置到全部 6 条原边的逐边距离表 |

## 接口

```cpp
#include "centerline.h"
using namespace cl;

std::vector<Vec2> poly = {{0,0},{4,0},{4,2},{2,1},{1,3},{0,2}};

// epsilon 必须是有限正空间容差；默认值 = 1e-8 * 包围盒对角线
double eps = defaultEpsilon(poly);          // 该样本对角线 = 5 -> eps = 5e-8

CenterlineResult r = computeCenterline(poly, eps);   // 失败时 r.status != Ok
// 或使用默认 epsilon：
CenterlineResult r0 = computeCenterline(poly);

if (!r.ok()) {
    // Status::InvalidArgument / InvalidPolygon / NumericalFailure ...
    std::cerr << statusName(r.status) << ": " << r.message << "\n";
    return;
}

for (const Arc& a : r.arcs) {
    // 解析曲线：center(t) = q0 + q1*t + q2*t^2 （q2==0 即直线）
    // 半径：r(t) = |rc0 + rc1*t + rc2*t^2|  或 sqrt(rc0+rc1*t+rc2*t^2)
    auto fname = [](const FeatureRef& f) {
        return std::string(f.kind == FeatureKind::EdgeInterior ? "E" : "V") +
               std::to_string(f.index);
    };
    std::cout << "arc " << a.id
              << " kind=" << (a.kind == CurveKind::Parabola ? "parabola" : "line")
              << " features=" << fname(a.featureA) << " + " << fname(a.featureB)
              << " parameter [" << a.tMin << ", " << a.tMax << "]"
              << " direction " << a.startNode << " -> " << a.endNode << "\n";

    for (double u : {0.0, 0.25, 0.5, 0.75, 1.0}) {   // u∈[0,1] 归一化参数
        Vec2 c = a.pointAt(u);        // = a.pointAtT(tMin + u*(tMax-tMin))
        double rad = a.radiusAt(u);   // 该点最大内切圆半径 = 到原轮廓最近距离
        (void)c; (void)rad;
    }
}
```

也可以按弧 id 查询：

```cpp
Vec2 center; double radius;
r.queryArc(arcId, /*u=*/0.5, center, radius);
```

图结构：`r.nodes[i]` 是共享结点（三次及以上分叉点，或凸角处半径为 0 的末端），
`Node::arcs` 列出关联弧；同一个几何交点在结果中只有一个 `Node::id`
（弧端点经并查集按空间容差聚类）。

### 失败不覆盖上次结果

事务式接口只在成功时写入 `out`，任何失败都保持调用方原有结果不变：

```cpp
CenterlineResult last;
bool ok = computeCenterline(goodPoly, eps, last);   // 成功才替换 last
bool ok2 = computeCenterline(badPoly, eps, last);  // 失败：last 仍是上一次成功结果
```

有状态封装 `CenterlineSolver` 同样保留 `lastResult()`：

```cpp
CenterlineSolver solver;
solver.build(poly);                 // 默认 epsilon
solver.build(poly, 1e-9);           // 显式 epsilon
if (!solver.build(badPoly)) {
    solver.lastResult();            // 仍是上一次成功结果
    solver.lastError();             // 失败原因
}
```

### SVG 输出

```cpp
#include "centerline_svg.h"
SvgOptions opt;
opt.title = "My polygon centerline";
opt.drawNodeIds = true;             // 可选：结点编号、* 标记凸角末端
opt.drawFeatureLabels = true;       // 可选：每弧标注两项特征（E_i 边内部 / V_i 顶点）
writeCenterlineSvg("centerline.svg", r, opt);
// 或 std::string svg = centerlineSvg(r, opt);
```

## 数学定义与算法

**中心线定义**为多边形内部所有“到原始边界的最近距离由至少两个不同边界特征
同时取得”的点的闭包（最大内切圆圆心轨迹；凸角处半径 0 的端点显式保留）。
距离只对**原始输入顶点数组**计算，PolyPartition 的任何三角剖分边都不是轮廓。

特征集为 `2n` 个：

- `EdgeInterior(i)`：原边 `V_i -> V_{i+1}` 的**开内部**；只有当正交投影落在
  边内部时，距离才是到支撑直线的垂距；
- `Vertex(i)`：原输入顶点 `V_i` 作为点特征。相邻两条边端点处的同一个顶点
  在特征集中只出现一次。

每一对特征生成一条解析等距曲线：

| 特征对 | 等距曲线 |
| --- | --- |
| 边内部 + 边内部 | 两条角平分**直线**（无向距离的两个符号分支；平行边取中线），参数为单位弧长 |
| 边内部 + 顶点 | 以该边支撑线为准线、该顶点为焦点的**真抛物线**；参数 t 取边上的投影坐标，`q(t)=A+t e+V(t)n`，`V(t)=((t-fu)^2+fv^2)/(2 fv)` |
| 顶点 + 顶点 | 垂直平分线**直线**，半径表达式为 `sqrt(h^2+t^2)` |
| 边与其自身端点顶点 | 退化情形（焦点在准线上）；简单多边形中该对没有活动的边内部定义域，不产生弧 |

沿每条曲线，对其余每个第三特征求解 `d_c(t)^2 - r(t)^2 = 0`（次数 ≤ 4 的
多项式；先做平方自由约化，再用 Sturm 序列隔离实根、二分/Newton 精化）。
所有事件参数排序后把曲线分成区间；每个区间用中点判定：

1. 点必须在原多边形内部（射线法，只使用原边）；
2. 该对特征确实活动，且解析半径与特征距离一致；
3. **没有任何第三特征比标记特征更近**（数值松弛远小于 epsilon）。

因此每条保留弧的参数区间端点恰好是“第三特征追平/变得更近”的事件
（或边投影活动边界、凸角 r=0 端点）；弧在第三特征越过的位置被精确分段或停止，
不会把一段被更近边遮挡的抛物线保留下来。所有弧端点再按几何位置聚类成统一结点。

### 容差与数值失败

- `epsilon` 是对外查询精度契约（默认 `1e-8 * 包围盒对角线`，对角线必须为正）；
  返回曲线本身是解析的，双精度下误差约 `1e-14` 量级，优于任何合理 epsilon。
- 内部使用与坐标尺度挂钩的分辨率：同事件聚类 `merge ≈ 1e-11·diag`
  （并含浮点舍入地板），不同结点的可靠分辨带 `resolve ≈ 1e-9·diag`。
- 出现以下情况时返回 `Status::NumericalFailure` 而不是猜测拓扑：
  多项式根无法可靠隔离、同一结点半径不一致、两个不同结点近到分辨带内、
  图不连通、出现重叠重复弧、或自检契约失败。**不会**把无法区分的分叉任意合并。

### 输入校验（明确拒绝）

- 坐标必须全部有限；顶点数 3..64；
- 包围盒对角线必须为正；
- 拒绝零长度边（重复相邻顶点）；
- 拒绝相邻共线边（相对叉积阈值 `1e-12`）；
- 要求有向面积为正（逆时针）；
- 拒绝自交/非相邻边接触；
- `epsilon` 必须有限且严格为正。

## 验证结果（`centerline_demo`，180860 项检查全部通过）

- **正方形**：精确得到 4 条直线弧、5 个结点；中心 `(0.5,0.5)` r=0.5 为
  四弧共用结点；4 个凸角为 r=0 末端；`(V0,中心)` 弧在 u=0.5 处查询为
  `(0.25,0.25), r=0.25`。边长 4 版本中心 `(2,2), r=2`。
- **长方形 4×2**：5 弧 6 结点；中央 `E0+E2` 弧为 y=1、x∈[1,3]、
  半径恒为 1 的等半径直线；`(1,1)`、`(3,1)` 为两个三度结点；4 个凸角末端。
  10×2 版本脊柱为 x∈[1,9]。
- **凹口样本**（`(0,0),(4,0),(4,2),(2,1),(1,3),(0,2)`）：得到 9 弧 10 结点。
  关键抛物线弧 `E0 ↔ V3(2,1 凹角)` 的原生参数区间为
  `t ∈ [(5-√5)/2 ≈ 1.38197, √5 ≈ 2.23607]`——两端正是相邻边 E3/E2 的
  投影到达凹角顶点的等距事件（真实抛物线，不是角平分折线；中点相对弦的
  矢高 0.091）。在 5 个内部位置对全部 6 条原边逐个量距，
  `min_i dist(q,E_i)` 与弧半径之差为 0.000000（见
  `artifacts/notch_distance_audit.txt`）；在弧两端外侧沿同一解析曲线迈出
  一小步，立即有第三边更近，证明分段/停止位置正确。
- **不变性**：旋转 0.73 rad、循环改变数组起点（k=1,2,4）、旋转+换起点组合、
  以及先用 PolyPartition 的 `Triangulate_EC`/`Triangulate_OPT`
  （各 4 个三角形、剖分不同）再计算，空间曲线点云/结点的最大对称距离均为
  机器精度（阈值 1e-7/1e-8）；换起点后特征下标按循环位移正确重映射
  （k=2 时原 `E0/V3` 变为 `E4/V1`，仍识别为同一条抛物线）。
- **独立完备性网格对照**：用另一套基于特征距离的网格脊线扫描（与解析构造
  独立）在 260..320 网格上收集所有“两特征最近 tie”的脊点，要求全部落在
  返回弧的密集采样上；正方形、长方形、凹口、L 形、十顶点凹星形以及
  **64 顶点**调制多边形（126 弧 127 结点、23 条抛物线、10679 个脊点）
  均 `uncovered=0`。
- **坐标尺度稳健性**：内部先平移到包围盒中心局部坐标系计算、再把结果平移
  回输入坐标系；凹口整体平移 `1e6` 后仍得到相同的 9 弧拓扑，查询误差约
  `1.8e-10`（该坐标量级的双精度 ULP 下限）；缩小到 `1e-4` 时误差约
  `5e-20`；`epsilon=1e-12` 的单位正方形查询误差约 `4e-17`。
- **健壮性**：ASan+UBSan 全量运行零诊断；`-Wall -Wextra` 无警告；
  原始 `task_support/run.sh` baseline 仍输出 `triangles=4 summed_area2=15`。

## 设计取舍与范围

- 算法是“穷举所有特征对 + 精确事件分割 + 中点分类 + 图聚类”，
  n≤64 时全量约 8 千个特征对、百万级低次多项式求解，本机全量自测约 1 秒。
- 输出是**解析曲线 + 参数区间**，SVG/调用方可以任意精度求值；
  演示中的密集采样仅用于校验和网格对照，不参与曲线表示。
- 若输入几何使事件间距低于双精度可靠分辨能力，接口按要求返回
  `NumericalFailure` 并给出原因，而不是输出可能错误的合并结果；
  调用方可据此改用更高精度几何或简化输入。
