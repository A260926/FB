> ⚠️ **DEPRECATED & ARCHIVED**
> This project is no longer maintained. For a modern, convex decomposition tool with automatic error-threshold-based hull count, please see **[CoACD — Collision-Aware ACD](https://github.com/SarahWeiii/CoACD)**.

# V-HACD (Voxelized Hierarchical Approximate Convex Decomposition)

> **Note:** V-HACD has reached end-of-life. All new development and bug-fixes have moved to CoACD.  


# The V-HACD library decomposes a 3D surface into a set of "near" convex parts.

![Approximate convex decomposition of "Camel"](doc/acd.png)

# Why do we need approximate convex decomposition?

Collision detection is essential for [realistic physical interactions](https://www.youtube.com/watch?v=oyjE5L4-1lQ) in video games and computer animation. In order to ensure real-time interactivity with the player/user, video game and 3D modeling software developers usually approximate the 3D models composing the scene (e.g. animated characters, static objects...) by a set of simple convex shapes such as ellipsoids, capsules or convex-hulls. In practice, these simple shapes provide poor approximations for concave surfaces and generate false collision detection.

![Convex-hull vs. ACD](doc/chvsacd.png)

A second approach consists in computing an exact convex decomposition of a surface S, which consists in partitioning it into a minimal set of convex sub-surfaces. Exact convex decomposition algorithms are NP-hard and non-practical since they produce a high number of clusters. To overcome these limitations, the exact convexity constraint is relaxed and an approximate convex decomposition of S is instead computed. Here, the goal is to determine a partition of the mesh triangles with a minimal number of clusters, while ensuring that each cluster has a concavity lower than a user defined threshold.

![ACD vs. ECD](doc/ecdvsacd.png)

---

# 新增：源三角形 → 凸块反向归属表（可选查询）

V-HACD 只输出凸块本身；调试时用“hull 中心找最近原始三角形”会让跨越凹槽分界的三角形拿错材质。本仓库在不改动 V-HACD 库与 `example/hull.cpp` 最小入口的前提下，新增了一套**反向归属查询**：直接用**本次分解真实输出的凸壳平面**裁剪每个输入三角形，给出每个源三角形的表面落在哪些凸块里、各占多少面积比例，并输出确定的主归属与冲突标记。凸块几何仍使用 V-HACD 原结果。

## 新增文件

| 文件 | 作用 |
| --- | --- |
| `include/Attribution.h` | 自包含（不依赖 VHACD.h）的裁剪/面积/归属核心、规则选项、`Report` 数据结构、代际线程安全缓存 `AttributionCache`。 |
| `include/VHACDAttribution.h` | V-HACD 适配器：`IVHACD::ConvexHull` → `attr::Hull`、整代 hull 快照门禁、`PublishSolverAttribution()`。 |
| `example/attribution_demo.cpp` | 端到端示例：两个相连棱柱搭出凹槽 + 手算横跨三角形 + 只挨边三角形 + 退化面；跑真实 V-HACD；写出 JSON/CSV/OBJ/PLY。 |
| `test/attribution_test.cpp` | 51 项检查：手算数值、点/边接触、重叠冲突、未归属、退化、平移/缩放不变性、缓存代际、V-HACD 同步与异步取消/就绪发布。 |
| `task_support/run_attribution_demo.sh` | 编译并运行 demo，再用 `task_support/verify_demo.py` 只凭输出文件核对颜色与面积。 |
| `task_support/run_tests.sh` | 编译并运行测试套件。 |
| `task_support/verify_all.sh` | 依次运行 `baseline.sh`（原 hull.cpp）、测试、demo+输出核对。 |
| `task_support/verify_demo.py` | 独立输出核对器（标准库 Python，不链接 C++）。 |

## 一键验证

```sh
sh task_support/verify_all.sh
# 或单独：
sh task_support/baseline.sh               # 原有最小同步入口，保持通过
sh task_support/run_tests.sh              # 51 checks, 0 failures
sh task_support/run_attribution_demo.sh   # demo 自检 + 46 项输出核对
```

demo 产物写入 `attribution_output/`（可用 `example/attribution_demo.cpp <目录>` 改路径）：

- `attribution_table.json` / `attribution_table.csv`：按**输入三角形顺序**、使用**本次分解的 hull 编号**（即 `GetConvexHull(i)` 的下标）的完整归属表；
- `groove_hulls.obj` + `groove_hulls.mtl`：真实 V-HACD 凸块，几何逐字保留，每个 hull 一个调色板材质色；
- `groove_attribution.ply`：27 个查询三角形按主归属着色（hull 调色板；灰=未归属；品红=退化），面顺序即输入顺序；
- `groove_fragments.ply`：真实裁剪得到的所有正面积碎片，按所属 hull 着色；
- `handcheck_spanning_split.ply`：手算横跨三角形的两个精确裁片（红=hull0 面积 1.4，蓝=hull1 面积 1.8），只看颜色/顶点即可核对；
- `handcheck_source_primary.ply`：理想棱柱参考归属的源三角形着色（挨边探针为灰色）。

## 示例场景与手算值

两个相连棱柱（坐标即程序内常量，无需 OBJ）：

- 棱柱 A（左高柱）：`x[0,2] y[0,2] z[0,4]` → 理想 hull 0；
- 棱柱 B（右低板）：`x[2,6] y[0,2] z[0,1]` → 理想 hull 1；共用接触片 `x=2, y[0,2], z[0,1]`，构成凹槽/台阶。

横跨分界探针 #24（位于 `z=0.5`）：`S0=(1,0.2,0.5), S1=(5,0.2,0.5), S2=(1,1.8,0.5)`，面积 `3.2`。分界平面 `x=2` 切出：

| 归属 hull | 裁片形状 | 面积 | 面积比例 |
| --- | --- | --- | --- |
| 0（A，x≤2 侧） | 四边形 | `1.4 = 7/5` | `7/16 = 0.4375` |
| 1（B，x≥2 侧） | 三角形 | `1.8 = 9/5` | `9/16 = 0.5625` |

主归属 = hull 1（面积大者；面积相同按 hull 编号升序），`conflict=true`。

挨边探针 #25：`(3,2,1),(5,2,1),(4,2,2)`，仅以边 `(3,2,1)-(5,2,1)` 与棱柱 B 的顶/+Y 棱相碰 → 无正面积交叠，报告 `unattributed` + `EdgeContact(hull=1)`，**不会**按最近点补块。退化探针 #26 为共线三点 → `degenerate=true`，独立标记、无主归属。

对**真实 V-HACD 输出**（`m_maxConvexHulls=2`、高分辨率、shrinkWrap）裁剪时，凸壳含体素近似带来的微小膨胀与交接倒角，因此真实数值与理想手算值略有差异（demo 的 JSON/CSV/PLY 全部以真实平面为准并自洽）；手算规则由理想棱柱参考运行与测试套件精确验证。

## API 用法

```cpp
#include "Attribution.h"
#include "VHACDAttribution.h"   // 依赖 include/VHACD.h
#define ENABLE_VHACD_IMPLEMENTATION 1
#include "VHACD.h"

using namespace attr;

// 1) 分解（同步示例，同 example/hull.cpp）
VHACD::IVHACD* solver = VHACD::CreateVHACD();
VHACD::IVHACD::Parameters params;
params.m_asyncACD = false;
params.m_maxConvexHulls = 2;
solver->Compute(pointsDouble, nPoints, triangleIndices, nTris, params);

// 2) 可选查询：代际缓存 + 整代 hull 快照门禁 + 裁剪建表
AttributionCache cache;
uint64_t gen = cache.BeginGeneration();          // 新代开始即清空旧表
bool ok = PublishSolverAttribution(
    cache, solver,
    sourcePoints, nSourcePoints,               // 与送入 V-HACD 相同的源网格
    sourceTriangles, nSourceTriangles,         // 顺序即报告顺序
    gen, Options{});
std::shared_ptr<const Report> report = cache.Query();

for (const TriangleResult& t : report->triangles) {
    // t.index == 输入三角形下标
    // t.degenerate / t.unattributed / t.conflict
    // t.primaryHull（INVALID_HULL 表示无主归属）/ t.primaryRatio
    for (const Overlap& o : t.overlaps)        // 已按面积降序、hull 升序
        printf("tri %u -> hull %u area %.6f ratio %.6f\n",
               t.index, o.hullId, o.area, o.ratio);
    for (const Contact& c : t.contacts)        // 点/边零面积接触诊断
        printf("  contact hull %u kind=%s\n", c.hullId, ContactKindName(c.kind));
}
solver->Clean();
cache.Invalidate();                            // Clean/Cancel 后旧表立即失效
solver->Release();
```

也可以不经过 V-HACD，直接用 `attr::Hull{vertices, faces}` 或 `Hull::FromPlanes(...)` 调 `attr::AttributeTriangles(...)`（测试与 demo 的理想参考运行即如此）。需要导出裁片几何时用 `attr::ClipTriangleToHull(...)`，返回原始坐标下的裁剪多边形。

## 裁剪与容差规则（明确、可测）

1. **统一归一化坐标架** `q=(p-O)/S`：`O` 为查询三角形与全部 hull 顶点并集 AABB 的最小值，`S` 为其对角线。共同平移在 `q` 中完全消失；输入与凸块共同整体缩放被 `S` 约去。长度容差为无量纲相对值，面积阈值在归一化面积上判定，报告面积乘回 `S²`，比例与尺度无关（测试在平移 `(1234.5,-678.25,90)` + 缩放 `3.7`、以及 `1e6` 级平移下验证一致到 `1e-9~1e-12`）。
2. **贴面/误差规则**：平面为单位外法向 `n`、常数 `c`，内部半空间 `dot(n,p) <= c`；点的外法向有符号距离 `s=dot(n,q)-c` 满足 `s <= planeEpsRel`（默认 `1e-12`）即视为在内部/面上，采用闭集语义，因此三角形恰好贴在 hull 面上算完整覆盖。
3. **正面积门槛**：裁剪多边形必须有至少 3 个非共线顶点且面积 `> positiveAreaRel`（默认 `1e-12` 归一化面积）。只有点或边相碰、以及浮点级碎条，面积约为 0，记入 `contacts`（`point`/`edge`/`thin`）但**不产生 Overlap**。
4. **退化面**：`|(b-a)×(c-a)| <= degenerateRel * max边长²`（默认 `1e-14`；共线/重复点叉积为 0）时 `degenerate=true`，不计算比例、不分配主归属。
5. **多 hull 重叠**：每个有正面积交叠的 hull 都在 `overlaps` 中返回各自面积与比例（重叠区域会被多个 hull 重复计数，故比例和可大于 1）；`overlaps.size()>=2` 时 `conflict=true`；主归属取面积最大者，面积相等取 hull 编号最小者——结果确定、可复现。
6. **全部不覆盖**：非退化三角形没有任何正面积交叠时 `unattributed=true`、`primaryHull=INVALID_HULL`；**不调用最近点逻辑补块**（V-HACD 自带的 `findNearestConvexHull` 正是本次要绕开的易错路径）。

## 异步与代际缓存契约

- `AttributionCache` 用互斥锁 + `shared_ptr<const Report>` 发布不可变快照；`BeginGeneration()`/`Invalidate()` 使代际 token 递增并清空已发布表。
- `PublishSolverAttribution()` 有三道门禁：① 缓存当前代际仍等于调用方 token（旧异步任务晚到的结果被拒）；② `GetNConvexHulls()>0` 且每个 `GetConvexHull(i)` 都成功且非空——**同代凸包必须整组一起可取，否则不发布**；③ 裁剪完成后、发布前在锁内再次校验代际。
- `Cancel()`/`Clean()`/重新 `Compute()` 的应用侧配对调用 `cache.Invalidate()`（或 `BeginGeneration()`），取消与 Clean 之后老数据立即失效；测试 `TestVHACDAsyncLifecycle` 覆盖了异步取消后旧代发布被拒、以及轮询 `IsReady()` 后同代发布成功两条路径。

# Installing the Package

On Windows, go to the ./app directory and run 'cmake -DCMAKE_GENERATOR_PLATFORM=x64 CMakeLists.txt' and then load the solution file

On Linux, use this:
```bash
cd app
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

# Announcing Version 4.0 release!!

Version 4.0 of V-HACD was officially released on April 7, 2022

The previous version has been archived on a branch called 'version.3.1' should you need it.

Version 4.0 is a near complete rewrite of the V-HACD code.

The API is mostly the same with just some minor changes.

V-HACD version 4.0 is now a header file only library!  Just one source file is needed.

V-HACD version 4.0 is faster, more robust, stable, and has fewer bugs than the older version.

Going forward version 4.0 and higher are the only versions which will receive technical support.

The earlier versions are now completely deprecated and will not be supported anymore.

# IMPORTANT NOTE

This version no longer attempts to find the 'minimum solution' like the old one did!

Give it a simple shape, and it will still produce many convex hulls.

The design of this version is that you tell it how much detail, in the form of how many convex hulls, that you need.

If you want only 4 convex hulls, then specify that.

The default value is 32 convex hulls, which is often way too high. Just adjust the number to match your design goal.

Based on your use case, simply specify the number of hulls that makes sense to use.

# Tuning parameters

The default values are currently designed to give a fast and basic approximation of a shape.

If you want as accurate results as possible and don't care if it takes quite a bit longer you can use a small error threshold (-e 0.01) and a high voxel resolution of ten million (-r 10000000) and a relatively high number of convex hulls say 128 (-h 128).

Finally you can set the maximum decomposition depth to much higher than the default value of 10. Setting it to say 15 (-d 15) will allow the algorithm to recurse much more deeply into the shape. A higher depth value requires a 64 bit build of the library.

Example: TestVHACD beshon.obj -e 0.01 -d 15 -r 10000000 -r 128

Usually this may be overkill for your use case but if you have say machined parts with sharp angles, these settings have a better chance of giving a good result.

Note that setting the maximum decomposition depth to 15 will make the tool run a very long time (possibly multiple minutes) but it will likely give the most precise results.

The default value for decomposition depth is currently ten and it goes in powers of two. So the default value considers a maximum of 1,024 hulls but with a depth of 15 it will consider 32,768 convex hull fragments.

# Porting guide

The new version is a single header file. You simply need to define '#define ENABLE_VHACD_IMPLEMENTATION 1' prior to including 'VHACD.h' in *one* CPP file in your project.

There are no link libraries for V-HACD. There are no CPP files either. Just the one header file.

The tuning parameter 'm_concavity' has been removed and is now replaced by 'm_minimumVolumePercentErrorAllowed'

The tuning parameters 'm_alpha' and 'm_beta' are gone and no longer used.

The tuning parameter 'm_projectHullVertices' has been renamed 'm_shrinkWrap'

The function signature for the Update call in IUserCallback has changed slightly to the following:

        virtual void Update(const double overallProgress,
                            const double stageProgress,
                            const char* const stage,const char *operation) final
