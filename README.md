# micro-gl headless workspace

include/ 原样取自 micro-gl，说明见 UPSTREAM_README.md，许可见 LICENSE.MD 及子目录。只需 C++17 编译器和标准库，不运行 SDL 示例。

`bash task_support/run.sh baseline` 编译真实 canvas 三角覆盖、Shader 和 z_buffer，核对正常遮挡、RGB、深度及覆盖。

完成32位范围修复、checks/range_target.cpp 与 examples/range_render.cpp 后运行 `bash task_support/run.sh target`。检查通过 task_support/check.h 注册 ranges、perspective、windows 三组，不定义 main。脚本编译时启用 UndefinedBehaviorSanitizer，并执行独立的 range_witness.cpp 和示例。基线及见证分别用来查看正常小面和原大面问题。

---

## 3D 生产光栅的 32 位范围修复（本次改动）

### 修复的问题

`canvas.tpp` 的 `drawTriangle_shader_homo_internal` 原来把屏幕边函数权重（像素²量级，1024 视口下可达约 2²⁰）直接与 16 位深度码（≤65535）和 12 位倒数 w 定点值（`(1/w)·2¹²`，w∈[0.25,4] 时为 [1024,16384]）相乘：

- 深度分子 `z·b_c` 是 `int32 × int32 → int32`，640×640 大面即在 `canvas.tpp` 深度行溢出（UBSan 报 `49151 * 330911`），回绕后深度变成 65535（清屏值），中心被深度测试丢弃，颜色回到背景；
- 透视权重 `b_c · one_over_w_fixed` 同样在逐像素 32 位乘法里溢出；
- `CANVAS_OPT_32_BIT` 的旧溢出启发式在 1024 尺寸直接 `return`，两个 32 位选项都画不出大面。

修复只重排**归一化与局部尺度**，没有降低调用方设置的 `_3d_raster_bits_sub_pixel`（32 位默认 4）与 `_3d_raster_bits_w`（默认 12），逐像素的边递推、权重乘加、深度分子全部仍是有界 32 位整数（32 位选项下 `rint == int32`，深度累加用 `uint32_t`）；三角准备阶段的方向/面积仍用 `rint_big = int64`，用户 Shader 的 `number`（float / `Q<12>`）与最终编码不变。2D 路径 `drawTriangle_internal`、64 位选项、旧 Shader 接口未改。

### 支持范围

| 项 | 保证范围 |
|---|---|
| 视口/画布宽高 | 1..1024（检查用真实 32、640、1024 画布；窗口组用 640×480 与不等宽分块） |
| 画布选项 | `CANVAS_OPT_32_BIT_FREE`（默认）与 `CANVAS_OPT_32_BIT`（带溢出保护）均完整支持；`CANVAS_OPT_64_BIT` 对照继续可用 |
| 齐次输入（Shader 输出/裁剪输入） | `w ∈ [0.25,4]`，`z ∈ [-w,w]`，`x,y ∈ [-4w,4w]`；原有六平面齐次裁剪（含近面/侧面交点 fan）不变 |
| 精度开关 | 3D 子像素默认 4 位、倒数 w 默认 12 位（未统一调低）；8 位与 16 位 `z_buffer`；透视校正开/关；深度开/关；`cw/ccw/none` 两种绕序与原背面剔除；原 top-left 共边归属 |
| 精度预算（远离覆盖边的样本） | 8 位深度对双精度参照 ≤1 码值，16 位 ≤3 码值，RGB ≤2 字节码值；前后面间隔远大于该误差 |
| 窗口一致性 | 一次完整绘制与 `updateCanvasWindow`/`updateClipRect` 分成不等宽（含非方形末块、非零原点）窗口再拼回，RGB 与深度逐样本一致，回调次数一致 |

屏幕面积小到现有 4 位子像素格无法表达的非退化面不在新增保证内（沿用原有 `area_c==0`/退化丢弃约定）。

### 关键中间量的范围依据（为什么 32 位够用）

记子像素位数 `P=4`、倒数 w 位数 `W=12`、视口边长 `N≤1024`。

