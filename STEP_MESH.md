# StepMesh — 多层整数轮廓 → 台阶实体网格（Clipper2 旁新增接口）

本目录在 Clipper2 2.0.1（`CPP/Clipper2Lib`，未改动任何原有源码）旁边新增了一个
**header-only** 的台阶实体网格构造接口：

- 接口头文件：`CPP/Clipper2Lib/include/clipper2/clipper.steps.h`
- 固定网格例子：`task_support/step_example.cpp`（含索引自检，输出 OBJ 预览）
- 契约/边界测试：`task_support/step_tests.cpp`
- 索引分析小工具：`task_support/step_checks.h`
- 一键构建+运行（原有 baseline + 例子 + 测试）：`bash task_support/run.sh`

编译方式与 baseline 完全一致（C++17，链接 Clipper2 的 engine 与 triangulation 两个
编译单元；新接口本身不新增 `.cpp`）：

```bash
c++ -O2 -std=c++17 -I CPP/Clipper2Lib/include -I task_support \
   task_support/step_example.cpp \
   CPP/Clipper2Lib/src/clipper.engine.cpp \
   CPP/Clipper2Lib/src/clipper.triangulation.cpp -o /tmp/step_example
```

## 输入语义

```cpp
struct StepLayer {
    Clipper2Lib::Paths64 paths;   // 有序闭合整数轮廓，按 FillRule::NonZero 解释
    double               height;  // 有限、>= 0；原样作为 Z；0 = 清空到 z=0
};
struct StepGroup64 { Clipper2Lib::Paths64 paths; int64_t height; }; // 整数高度便捷重载

struct StepVertex      { int64_t x, y; double z; }; // XY 永远是整数格点，Z 用原高度
struct StepMeshTriangle { size_t a, b, c; };        // 顶点索引，绕序朝实体外

struct StepMeshResult {
    bool ok;
    StepMesh mesh;
    StepMeshStatus status;   // ok / invalid_argument / non_integer_intersection
                             // / non_manifold / triangulation_failed / ...
    std::string message;     // 失败时给出组/轮廓/边与有理交点坐标
};

StepMeshResult BuildStepMesh(const std::vector<StepLayer>& groups);
StepMeshResult BuildStepMesh(const std::vector<StepGroup64>& groups);
StepMesh      BuildStepMeshOrThrow(...);
StepMeshValidation ValidateStepMesh(const StepMesh& mesh); // 索引/流形/欧拉/有向体积
```

规则：

1. 组按数组顺序为“盖印”顺序；每组的 `Paths64` 整体按 **NonZero** 求绕数
   （外环 CCW、孔 CW；同组多轮廓/自交也按绕数叠加）。
2. 对任意平面点，最终高度 = **最后一个** NonZero 填充包含它的组的高度；
   没有组覆盖时高度为 0。高度为 0 的组在其填充区内把既有高度清空回 0。
3. 底面统一在 `z = 0`；实体定义为 `S = { (x,y,z) : 0 <= z <= h(x,y) }`。
4. 第一版所有输入 XY 坐标绝对值 ≤ `1e8`；高度必须 `std::isfinite` 且非负。

## 精确整数约定（不把 XY 降成浮点合并）

- 所有原边两两做 `__int128` 精确相交判定；非平行且相交的边，其交点用有理式
  `(xn/d, yn/d)` 计算，**只有当 `xn`、`yn` 都能被 `d` 整除时才接受为整数格点**
  （交点坐标同时受线段包围盒约束，必然落在 ±1e8 内）。
- 发现非整数交点（包括同一组/同一轮廓内部的交点）立即返回
  `non_integer_intersection` 并在消息中给出有理坐标，**绝不四舍五入**。
- 所有整数交点、原始顶点构成统一平面排列的节点；每条原边被切为原子边，
  共线重叠边按无向节点对去重。高度标注使用自适应的精确有理探针
  （`__int128` NonZero 绕数），并先验证探针短线段不穿越任何排列边。

## 网格构造与无 T 形接缝保证

- 半边 + 精确极角排序遍历排列；每条有向边左侧单元得到一个最终高度。
- 对每个正高度 `h`，收集“左侧高度为 h、另一侧 ≠ h”的有向边，按同一套角序
  配对组装成该高度的边界环（外环/孔方向自然带 h 在左侧），交给
  **Clipper2Lib::Triangulate**（沿用原调用方式 `Triangulate(loops, tris, true)`）
  做带孔三角化；Clipper 会丢掉共线中间点，因此对每个粗三角形再把**全部预定
  边界节点**插入并做保边耳切细化，保证墙顶/墙底与顶面共享完全相同的边界点。
