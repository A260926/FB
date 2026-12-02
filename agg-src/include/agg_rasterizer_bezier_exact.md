# 两条覆盖路线：`conv_curve` 扫描线 vs `rasterizer_bezier_exact`

AGG 原有两条光栅化路径与本次新增的精确覆盖接口用途不同，二者并存，互不改动。

## 1. 旧路线：`conv_curve` + `rasterizer_scanline_aa`

```
path_storage  ->  conv_curve<path_storage>  ->  rasterizer_scanline_aa<>  ->  scanline_u8  ->  render_scanlines_aa_solid
```

- `conv_curve`（`agg_conv_curve.h`）按 `approximation_scale` / `angle_tolerance`
  把直线、二次、三次 Bézier 折线化成若干短线段，精度参数决定折线密度。
- `rasterizer_scanline_aa` 再对折线做亚像素扫描线光栅化，生成 8 位 `cover`。
- 因此像素边缘灰度由 **折线化精度参数** 间接决定：放大/缩小矢量图标时，
  同一几何的覆盖值会随 `approximation_scale` 变化；曲线展开得越粗，
  边缘误差越大。

用途：交互显示、实时绘制、既有 demo 的全部渲染管线。**继续可用，未作任何修改。**

## 2. 新路线：`rasterizer_bezier_exact` + `render_bezier_exact`

```
path_storage  ->  rasterizer_bezier_exact (原始直线/二次/三次命令)  ->  render_bezier_exact  ->  renderer_base::blend_pixel
```

- `rasterizer_bezier_exact::add_path` 直接读取 `path_storage` 里的
  `move_to / line_to / curve3 / curve4 / end_poly|close / stop`，
  把每条原始多项式弧存成参数多项式 `x(t), y(t)`，不折线化、不采样。
- `coverage(rect_i)` 对每个像素求 **原始曲线定义的填充集与该单位像素方格交集的面积**
  （`double`，范围 `[0,1]`）。面积由原始多项式弧与方格边界的解析积分
  （Green 定理 + 逐段闭式积分 + 参数根切分）得到；曲线在一个格子里
  多次进出、与格线相切、沿格线走过，都按几何面积解释。
- 面积与 `approximation_scale` 无关：缩小矢量图标时，边缘灰度只取决于
  真实几何覆盖，不取决于曲线展开精度。
- 支持多个互不接触或严格嵌套的简单闭合轮廓，`fill_non_zero` 与
  `fill_even_odd` 都按整组轮廓解释。
- 对任意整数矩形分块求出的面积拼接后与整幅一致；面积之和与完整轮廓的解析面积一致。
- `render_bezier_exact` 把 `floor(255*A+0.5)` 量化成 `cover`，
  交给既有 `renderer_base::blend_pixel(x,y,color,cover)`，由既有裁剪与像素格式完成合成。

用途：离屏精确覆盖、图标/字形缩放的覆盖率真值、需要与解析面积对齐的场合。

## 选型建议

| 需求 | 路线 |
| --- | --- |
| 实时交互、旧 demo、任意顶点流 | `conv_curve` + 扫描线（旧） |
| 精确面积、图标缩小、与分辨率无关的边缘 | `rasterizer_bezier_exact`（新） |

新接口不替代、不修改旧渲染器；二者的 `cover` 也不要求逐位一致。
