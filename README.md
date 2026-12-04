# spectralmix —— 离散通道线性转换材质（pbrt-v1 任务扩展）

本仓库在随附的 pbrt-v1 源码（`SOURCE.json` 记录的快照）上新增了一个
**离散通道的线性转换材质** `spectralmix`。普通逐通道相乘的材质只能表达
`out[i] = Kd[i] * in[i]` 这种对角响应；`spectralmix` 用一个
`COLOR_SAMPLES × COLOR_SAMPLES` 的矩阵把入射通道能量转到其它通道，例如把
入射蓝通道的能量转到绿通道。

本步骤只支持**常量** `transfer` / `Kd`，不扩展波长连续采样。

## 1. 通道顺序

当前构建中 `core/pbrt.h` 定义 `COLOR_SAMPLES = 3`，`Spectrum` 内部数组
`c[0..2]` 就是三个离散通道，顺序与 `Spectrum::YWeight`
`{ 0.212671, 0.715160, 0.072169 }` 一致，即：

| 下标 | 通道 | 含义 |
| --- | --- | --- |
| `0` | R | 红 |
| `1` | G | 绿 |
| `2` | B | 蓝 |

矩阵 `transfer` 按**行排列**（row-major），参数数组必须恰好有
`COLOR_SAMPLES * COLOR_SAMPLES = 9` 个 float：

```
C = [ C[0][0] C[0][1] C[0][2]
      C[1][0] C[1][1] C[1][2]
      C[2][0] C[2][1] C[2][2] ]
```

第 `i` 行第 `j` 列 `C[i][j]` 表示**入射第 `j` 通道 → 出射第 `i` 通道**的
系数，即对通道列向量 `x`：

```
out[i] = sum_j C[i][j] * in[j]      // out = C · in
```

因此题目要求的“入射蓝通道（j=2）转到出射绿通道（i=1）”对应：

```
C[1][2] = 系数        // 行优先数组下标 i*3+j = 1*3+2 = 5
```

示例 `examples/spectral_transfer.cpp` 使用的正是
`C[1][2] = 0.95` 的纯蓝→绿矩阵。

## 2. 能量约定与参数校验

转移分量的反射函数（BxDF）为 **`C / π`**，并沿用与 `Lambertian` 完全相同的
同半球余弦采样：

* 采样方向：`CosineSampleHemisphere(u1,u2)`，按 `wo.z` 翻转；
* 方向 pdf：`pdf(wo,wi) = |cos θ_wi| / π`；
* 矩阵算子在该 lobe 上与方向无关，值为 `C * INV_PI`。

余弦加权后的半球积分为：

```
∫_hemisphere (C[i][j]/π) cosθ dω = C[i][j]
```

所以对每个入射通道 `j`，转移部分带走的总能量是**第 `j` 列之和**
`Σ_i C[i][j]`。额外的普通漫反射 `Kd` 仍是原来的 `Lambertian(Kd)`，其每通道
积分能量为 `Kd[j]`。工厂 `CreateSpectralMixMaterial` 因此要求：

1. `transfer` 恰好 9 个元素；
2. `C` 与 `Kd` 的所有分量有限（`isfinite`）且非负；
3. 对每个通道 `j`：

   ```
   sum_i C[i][j] + Kd[j] <= 1
   ```

   （浮点小数参数允许 `1e-6` 的容差。）

任一条件不满足，工厂打印 `Warning` 并返回 `NULL`；测试
`tests/spectral_transfer.cpp` 的 algebra 组覆盖了缺参、元素数错误、负值、
NaN/Inf、列和超限与边界 `== 1` 等情况。

## 3. 线性算子 `SpectralTransfer`（`core/spectral_transfer.h/.cpp`）

新增的 `SpectralTransfer` 是**公开、拥有值**的 3×3 算子，支持：

* 默认零矩阵与行优先数组构造；
* `SpectralTransfer::Diagonal(const Spectrum&)` / `Diagonal(float)`：把普通
  `Spectrum` 响应适配为对角算子；
* 相加/相减（`+`、`+=`、`-`、`-=`）、标量缩放（`* float` 与左乘
  `float * M`）；
* 矩阵合成 `A * B`，定义为标准乘积 `(A*B)[i][j] = Σ_k A[i][k] B[k][j]`，
  即“先作用 B，再作用 A”；
* `Apply(const Spectrum&)` / `operator*(Spectrum)`：`y = C·x`；
* `IsZero()`（纯非对角但非零的矩阵不会被判成吸收）、`IsFinite()`、
  `IsNonNegative()`、`ColumnSum(j)`、`IsEnergySafe(Kd)`、
  `MakeChecked(...)` 与 `DiagonalSpectrum()`。

### 接入 BSDF 与积分器

* `BxDF` 新增虚函数 `fOp(wo,wi)`，默认实现为
  `Diagonal(f(wo,wi))`——**所有已有材质的 Spectrum 响应自动成为对角算子**；
  转换 lobe `SpectralTransferBxDF`（定义在
  `materials/spectralmix.cpp`）重写 `fOp` 返回完整的 `C/π`。
* `BSDF` 新增与 `f` / `Sample_f` 对应的算子入口：
  * `SpectralTransfer BSDF::fOp(woW, wiW, flags)`；
  * 显式三维样本形式
    `Sample_fOp(woW, wiW, u1,u2,u3, &pdf, flags, &sampledType)`：
    返回**未归一化的匹配 lobe 算子之和 F** 并写混合 pdf，与旧
    `BSDF::Sample_f` 显式重载同构；
  * 自动随机样本形式 `Sample_fOp(wo, wi, flags, &type)`：沿用旧重载约定，
    返回 **F / pdf**（内部仍只调用三次 `RandomFloat()`，不新增随机消费）。
