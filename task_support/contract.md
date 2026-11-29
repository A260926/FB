# Circle packing texture charts

新增能力用 Euclidean circle packing 得到圆盘纹理参数化。没有指定的边界 UV。原 GMesh 的世界坐标只用于保留模型、检查合法性，不用于把边长硬锁为原三维距离。两个生产模块都进入离线构建，不能只放在例程里。

## Public C++23 interface

`libHh/CirclePackingMetric.h` 包含 `libHh/GMesh.h`、标准库容器，在 `hh` 中公开以下接口，允许自行增加私有成员。

```cpp
struct PackingInput {
  std::map<int, double> radii;
  std::map<std::pair<int, int>, double> edge_cosines;
  std::map<int, double> boundary_curvatures;
};
struct PackingOptions {
  double tolerance = 1e-9;
  unsigned max_iterations = 200;
};
struct PackingSolution {
  std::vector<int> vertex_ids;
  std::vector<double> log_radii, curvatures, residuals;
  unsigned accepted_steps = 0;
  bool converged = false;
};
class CirclePackingMetric {
 public:
  CirclePackingMetric(const GMesh&, const PackingInput&);
  const std::vector<int>& vertex_ids() const;
  std::vector<double> initial_log_radii() const;
  std::vector<double> curvatures(const std::vector<double>& log_radii) const;
  std::vector<double> jacobian_action(const std::vector<double>& log_radii,
                                     const std::vector<double>& direction) const;
  PackingSolution solve(const PackingOptions& = {}) const;
};
```

`libHh/CirclePackingUv.h` 包含上面的头，在 `hh` 中公开：

```cpp
struct PackingUvReport {
  PackingSolution metric;
  std::vector<std::array<double, 2>> uv;
  double max_relative_edge_error = 0;
};
PackingUvReport make_circle_packing_uv(const GMesh& source,
                                     const PackingInput& input,
                                     GMesh& output,
                                     const PackingOptions& options = {});
```

所有按顶点排列的 vector 都按原顶点 ID 升序，包括 report.uv；边的 key 必须是升序端点 ID，不用稠密 ID 当下标。metric 对象拥有构造时的拓扑、交角、目标和初值快照，构造后原网格及 input 的修改或销毁不能改变它，查询先后顺序也不能改变结果。

## Supported data and the metric

source 是单个连通、定向、三角二流形圆盘：恰好一个简单边界环、Euler characteristic 为1，全部顶点属于面、没有非流形角扇。允许非稠密 ID 和非平面的三维形状；三维位置有限，每个原三角形面积严格为正。拒绝闭合面、多洞、多个分量、非三角面、孤立顶点和非流形输入，不自动切图。支持到10000顶点；顶点和边之外不保留全局二次规模的容器。

radii 必须恰好覆盖全部顶点，值有限且在[1e-4,1e4]；edge_cosines 必须恰好覆盖全部无向边，值在[0,1]；boundary_curvatures 必须恰好覆盖边界顶点，每项有限、严格在(0,pi)内，总和与2*pi相差不超过1e-10。内部目标曲率是0。没有未知、重复反向或缺失的键。选项 tolerance 在[1e-10,1e-5]，max_iterations 在[0,1000]。数据在调用旧内核的断言式接口前检查，非法输入抛 std::invalid_argument。

令 u_i=log(r_i)，固定交角余弦为 c_ij。共享边长为 sqrt(r_i*r_i+r_j*r_j+2*r_i*r_j*c_ij)。每个面按这些边长用余弦定理求真实内角；内部 K_i=2*pi-角和，边界 K_i=pi-角和。initial_log_radii 返回原始 log 半径减其算术平均，solve 的所有状态也采用 mean(u)=0。初始全部半径整体正缩放、平移旋转三维位置后，只要仍在输入范围内，最终度量和 UV 应一致。不要把每个面的圆半径单独重置或独立调整共享边长。

curvatures 返回这个度量的 K。jacobian_action 返回解析曲率 Jacobian (dK/du)*direction，两项都不修改状态。查询 u 长度必须与顶点数一致且每项在[-25,25]，direction 同长且有限、绝对值至多1e6；非法向量抛 std::invalid_argument。全1方向应在零空间内。三角内角、共享边导数的依赖要完整，不能仅保留对角线。局部自动微分可以使用，逐坐标有限差分不能作生产 Jacobian。