1. **固定屏幕坐标**：`Vf = to_fixed(X, P) = X·2^P`，裁剪后 NDC ∈ [-1,1]，视口坐标 X∈[0,N]，故 `|Vf| ≤ 1024·16 = 16384`（14 位）。准备阶段 `orient2d<rint,rint_big>` 的乘积在 int64 中完成。
2. **边递推变量 `b`**：行/列初值是固定坐标叉积（int64）右移 `P`；递推增量 `A = v_y0-v_y1`、`B = v_x1-v_x0` 是固定坐标差，`|A|,|B| ≤ 2^P·N ≈ 16384`。一个三角形内 `b ≈ 2^P·E`，其中 `E` 是像素²尺度的边函数（两倍面积量），三角形在 [0,N]² 内 `D = |ΣE| ≤ N² ≤ 2²⁰`，所以 `|b| ≤ 2^P·D ≤ 2²⁴ ≈ 1.68·10⁷`，int32 充裕；逐像素 `e_i = b_i >> P` 即像素²权重，`0 ≤ e_i ≤ D ≤ 2²⁰`（覆盖像素由闭包测试保证 `b_i≥0`）。
3. **Shader 权重契约（11 位有界）**：新增 `canvas::k_3d_bary_bits = 11`，交给 `varying::interpolate` 的 `vertex4<int> bary` 永远是**非负、同尺度、`bary.w = Σ bary_i ≤ 2048`** 的整数权重；裁剪交点阶段（包装器里的 clip bary）也改用同一 11 位尺度，与最终片元同一契约。
   - 非透视：选 `KS` 使 `Σ(e_i>>KS) ≤ 2048`（最大三角 `D=2²⁰` 时 `KS≤9`）。
   - 透视：先选 `KP`（用 int64 判定）使逐像素乘积 `(e_i>>KP)·q_i ≤ INT32_MAX`；最坏 `D=2²⁰、q_max=2^(W+2)=2¹⁴` 时 `KP≤4`（`2¹⁶·2¹⁴=2³⁰` 量级）。再选 `NS` 把 `q_max·(D>>KP)` 右移到 `≤2048`（`NS≤20`），得到 `bary_i = ((e_i>>KP)·q_i)>>NS`，其比例正是屏幕重心 × `1/w`。
   - 该上限也是 `Q<12>` Shader 的安全边界：`color_shader<Q<12>>` 内 `Q` 的 raw 为 `通道·2¹²`，点积累加最坏 `2¹²·255·2048 < 2³¹`，int32 Q 存储与 `Q::operator+=` 不溢出；同时修复了 `Q(int)` 构造与定点换精度时对负数左移的未定义行为（clipper 的 `-1` 平面常量、负 UV 转换在 UBSan 下不再报错）。
4. **深度用独立的屏幕仿射尺度**：深度分母绝不用透视分母。选 `DS` 使 `Σ(d_i) ≤ depth_cap = ⌊UINT32_MAX/z_max⌋`，`d_i = e_i>>DS`：
   - 16 位 z：`z_max=65535`，`depth_cap=65536`，最大三角 `DS≤4`；
   - 8 位 z：`z_max=255`，`depth_cap≈1.68·10⁷ > D≤2²⁰`，故 `DS=0`，直接用原始 `e_i`，精度最高。
   逐像素 `num = Σ uint32(z_i)·d_i ≤ z_max·Σd_i ≤ UINT32_MAX`，无回绕；`z = num / Σd_i` 为纯 32 位整数除法。顶点深度码在准备阶段由用户 number 算出并夹到 `[0,z_max]`（只吸收 float/Q 舍入）。
5. **窗口无关性**：`KS/KP/NS/DS` 只由三角形顶点面积 `D` 与 `q_max/z_max` 决定，与窗口原点、裁剪 bbox 无关；边递推是精确的整数线性递推（每像素加固定 `A/B`，右移可分解），所以同一绝对像素在完整画布或任意分块窗口中得到完全相同的 `e_i`、权重和深度码——这是分块拼回逐样本一致的根本原因。

### 测试与示例

- `checks/range_target.cpp`（不定义 main，配合 `task_support/driver.c`）注册 15 个用例、三组：
  - `ranges`：32/640/1024 真实画布 × `CANVAS_OPT_32_BIT_FREE`/`CANVAS_OPT_32_BIT` × z8/z16，核对中心与全覆盖样本颜色/深度、覆盖量，并在 UBSan 下跑 1024 大面；另有 64 位 1024 对照。
  - `perspective`：独立双精度重心参照（含自行实现的齐次裁剪与 1/w 透视、屏幕仿射深度），覆盖不同 w（0.5/1/2）、非恒定颜色、倾斜深度、z8/z16 误差、前后遮挡与绘制顺序；实际调用随附 `color_shader<Q<12>>` 与 `sampler_shader<Q<12>>` + 内存棋盘 `texture`，与 float 路径和双精度参照核对（含负 UV 的安全移位路径）。
  - `windows`：640×480 六种不等宽/不等高块（非零原点、非方形末块）拼回与整幅逐样本 RGB/深度一致、回调次数一致；深度关闭 + nullptr 的回调计数；共边四边形 top-left 恰好 6400 次着色；两种绕序与 `cw/ccw/none` 剔除；近面裁剪 quad fan 对双精度裁剪参照的覆盖/颜色/深度与分块接缝；32×32 整数小场景逐字节保持基线（覆盖 288、中心深度 16383）；64 位路径对照。
- `task_support/range_witness.cpp`：题述 `(-0.9,-0.9,0.5)` 大三角见证，修复后 32free/32guard 在 32 与 640、64guard 在 640 均输出 `180,20,40 depth=49151` 与 `RANGE_WITNESS_OK`（UBSan 构建同样通过）。
- `examples/range_render.cpp`：接收输出路径，用 `CANVAS_OPT_32_BIT_FREE` 生产管线绘制 640×480 内存交错棋盘贴图三角（透视校正 + z16），写 P6 PPM（921615 字节）。

运行：

```bash
bash task_support/run.sh baseline   # 原正常绘制基线
bash task_support/run.sh target     # 重编 checks/range_target、range_witness、q_witness、示例并全部执行
```

