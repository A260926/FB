# 隐式曲线三角片接口
只用 C99、标准库和随附头文件；所有新增函数应在不调用 gl3wInit、不创建 tpContext、不调用任何GL函数的条件下运行。当前生产头仍可借由 TARP_IMPLEMENTATION_OPENGL 编译；随附GL loader只是为了完整链接既有头中的其他未调用函数，运行时函数指针保持NULL。无需GPU或系统GL开发包。

在 Tarp/Tarp.h 的公开声明部分加入以下类型和入口；读取原 _tpGLPath、_tpGLContour 的桥接放在该文件的实现部分。新 Tarp/TarpImplicit.h 放数值分类、隐式属性与片构造，可以由主头内部包含，支持实现单元也会在主头后强制包含该新头；不能要求调用方构造另一份路径。task_support/tarp.c 是正式实现单元，在target模式以 TARP_ENABLE_IMPLICIT 编译；可用此宏启用新实现。

```
typedef struct { double x,y,k,l,m; } tpImplicitVertex;
typedef struct {
    tpImplicitVertex v[3];
    int kind;   /* 0=solid, 2=quadratic, 3=cubic */
    int side;   /* -1 or +1 */
    int weight; /* -1 or +1 */
} tpImplicitTriangle;
typedef struct { tpImplicitTriangle *triangles; size_t count; } tpImplicitMesh;
TARP_API tpBool tpPathBuildImplicitMesh(tpPath path, tpImplicitMesh *out);
TARP_API void tpImplicitMeshClear(tpImplicitMesh *mesh);
TARP_API int tpImplicitMeshWinding(const tpImplicitMesh *mesh, double x, double y);
```

调用方将mesh初始化为{0}，可以再用同一out生成别的path。遵循现有Tarp约定，tpFalse成功、tpTrue失败。成功时释放out旧存储并替换成完整独立网格；失败时out所有字段及旧内容不变，错误文本可从tpErrorMessage读取。Clear幂等，释放后置零；NULL可直接返回。构造不修改path，不依赖renderCache、不要求先DrawPath。清空、编辑、销毁源以后，旧mesh不变，再构造读新的路径；允许两个path交错。无需跨调用缓存。

数据来源是原路径锚点与入/出手柄，不是_flatten输出。相邻锚点之间依次用 previous.position、previous.handleOut、current.handleIn、current.position 作为三次控制点。闭合的末段按上游close及首尾锚点/手柄语义处理，显式同端点但手柄非零的曲线段不能被误删。输入允许任意方向闭合轮廓、孔、相交轮廓与单条三次曲线的回环/尖点。空path或仅一个锚点的轮廓不贡献面积；至少两个锚点的非闭合轮廓报错。NULL输出、无效path、非有限坐标或绝对值超过4096时报错。正则S形、loop、精确cusp、degree-elevated quadratic和直线都必须有成功输入，不能把某一类整体拒绝。严重数值病态可明确失败，不能用固定细分上限后接受错误几何。

每个三角片的x/y是物体空间坐标。只要查询点在该空间三角域内，就按重心坐标对k/l/m做仿射插值。kind=0总是通过；kind=2通过条件为 side*(k*k-l)<=0；kind=3为 side*(k*k*k-l*m)<=0。通过后贡献 weight*sign(cross(v1-v0,v2-v0))，整张mesh先求和，得到原始路径的有符号绕数。消费者只能读网格，不能回调原path、求原曲线根或偷偷走旧flatten。非zero是winding!=0，evenodd是abs(winding)%2==1。不得对每片先套填充规则再alpha合成。三角形共边采用同一个几何top-left半开规则，不能因三角形顺/逆绕序相反而双计或漏计；curve零集上的精确点归属可自行约定，其他地方要准确。

属性代表真实隐式曲线，不是t坐标插值，也不是屏幕采样拟合。可以按曲线代数分支在精确参数处分割，但不能以平直度/像素尺寸/采样数决定几何片数。输出中不允许NaN/Inf或零面积三角形，零面积的曲边区域忽略。输入含非直线弧时，输出应有非恒等隐式属性的kind=2/3曲边片，不能全用solid细三角形冒充。普通曲线的片数不依赖后续显示大小。可将全部三角顶点位置统一应用任意可逆仿射变换，k/l/m、kind、side、weight保持原值；查询应得到变换后的绕数（反射自动反号），无需重新构造网格。需使用double计算属性，原tpFloat输入值按其实际float值解释。用于数值比较的点距真实曲线及三角共边至少1e-7*max(1,包围盒对角线)；在该范围外不能用任意宽的epsilon带抹平分支。零集残差按各项量级归一后不超过1e-8，并且属性场不能恒零冒充曲线。

新测试 task_tests/implicit.c 用 task_support/check.h 的task_cases/task_case_count注册algebra、winding、reuse，各组真正用TASK_CHECK断言。algebra从原始曲线独立Bernstein求值，核对S形/loop/cusp/二次/直线的零集和两侧；winding独立隔离水平射线与原始三次曲线的根，核对方向、嵌套孔、自交、多片共边，不能只让两个新入口相互比较；reuse核对源寿命、编辑、失败保留、重复build、以及对同一mesh顶点做非等比缩放/错切/反射后的判定。放大场景要有旧平直度折线会判错而隐式片正确的点。实现中不做数值面积积分，这里交付的是分辨率无关的几何片和点内外查询，不要求像素面积抗锯齿。

examples/implicit.c接收唯一PPM输出路径，调用新构造和CPU网格消费者，画带孔轮廓、S形与单段回环的组合，输出非空P6 PPM。可以用像素中心判内。不得调用tpContextCreate、gl3wInit或任何GL函数，不依赖窗口。target脚本编译新测试、新数值头与正式主头，强制三组真实运行，运行例子并联跑既有CPU展开基线。文档说明与旧展开路线的区别。支持材料不提供三次分类、KLM或曲边修正的实现。
