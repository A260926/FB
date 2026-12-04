# Ray Tracer!

This is a simple ray tracer developed as a final project for CSC 471 Introduction to Graphics at Cal Poly and later extended in CSC 570.
It currently supports phong lighting, shadows, reflections, refractions, procedural textures, super sampling, and depth of field.
The only objects supported are spheres.

## Basic Ray Tracing
The basic ray tracing model is as follows.
A camera is placed in the world and rays are cast from the camera's position to points on an imaginary image plane.
A ray is used to determine what light would be going towards the camera at that point and direction.
In our case each ray represents a pixel in the output image and the resulting color of the ray determines the color output for the pixel.

## Intersections
Each ray performs an intersection test with all objects in the scene to determine the closest intersection.
The closest intersection is used to determine the resulting color.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/intersection_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/intersection.jpeg)

## Lighting
In addition to objects, lights are positioned in the world to shade the objects.

### Diffuse
Diffuse lighting is determined by computing the intensity of the light at a point on the sphere.
If the angle is close to the normal at that point then the intensity will be increased.
The intensity determines how much of the object's color to contribute.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/diffuse_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/diffuse.jpeg)

### Shadows
Shadows are incorporated into lighting.
To determine if a light source should contribute to the lighting at an intersection point a shadow ray is cast from the intersection point to the light source.
If there is an intersection before the light source then this point is in the shadow of that light source.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/shadows_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/shadows.jpeg)

### Specular
Specular lighting is calculated by computing a reflection ray by reflecting the light vector about the normal at the intersection point.
The view ray is compared to the reflection ray to determine how much specular lighting to contribute.
The more parallel the vectors are the more specular lighting will be added.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/specular_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/specular.jpeg)

## Reflections
Reflections are performed by casting rays originating from the intersection point directed along the reflection vector.
A portion of the reflected ray's color will be contributed to the original intersection point based on how reflective the surface is.
Fortunately this is fairly easy given the a recursive approach for casting rays.
There is an arbitrary limit on how many reflections a ray can perform before stopping to improve performance and eliminate potential infinite loops.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/reflections_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/reflections.jpeg)

## Refractions
Refractions occur when rays intersect refractive spheres.
The light at the intersection point is determined by blending the reflected and refracted light at that point.
A reflective ray is cast in the same way as described in the previous section.
The refractive ray is calculated by bending the original ray based on the angle of incidence and the indices of refraction of the two materials.
The amount of reflective and refractive light at the point is determined by the Fresnel equation.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/refraction_2_1_thumb.jpg" />](https://raw.github.com/marczych/RayTracer/master/samples/refraction_2_1.jpg)

## Procedural Textures and Normal Mapping
Procedural textures are a simple way to texture geometry without generating any texture files by hand.
They can be used to simulate lots of different materials such as wood, marble, granite, metal, stone, etc.
Procedural textures are typically generated using a noise function such as Perlin noise which produces coherent noise.
Given some coordinates in space the noise function will return a number between -1 and 1.
Noise functions can be used to generate procedural textures by sampling several versions of the function at different resolutions.
The resulting value is used to blend multiple colors together to get the final color.

Perlin noise can also be used to perform normal mapping in which the normals at an intersection point are modified from their original values.
This affects lighting computations so the geometry appears to be deformed from its original state.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/allMaterials_2_1_thumb.jpg" />](https://raw.github.com/marczych/RayTracer/master/samples/allMaterials_2_1.jpg)