* 采样的分量选择（`u3` 选 lobe）、几何反射/透射半球判断
  （`Dot(wiW,ng)*Dot(woW,ng)`）、混合 pdf（各匹配 lobe pdf 求和后除以
  匹配分量数）与旧实现逐行一致；非镜面事件返回所有匹配 lobe 的算子之和；
  镜面事件保持原来的离散样本规则，其算子是所选 lobe `Sample_f` 的
  Spectrum 返回值的对角适配。
* 对新增转换 lobe，旧的 Spectrum 查询 `f(wo,wi)` 被**明确定义为算子的对角
  部分**（`DiagonalSpectrum()`，即 `C[i][i]/π`）；完整的通道混合只走算子
  路径。

### 光路中的算子顺序

`core/transport.cpp` 的灯采样与 BSDF 采样两条 MIS 分支改用局部算子作用于
入射光（`bsdf->fOp` / `bsdf->Sample_fOp` + `F.Apply(Li)`）；
`UniformSampleAllLights` / `UniformSampleOneLight` /
`WeightedSampleOneLight`（directlighting 的 all/one/weighted 三策略共用）
由此全部经过算子路径。

`integrators/path.cpp` 的累计 throughput 改为眼端→灯端顺序合成的算子 `T`：

```
T = I
每到达一个新散射 F：T = T * (F · cosθ / pdf)      // 新散射是右因子
发光 / 直接光：L += T.Apply(L_light)
```

即题目要求的“新一次散射 F 把 T 更新为 `T·F`”。透射衰减仍然是 `Spectrum`，
在它实际发生的线段位置插入**对角算子**
`T = T * Diagonal(scene->Transmittance(ray))`（阴影射线的
`visibility.Transmittance` 则先作用到入射 `Li` 再由 F 作用），不会被挪到
矩阵乘积的另一边。旧的镜面反射/折射递归（directlighting 中保留原 Spectrum
入口）、深度上限、roulette（`pathLength > 3`、0.5 继续概率、除以
continueProbability）与随机数调用顺序均保留；纯旧材质在固定样本下的数值
路径与原来一致（对角矩阵乘积退化为逐通道乘加，运算顺序保持一致）。

## 4. 用法

C++ 工厂（与 `task_support/native.h` 的声明一致）：

```cpp
extern "C" Material *CreateSpectralMixMaterial(const Transform &xform,
                                              const TextureParams &mp);
```

参数（通过 `ParamSet`）：

```
"transfer" [9 floats]   // 行优先 C，必须恰好 9 个，非负有限且满足能量约束
"Kd"       [r g b]      // 可选，普通漫反射 Spectrum，缺省 (0,0,0)
```

示例（`examples/spectral_transfer.cpp`）用常量 `C[1][2]=0.95` 渲染蓝色
面灯照射下的转换涂层，输出 `spectral.ppm`。

## 5. 构建与测试

任务入口脚本（在仓库根目录执行）：

```bash
bash task_support/run.sh target
```

它会：

1. 用 `task_support/build.sh target` 以 C++17 编译必需的新头/实现
   （`core/spectral_transfer.h/.cpp`、`materials/spectralmix.cpp`）及全部
   随附源码到 `.task-build/libproduction.a`；
2. 链接并运行 `task_support/baseline.cpp`（旧纹理/BSDF 生产基线，输出
   `PBRT_TEXTURE_PRODUCTION_OK`）；
3. 链接 `task_support/driver.c` + `tests/spectral_transfer.cpp` 运行三组测试，
   期望看到：

   ```
   GROUP algebra cases=4 checks=... COMPLETE
   GROUP mixture cases=5 checks=... COMPLETE
   GROUP transport cases=5 checks=... COMPLETE
   TARGET_COMPLETE cases=14
   ```

   测试不定义 `main`，由 `task_support/driver.c` 提供；使用
   `task_support/check.h` 的 `TASK_CHECK` 与 `task_cases` /
   `task_case_count` 注册。数值容差 `2e-5`，传输组使用固定确定性样本与独立
   的手写 3×3 矩阵乘积参照（含两次不同转换与非均匀通道衰减的真实
   `Scene::Li` / 两个积分器 / MIS 两分支光路）。
4. 链接并运行 `examples/spectral_transfer.cpp <输出目录>`，生成
   `<输出目录>/spectral.ppm`。

只跑旧基线：

```bash
bash task_support/run.sh baseline
```

## 6. 新增/修改文件清单

新增：

* `core/spectral_transfer.h`、`core/spectral_transfer.cpp` —— 拥有值的
  线性算子；
* `materials/spectralmix.cpp` —— `SpectralTransferBxDF` 与
  `CreateSpectralMixMaterial`；
* `tests/spectral_transfer.cpp` —— algebra / mixture / transport 三组测试；
* `examples/spectral_transfer.cpp` —— 真实渲染示例；
* `README.md` —— 本文件。

修改（均为向后兼容的增量接入，旧 `f` / `Sample_f` 签名与行为保留）：

* `core/color.h` —— 增加 `Spectrum::Channel(i)` 离散通道访问；
* `core/reflection.h` / `core/reflection.cpp` —— BxDF/BSDF 算子入口；
* `core/transport.cpp` —— 两条 MIS 分支使用局部算子；
* `integrators/path.cpp` —— 算子 throughput 链 `T = T·F` 与对角透射插入。
