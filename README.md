# mini3d

3D软件渲染教程，并没有任何性能优化，主要向人说明如何写一个固定管线的软件渲染器。虽然主体代码只有 700行，但是麻雀虽小，五脏俱全。

【[README in English](README.en.md)】

## 特性

* 单个文件：源代码只有一个 mini3d.c，单个文件实现所有内容，容易阅读。
* 独立编译：没有任何第三方库依赖，没有复杂的工程目录。
* 模型标准：标准 D3D 坐标模型，左手系加 WORLD / VIEW / PROJECTION 三矩阵
* 实现裁剪：简单 CVV 裁剪
* 纹理支持：最大支持 1024 x 1024 的纹理
* 深度缓存：使用深度缓存判断图像前后
* 透视贴图：透视纹理映射以及透视色彩填充
* 边缘计算：精确的多边形边缘覆盖计算
* 实现精简：渲染引擎只有 700行，模块清晰，主干突出。
* 详细注释：主要代码详细注释

## 编译

* mingw: 
		gcc -O3 mini3d.c -o mini3d.exe -lgdi32
* msvc:
		cl -O2 -nologo mini3d.c 
* 已编译版本：
[https://github.com/skywind3000/mini3d/releases](https://github.com/skywind3000/mini3d/releases)

## Reyes 曲面微网格流水线（mini3d.h / reyes.h / reyes.c / reyes_grid.c）

在原三角形管线之上新增一条有界微网格（Reyes 风格）离屏渲染路径：直接消费带程序位移的双三次曲面，按相机下的尺寸逐步 split/dice，裁剪后继续走原来的梯形/扫描线光栅，不需要在外部预生成整张高密网格。核心类型与函数由新增的 `mini3d.h` 暴露，曲面入口在 `reyes.h`。

### 接口

```c
#include "reyes.h"   /* 自动带上 mini3d.h 与 <stddef.h>、<stdint.h> */
int reyes_render(device_t *device, const reyes_patch *patches, size_t count,
                 const reyes_options *options, reyes_stats *stats);
```

### 控制点次序与曲面定义

* `cp[4*j+i]` 是参数 `(u=i/3, v=j/3)` 处的双三次 Bernstein 控制点，`u,v ∈ [0,1]`。
* 世界曲面：`S(u,v) = Σ_i Σ_j B_i^3(u) B_j^3(v) cp[4*j+i] + displacement_axis · amplitude · sin(2π·ku·u) · sin(2π·kv·v)`。
* 位移在四条边上精确为 0；`displacement_axis`、`light_dir` 为世界单位向量；`ku,kv ∈ 1..8`；`amplitude` 可正可负，允许零振幅与平面。
* 每个格点按解析 `du×dv` 归一得法线，顶点颜色 = `color · (ambient + (1-ambient) · max(0, n·light_dir))`；双面光栅，法线沿参数朝向，不自动转向相机。

### 共享边

* 四条边顺序为 `u=0、u=1、v=0、v=1`，局部站点参数分别为 `v、v、u、u`。
* `edge_id = 0` 表示不连接；非零 id 必须恰好出现在两条边上。`edge_reverse` 把局部参数映到公共 `t` 或 `1-t`。
* 调用方需保证对应控制曲线在公共方向上一致（几何坐标相同但 id 不同不会焊接）；两侧发出完全相同的公共参数站点。

### 相机与状态

* `world` 必须为 identity，`view` 为有限刚体，`projection` 由 `matrix_set_perspective` 产生且与 `near_z/far_z` 匹配（`0 < near < far`）。
* 仅支持 `RENDER_STATE_COLOR`。输入与设备的矩阵、纹理、`render_state` 不被修改；设备原有颜色/深度作为遮挡起点参与；`occlusion` 开关只改变工作量，不改变成图。

### 内存上限

* 任何单个活跃网格的求值顶点数 ≤ `max_grid_vertices`（∈ [16, 4096]）。
* 同时存活的已求值几何顶点总数 ≤ 2 × `max_grid_vertices`（逐叶流式提交，不攒整张微三角网；容量不足继续分裂）。
* 常驻输入控制点、标量参数站点、帧色深/层次深度不计入格点。

### 返回值

* ` 1`：成功，发布新色深与 `stats`。
* ` 0`：参数或分配错误。
* `-1`：在 `max_depth`（∈ 1..16）内无法满足细度/容量（细分超限）。
* 失败时设备色深、状态与 `stats` 均保留旧值（不发布半幅图），下一次合法调用仍可正常绘制；空场景（`count = 0`）成功且色深保持、统计全零。

## 演示

纹理填充：RENDER_STATE_TEXTURE
![](https://raw.githubusercontent.com/skywind3000/mini3d/master/images/mini_1.png)

色彩填充：RENDER_STATE_COLOR
![](https://raw.githubusercontent.com/skywind3000/mini3d/master/images/mini_0.png)

线框绘制：RENDER_STATE_WIREFRAME
![](https://raw.githubusercontent.com/skywind3000/mini3d/master/images/mini_2.png)

增加光照和二次线性插值（朋友给 Mini3D 增加的光照效果截图）
![](https://raw.githubusercontent.com/skywind3000/mini3d/master/images/mini_3.png)

## 基础作业

* 增加背面剔除
* 增加简单光照
* 提供更多渲染模式
* 实现二次线性差值的纹理读取

## 进阶作业

* 推导并证明程序中用到的所有几何知识
* 优化顶点计算性能
* 优化 draw_scanline 性能
* 从 BMP/TGA 文件加载纹理
* 载入 BSP 场景并实现漫游

## 原理讲解

- [韦易笑：OpenGL 和 DirectX 是如何在只知道顶点的情况下得出像素位置的？](https://skywind.me/blog/archives/2594)
- [韦易笑：计算机底层是如何访问显卡的？](https://skywind.me/blog/archives/1774)

## 相关项目

- [RenderHelp](https://github.com/skywind3000/RenderHelp)：另外一个支持可编程渲染管线的精简软渲染器实现，详细见 [介绍](https://skywind.me/blog/archives/2589)。

## 欢迎捐赠

![](https://raw.githubusercontent.com/skywind3000/mini3d/master/images/donation.png)

您的捐助是对该教程的最大肯定，欢迎使用支付宝手扫描上面的二维码，进行捐赠。捐赠款项将用于完善教程文档和图例，以及帮助我写出更多有意思的教程来。



欢迎关注

blog: https://skywind.me/blog

zhihu: https://www.zhihu.com/people/skywind3000 