- 底面（z=0）对所有 0↔正高度边同样组装、三角化，绕序强制为 −Z 外法向。
- 每条两侧高度不同的原子边生成一面竖直墙；墙按两端节点各自的高度链做
  “拉链式”分级三角化：三高度交会点处的中间层只细分该端点的竖边，
  相邻墙与顶/底共用同一批 `(x,y,z)` 顶点 ID。同高相邻区域之间的原子边
  不生成墙（合并），共边墙只生成一次。
- 输出前用索引缓冲审计：下标合法、无退化三角形、每条 3D 边恰好被两个三角形
  以相反方向遍历（闭合流形、无开口/ T 形缝）。点接触或仅边接触导致的
  非流形输入会得到 `non_manifold` 错误且返回空网格（不留半成品）。
- 顶面绕序强制 +Z、底面 −Z；墙面按“外法向指向较低一侧”逐三角形校正，
  并用 `ValidateStepMesh` 复核。

## 固定网格例子（`task_support/step_example.cpp`）

场景（整数网格，XY 范围 0..20 × 0..14）：

| 组 | 轮廓 | 高度 | 说明 |
| --- | --- | --- | --- |
| 0 底板 | 外矩形 `(0,0)-(20,14)` + 贯通孔 `(1,1)-(3,3)`（CW） | 1 | 孔不被后续组覆盖，z=0..1 贯通，上下开口 |
| 1 凸字 T | 三角形 `(8,2),(16,2),(12,10)` | 4 | 与 Q 重叠 |
| 2 凸字 Q | 矩形 `(6,4)-(14,12)`（顺序在后，覆盖优先） | 2 | 与 T 的边在整数点 P=`(9,4)`、R=`(14,6)` 相交 |

P、R 周围最终高度为 1（仅底板）、2（Q）、4（T\\Q），构成跨三个高度的分叉边。
程序从索引缓冲独立复核并断言以下**固定数字**（运行输出
`STEP_EXAMPLE_ALL_CHECKS_PASSED`，25 项检查全过）：

- 网格：`V=34, F=68`；`E=102`；欧拉 `V-E+F=0`（一个贯通孔 → 环面）。
- 缝闭合：每条索引边恰有两个反向三角形（库内 `ValidateStepMesh` + 独立审计）。
- 墙计数：`wall_strip_count=17`（底板外 4 + 孔 4 + T 台阶 3 + Q 台阶 6）；
  其中 15 条均匀条带各 2 个墙三角形，P/R 两条三高度分级条带各 3 个 →
  `wall_triangles=36`；`merged_equal_height_edges=2`（T 斜边落入 Q 内的
  两段同高合并，不产生隔墙）；`cap_triangles=32`（h1=17、h2=4、h4=3、底面 8）。
- 有向体积（精确 `__int128`，整数 Z）：`6*V = 2310`，即 **V = 385**
  = h1 面积 197×1 + h2 面积 64×2 + h4 面积 15×4
  （h1=280−孔4−并集79；h2=Q 整矩形 64；h4=T\\Q=15）。
- 索引面积：h=1 顶面积 197（area2=394）、h=2 = 64（128）、h=4 = 15（30）；
  底面面积 276（有符号 area2=−552，外法向 −Z）；三个顶面面积之和 = 276
  = 底面/足迹面积。
- 与 Clipper2 标准布尔调用（`Union`/`Difference` + `FillRule::NonZero`）
  顺序叠加得到的分层面积 197/64/15 完全一致。
- P=`(9,4)` 处存在共享顶点 `(9,4,1)`、`(9,4,2)`、`(9,4,4)`，其中
  `(9,4,2)` 被顶面与两侧墙带共用（无 T 形接缝）；R=`(14,6)` 同样有
  Z=1/2/4 三个共享顶点；贯通孔角点 `(1,1)` 有 `z=0` 与 `z=1` 两个轮缘顶点。
- 预览网格写入 `$TMPDIR/step_mesh_example.obj`（可用任意 3D 查看器打开）。

`task_support/step_tests.cpp` 另含 69 项检查：单盒外法向、同高相邻合并
（消除旧的内部隔墙/掠光缝）、异高覆盖的绝对高度语义、零高清空成贯通孔、
半整数交点（跨组与同组）报错、整数斜交接受、点接触非流形报错、
越界坐标/负高/NaN/Inf/空输入/少于 3 点、确定性重建、`OrThrow`、
小数高度、`1e8` 边界坐标、同组 NonZero 双方形并集。

## 与原 Clipper2 用法的关系

- `task_support/baseline.cpp` 与 `task_support/run.sh` 中原有的
  `Difference(...)` + `Triangulate(...)` 调用方式保持不变并继续通过。
- 新接口内部仍调用 `Clipper2Lib::Triangulate`；例子还用 `Union`/`Difference`
  做独立的布尔参照。Clipper2 库源码与头文件未做任何修改。