## Super Sampling (Anti-aliasing)
Aliasing is an artifact of images that have sharp, jagged edges.
Super sampling is an anti-aliasing technique to smooth out jagged edges.
My super sampling algorithm works by casting more initial rays and averaging neighboring samples together.
For example, 2x super sampling involves calculating 4 sub points for each pixel.
The following images have 1, 2, and 3 time super sampling, respectively.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/superSamplingx1_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/superSamplingx1.jpeg)
[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/superSamplingx2_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/superSamplingx2.jpeg)
[<img src="https://raw.github.com/marczych/RayTracer/master/samples/timeline/superSamplingx3_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/timeline/superSamplingx3.jpeg)

## Depth of Field
Depth of field is simulated by defining a sharp plane where all objects will be in focus.
The idea is that the camera doesn't detect light at a single precise point.
The final image is composed of light coming from slightly different directions because of the size of the camera.
Any ray passing through the same point on the sharp plane will contribute to the same pixel on the image.
Slightly randomizing the originating point from the camera makes objects not on the focus plane to be out of focus.
Casting many randomized rays and averaging their results creates a blurred effect.
If few rays are cast then the resulting image will be grainy and noisy.
The images below were rendered by casting hundreds of rays per pixel to reduce this effect.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/line_4_300_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/line_4_300.jpeg)
[<img src="https://raw.github.com/marczych/RayTracer/master/samples/lineFar_4_300_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/lineFar_4_300.jpeg)

## Final Renders
__Note:__ Images rendered on a 4-core machine using OpenMP.

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/ballsInAPit_2_60_thumb.jpg" />](https://raw.github.com/marczych/RayTracer/master/samples/ballsInAPit_2_60.jpg)

1,665,574,078 rays in 1121m33.392s (2x super sampling and 60 rays per pixel for depth of field)

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/texturesInYoFace_3_1_thumb.jpg" />](https://raw.github.com/marczych/RayTracer/master/samples/texturesInYoFace_3_1.jpg)

66,818,420 rays in 8m14.464s (3x super sampling)

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/tumbledStones_3_1_thumb.jpg" />](https://raw.github.com/marczych/RayTracer/master/samples/tumbledStones_3_1.jpg)

104,733,878 rays in 11m58.162s (3x super sampling)

[<img src="https://raw.github.com/marczych/RayTracer/master/samples/ballsOnAPlaneClose_3_1_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/ballsOnAPlaneClose_3_1.jpeg)
[<img src="https://raw.github.com/marczych/RayTracer/master/samples/ballsOnAPlane_2_50_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/ballsOnAPlane_2_50.jpeg)
[<img src="https://raw.github.com/marczych/RayTracer/master/samples/triangleSpheres_4_300_thumb.jpeg" />](https://raw.github.com/marczych/RayTracer/master/samples/triangleSpheres_4_300.jpeg)

---

# 多层薄膜材质预览（`src/ThinFilm.h/.cpp` 与 `src/FilmTracer.h/.cpp`）

这是一条独立的薄膜材质预览路径：光学计算与原有的 `Triangle` / `Sphere` / `BSP`
生产求交复用同一套几何树，普通点光场景（`main.cpp` / `run.sh baseline`）保持不变。
新代码只使用 C++17 标准库，不依赖 OpenMP、GPU 或网络。

## 1. 光学资源 `ThinFilm`

`ThinFilm` 保存从左到右排列的各向同性、非磁性平面层。时间因子取
`exp(-i*omega*t)`，正向传播振幅因子为
`exp(i*2*pi*n*cos(theta)*d/lambda)`；复折射率为 `n + i*k`，被动介质自动选择
向前衰减（`Im(N*cos theta) >= 0`）的平方根分支。`T` 是通过边界的**法向功率
比例**（含 `Poynting` 通量因子），不是透射振幅模平方。模型约定参照
Steven J. Byrnes, *Multilayer optical calculations*
（https://arxiv.org/abs/1603.02720 ）。

单位与取值范围（构造时逐项校验，非法输入返回 `nullptr` 并填写 `reason`，
绝不返回伪造的零光照）：

- 波长槽位：1–64 个真空波长，单位 **nm**，严格递增，每个在 `[300,900]`；
- 左右半无限介质折射率：与波长同长度的实数数组，每个在 `[0.1,10]`；
- 层数：1–64 层；每层 `n in [0.1,10]`、`k in [0,10]`、厚度
  `thicknessNm in [0,1e6]`（nm），所有数值有限；
- `coherent=true` 的层保留复振幅与全部多次往返干涉（稳定 Airy 递推，只对
  模长 `<=1` 的单向因子 `exp(i*delta)` 取指数，厚至 1e6 nm 的吸收/倏逝层也
  不会先产生增长大指数）；
- `coherent=false` 的非相干层限定 `k==0`，在功率上合并所有往返（几何级数
  `1/(1-R_left*R_right)`，不丢反射回来的光），且不与两侧相干薄层锁相；
  查询角度下该层必须存在传播模（`q = n_inc*sin(theta) < n_layer`），否则
  查询带原因失败；
- 厚度严格为 0 的层在构造时直接丢弃，不参与相位随机化。

输入向量与层描述在 `create` 时全部复制，之后修改调用方数组不影响资源。

查询接口按“波长槽位 + 入射余弦 + 入射侧”公开：

```cpp
#include "ThinFilm.h"
std::string err;
ThinFilm* film = ThinFilm::create(wavelengthsNm, leftN, rightN, layers, err);
if (!film) { /* err 说明原因 */ }

ThinFilmQueryResult r;                 // r.s / r.p 各含 R,T,A；r.R,r.T,r.A 为非偏振平均
bool ok = film->query(/*slot*/ 1, /*cosIncidence*/ 0.7,
                      ThinFilmSide::Left, r, err);
// cosIncidence 必须有限且严格位于 (0,1]；Right 会同时反转层序并交换两侧介质。
// 预览追踪内部使用 queryUnpolarizedAll() 一次取整谱的非偏振 R/T。
```

基准数值（`checks/film_target.cpp` 中以 1e-8（实际 1e-10 量级）断言）：
空气—1.5—空气无吸收单层，`lambda=550 nm`，厚度 `550/(4*1.5)` 时
`R=0.14792899408284024`；厚度 `550/(2*1.5)` 时 `R=0`；同一层标记为非相干时
`R=0.07692307692307693`。

## 2. 预览追踪 `FilmTracer`

`FilmTracer` 绑定一个**已经 `readScene` 并建好 `BSP`** 的 `RayTracer`
（`readScene` 末尾会 `new BSP(0,'x',objects)`；也可以自行构造后赋给
`scene.bsp`），然后按原 `Object*` 绑定：

- `bindFilm(const Triangle*, ThinFilm*, err)`：膜片只支持原生产 `Triangle`。
  三角形绕序法线 `(v1-v0) x (v2-v0)` 朝向光学资源的**左侧**；几何按零厚度
  片处理。预览中膜片两侧外部介质均为 1（空气），所以净透射方向不变，反射按
  真实命中法线 `d_ref = d - 2(d.n)n` 计算；背面命中（`ray.direction.dot(n)>0`）
  自动以 `ThinFilmSide::Right` 查询反向膜序。绑定的 `ThinFilm` 波长网格必须与
  构造 tracer 时传入的网格逐槽一致。
- `bindEmitter(const Object*, radianceSpectrum, err)`：未绑定膜片的物体是给定
  光谱的发光终点（`Sphere`、`Triangle` 等任意 `Object`）；光谱长度等于波长槽数、
  有限且非负（内部复制）。未绑定终点光谱的物体按黑色处理。
- `setBackground(spectrum, err)`：BSP 未命中时返回的背景光谱（默认全 0 黑）。
- `setResponseWeights(wr,wg,wb,err)`：三组长度等于槽数的**非负离散响应权重**
  （内部复制）。整棵光谱树走完后才计算
  `RGB_c = sum_slot L_slot * weight_c[slot]`，不会提前把每片变成 RGB 滤镜，
  也不猜测颜色光谱。

一次追踪携带整条光谱：每个几何分支只调用一次原 BSP
（`scene.bsp->getClosestIntersection`），随后对每个波长槽乘各自的非偏振 `R/T`。
命中膜片时继续反射、透射两条分支并按
`L = R*L_ref + T*L_trans` 逐槽合并；吸收部分直接离开路径，不做能量重归一。
不同膜片事件之间只加辐亮度、不共享传播相位；**每次膜片事件都按入射非偏振光
重新取 `(R_s+R_p)/2`、`(T_s+T_p)/2` 作为标量系数**——这是明确的标量近似
（不做逐偏振/偏振演化）。只有当整条光谱的某个分支系数**严格全为 0** 时才省略
该分支；不做亮度阈值剪枝。波长数变化不会使同一几何树的 BSP 查询次数翻倍。

预算与完成状态：

```cpp
tracer.setMaxFilmEvents(256);      // 单次 traceRay 全树实际处理的膜片事件上限
tracer.setMaxBspQueries(1000000);  // 单次 traceRay 实际 BSP 查询次数上限
FilmTraceOutput out;
tracer.traceRay(origin, direction, out);
if (!out.complete) { /* out.error 带原因；out.bspQueries/out.filmEvents 为真实计数；
                         此时不得把 out.rgb 当作完整线性 RGB 使用 */ }
```

事件额度为 0 时，不经过膜片的直接终点/背景射线仍正常返回；任一必需的膜片事件
或 BSP 查询超出额度都会令 `complete=false` 并给出原因（查询额度耗尽时不返回
看似完整的 RGB）。`FilmTraceOutput` / `FilmTraceStats` 的计数按真实执行增加。
`renderToImage(Image&, err, aggregate*)` 用绑定场景的相机和下列针孔映射逐像素
追踪（像素中心；`camera.screenWidth` 为注视平面处的全宽世界单位，高度按
`image.height/image.width` 比例）：

```
nx = (x+0.5)/W - 0.5;  ny = (y+0.5)/H - 0.5
planePoint = lookAt + right*(nx*screenWidth) + up*(ny*screenWidth*H/W)
ray = (planePoint - cameraPosition).normalize()
```

## 3. 寿命与所有权

- `FilmTracer` **不拥有** `RayTracer`、`ThinFilm` 资源或场景 `Object`；
  调用者必须保证它们在 tracer 使用期间存活（典型顺序：构造 `RayTracer` 并
  `readScene` → 构造 `ThinFilm` → 构造 `FilmTracer` 并绑定 → 追踪/渲染 →
  释放）。`RayTracer` 析构会删除其 `objects`（与原程序一致）。
- 所有传入 tracer 的波长表、终点辐亮度、背景和响应权重都被**复制**到 tracer
  内部；tracer 不保存指向调用方临时数组的指针。
- 每次 `traceRay` 的递归上下文和光谱向量都是调用局部状态；tracer 上只保存绑定
  表、复制的光谱/权重和预算设置。两个 `FilmTracer` 可以绑定同一 `RayTracer` /
  同一批 `Object*` / 同一 `ThinFilm` 并交错调用，计数器与累计结果互不串扰
  （`checks/film_target.cpp` 的 `transport/interleaved_tracers` 覆盖此点）。

## 4. 最小预览调用示例

```cpp
#include "RayTracer.h"
#include "FilmTracer.h"
#include "Image.h"
#include "ThinFilm.h"
#include <sstream>

// 1) 原有生产场景：读入并建好 BSP（三角形膜片 + 球形终点）
RayTracer scene(96, 64, 2, 1, 1);
std::istringstream in(
   "cameraPosition 0 0 3\n"
   "cameraLookAt 0 0 0\n cameraUp 0 1 0\n cameraScreenWidth 6\n"
   "triangle -8 -6 0  8 -6 0  0 6 0  FlatColor 1 1 1 null\n"
   "sphere 0 0 -6 2  FlatColor 1 1 1 null\n");
scene.readScene(in);

// 2) 光学资源：9 个波长槽（nm），空气两侧，3 对 560 nm 四分之一波布拉格膜
std::vector<double> wl = {400,440,480,520,560,600,640,680,720};
std::vector<ThinFilmLayer> coat;
double dH = 560.0/(4.0*2.1), dL = 560.0/(4.0*1.38);
for (int p = 0; p < 3; ++p) {
   coat.push_back(ThinFilmLayer(2.1, 0.0, dH, true));
   coat.push_back(ThinFilmLayer(1.38, 0.0, dL, true));
}
std::string err;
ThinFilm* film = ThinFilm::create(wl,
   std::vector<double>(9,1.0), std::vector<double>(9,1.0), coat, err);

// 3) 绑定预览 tracer
FilmTracer tracer(scene, wl);
tracer.bindFilm(static_cast<Triangle*>(scene.objects[0]), film, err);
tracer.bindEmitter(scene.objects[1], std::vector<double>(9,1.0), err); // 白色球形终点
tracer.setBackground(std::vector<double>(9,0.05), err);
tracer.setResponseWeights(/*R/G/B 三组非负权重，长度均为 9*/ wR, wG, wB, err);

// 4) 单射线，或用原 Image 出 TGA（线性值写入 Color，WriteTga(...,false) 截断到 0..1）
FilmTraceOutput out;
tracer.traceRay(Vector(0,0,3), Vector(0,0,-1), out);
Image image(96, 64);
tracer.renderToImage(image, err);
image.WriteTga(".task-build/film_preview.tga", false);
delete film;
```

## 5. 检查与运行

```bash
bash task_support/run.sh baseline   # 原球体/三角形/BSP/小图起点（不受新模块影响）
bash task_support/run.sh target     # 编译并运行 checks/film_target.cpp（无 main，
                                    # 由 task_support/driver.c 注册 optics/coherence/
                                    # transport 三组 TASK_CHECK），随后再跑 baseline
```

`checks/film_target.cpp` 用 `task_support/check.h` 注册 20 个用例：光学组含独立
单界面、Airy 解析相位积分、独立传输矩阵参照、斜入射 s/p、反向不对称层（含交换
两侧介质）、零厚度、同一相干层拆分、吸收与 1e6 nm 倏逝厚层稳定性、全部非法
输入/查询与资源复制；相干组核对 0.14792899408284024 与
0.07692307692307693 锚点、非相干厚度无关性、完整往返级数和相干块/非相干间隙
混合折叠；传输组实际搭建三角膜片与球形终点，核对多片同波长 `T1*T2` 乘积、
背面反向膜序、遮挡、深度/预算计数、W=1 与 W=3 的真实 BSP 查询数一致、
交错 tracer 状态隔离，并写出 96×64 TGA 读回核对尺寸、头、代表像素字节与
独立线性颜色参照（`.task-build/film_preview.tga`）。
