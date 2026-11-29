新增 `opennurbs_curvedcage.h/.cpp`，头包含opennurbs.h及所需标准头，公开以下非内联生产成员（内部布局自由，可使用pimpl）：
```cpp
class ON_CurvedCageBinding {
public:
  enum class Status { Success, NoPreimage, MultiplePreimages, Singular, Undetermined, InvalidInput };
  struct Options { unsigned long long max_boxes=200000; double residual_tolerance=1e-8; double parameter_tolerance=1e-7; };
  ON_CurvedCageBinding();
  ~ON_CurvedCageBinding();
  Status Bind(const ON_BezierCage&, const ON_Mesh&, const Options&);
  bool Parameter(int vertex_index, ON_3dPoint& q) const;
  bool Apply(const ON_BezierCage&, ON_Mesh& output) const;
};
```
Bind失败保留旧绑定；Apply失败保留output。Singular用于已能确定的奇异逆像；不能认证时Undetermined。此接口不降低整个[0,1]^3的排除和唯一性认证要求，不允许只给局部解。两参数容差用于尺度归一后的残差和参数误差。

新增独立例程 `examples/curvedcage_demo.cpp`，接受唯一输出路径。例程使用 `task_support/cage_fixture.h` 的固定正常rest/target和网格，通过新增类Bind/Apply，写恰含该成功结果网格的3dm（版本80）。固定消费者独立核对例程本次产物。fixture只构造数据、解析期望和3dm读写，不含逆像或绑定实现。生产模块不能从task_support/tests/examples取得实现。

正常fixture的rest为F(u,v,w)=(u,v,w+.2uv)，target为G=(2u+.1v,v,w+.4uv+.3u²)，每轴degree2。可手算q=(x,y,z-.2xy)，但生产必须通用全域认证。失败对照的折叠rest为((u-.5)²,v,w)，每个测试点有两个内部非奇异逆像u=.2,.8；必须MultiplePreimages，不能选残差较小者。正常网格含6个顶点/2面、接缝UV和法线副本及颜色。固定消费者检查独立拥有、参数、Apply、双/单精度坐标、cofactor法线、属性、两次目标、无静止法线、反射和失败保留；正式作答还须补题面完整数值用例。
