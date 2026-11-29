生产接口（命名空间 yocto，vector 是 std::vector）放入要求的新头文件，声明是契约而非已有实现：

```cpp
struct reaction_mesh { vector<vec3f> positions; vector<vec3i> triangles; vector<vec2f> texcoords; vector<vec3i> triangles_texcoords; };
struct reaction_params { double dt=0.1, du=0.16, dv=0.08, feed=0.035, kill=0.065; };
class reaction_surface {
public:
 reaction_surface(const reaction_mesh&,const vector<double>& u,const vector<double>& v);
 const vector<double>& u() const; const vector<double>& v() const;
 void advance(const reaction_params&,int steps);
};
struct reaction_textures { texture_data concentration; texture_data normal; };
reaction_textures bake_reaction(const reaction_surface&,int width,int height,double height_scale);
```

reaction.h 包含 yocto_shape.h；bake.h 包含 reaction.h、yocto_scene.h。内部组织自由，surface拥有几何、UV、状态和稀疏算子，调用方可销毁输入；不同surface无共享可变状态。几何非退化、有限、组合二流形且有一致绕向，可开边、多分量；不按相同位置焊接。几何索引/UV索引逐面独立，UV有限且在闭单位方形内、每面UV非退化，允许镜像；每活几何点必须被引用。非法构造抛invalid_argument。UV正面积重叠允许构造，但烘焙必须拒绝（包括同一chart自覆盖），共享边/点不算重叠。

每面面积A、P1帽函数梯度g_i，M_i=sum(A/3)，K_ij=sum(A dot(g_i,g_j))。不修改K的负非对角/钝角权重。每步先用旧u/v同时算 rU=u+dt*(-u*v*v+feed*(1-u)), rV=v+dt*(u*v*v-(feed+kill)*v)，再分别解 (M+dt*du*K)u_new=M*rU 和 (M+dt*dv*K)v_new=M*rV。自然零通量；dt有限正、其他参数有限非负；steps>=0，零步也检查参数。负浓度本身不非法，不截断浓度。状态和求解使用double，稀疏矩阵/迭代法或稀疏分解均可；每次求解相对残差<=1e-10，含反应小例与独立稠密参照误差<=1e-8，纯扩散每分量质量相对误差<=1e-9。算子仅构造一次，存储随顶点/边线性增长，至少支持100x100格曲面；不组装全顶点平方稠密矩阵。一次advance的全部steps成功才发布；参数非法抛invalid_argument，非有限中间量或求解失败抛runtime_error并保持旧值。

纹理尺寸均正且height_scale有限；像素中心((x+0.5)/width,(y+0.5)/height)在UV三角形内时，用重心插值u写浓度RGB=(u,u,u)、alpha=1。边界共中心取原面编号最小者；空白RGBA=(0,0,0,0)。不做填缝或mip。返回的两张texture_data均linear=true、nearest=true、clamp=true、pixelsf按行排列。法线在每面按v的曲面梯度G=sum(v_i*g_i)算N'=normalize(N-height_scale*G)，N为面绕向单位法线；然后编码为(1+normalmap)/2。normalmap必须使同一面几何、flat法线及该面UV通过既有scene.eval_normalmap恢复N'；请读该函数的绿色通道和镜像约定，不用二维图像差分。相同世界曲面及状态换UV分岛/旋转/镜像，得到的世界法线一致；折边两面可有不同N。返回前检查全局UV重叠，无部分结果发布。烘焙不改状态，失败后仍可推进和更换合法分辨率烘焙。相邻点归属用明确的数值容差，不通过大面积缩小三角形规避覆盖。

示例写argv[1]的P3 PPM（>=8x8，完整像素），无需窗口或图片库输出。新测试使用4个给定group；独立参照不能调用生产求解器作为期望。必需生产头和源由脚本强制编译，probe.cpp只检查常量正常例，不提供算法。