## Solve and develop

用局部解析导数和稀疏邻接/矩阵向量乘法，消除常数零空间后求解曲率差。可以使用阻尼 Newton/等价的局部二阶方法；不建立稠密 n*n 矩阵，不用原有 UV 的调和均值或固定圆边界代替这个度量问题。每次试探检查有限性及数值可用性，用真实曲率残差决定是否接受，接受后共享边、全部受影响角和曲率必须来自同一个 u。有效迭代保持 u 在[-25,25]，超出时缩步，不裁剪已提交状态。求解线性系统和缩步均有有限的终止保护。

residuals 记录初始及每次真正接受后的 max_i abs(K_i-target_i)，长度为 accepted_steps+1，有限且单调不增，舍入容差1e-12。accepted_steps<=max_iterations。converged 当且仅当最终残差<=tolerance，不能因步长小或上限耗尽置true。上限耗尽或搜索停滞返回最后合法状态，curvatures 和 log_radii 必须对应；max_iterations=0 也按此规则返回，不抛选项错误。相同输入重复调用结果确定。

make_circle_packing_uv 使用同一求解器。未收敛抛 std::runtime_error，output 原样。收敛后按内蕴边长逐面在平面中发展：锚定 ID 最小的边界顶点为(0,0)，沿输入面绕序、使面内侧在左的下一条边界边放到正X轴上，其余面正绕序。不能在遇到已经放置的顶点时悄悄丢弃另一条路径；所有边都要与求出的度量核对。max_relative_edge_error=max_edges abs(length_uv-length_metric)/max(1,length_metric)，不超过1e-5；每个面的有向面积严格为正。不能通过后续UV松弛改掉圆打包边长来隐藏发展不闭合。数值发展或闭合失败抛 std::runtime_error，不给半成品。这里只支持上述凸转角圆盘，不处理多图表切割。

成功 output 是source的独立副本，原点面 ID、拓扑、三维位置、其他字符串及角法线/颜色都保留。新 uv 写到顶点及其每个面角，覆盖旧 uv；半径以 cp_radius 键写到顶点，保留至少9位有效数字。report 使用 double；GMesh 自身的几何/属性读取保留上游float精度。source==output 时抛 std::invalid_argument。无论哪种失败，source、input 和已有 output 都保持。结果经 GMesh::write/read 后，全部角UV仍能读回并对应同一个ID，绝对/相对组合误差不超过1e-5；还能继续用旧 split_edge 编辑。

## Regression and example

新增 test/CirclePacking_task_test.cpp，包含 task_support/check.h，以 task_cases/task_case_count 注册 metric、solve、development 三组，每组至少一项有实际TASK_CHECK的具名回调，不定义main，不跳过。

metric 独立用余弦定理核对不等半径、不同cos值、边界/内部曲率和Gauss-Bonnet总和；用中心差分核对jacobian_action，并检查常数零空间、稀疏ID、快照所有权。小图上的Jacobian作用相对/绝对误差<=2e-6，曲率<=1e-10。

solve 要有6三角轮盘的解析参照，以及至少含两圈自由顶点的非对称已知平坦度量：例如对边界严格凸的两圈平面相切圆网做不穿过任何圆的Möbius变换，从变换后的圆得到不同半径和独立边界转角，再用不同初值反求。用原已知半径归一化后的解作参照，检查残差和每次接受统计，不只检查converged。还要有边上c!=1的已知解或独立高精度参照；初值整体缩放不改变结果。正常小图200步内达到1e-8，半径对数与已知解差<=1e-6。加入极小预算、不合法目标和非有限输入，确认返回/异常不虚报。

development 独立核对每一条边、全部三角面绕序和每角UV；测试非均匀边界转角、多圈自由顶点、原三维形状改变、坏输入后合法重试、输出已有内容失败不变、持久化后继续拆边。必须有能使“只给边界排均匀圆周再调和”失败的非对称例子，并证明该替代方案不满足原边长或目标角亏。记录至少一个非收敛调用没有发布output。

新增 examples/circle_packing.cpp，接收一个.m路径，实际通过make_circle_packing_uv生成非对称圆盘，写出UV及cp_radius，重读检查非空并输出实际顶点/面数及残差，错误返回非零。运行链不下载依赖、不启窗口。README补上度量意义、接口和未收敛行为。
