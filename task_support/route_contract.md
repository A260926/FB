# 世界轨迹路线接口

新增 motion_route.h/.cpp，C++17，namespace motion_route。头文件可包含 vec.h/quat.h，前置声明 database，必须能独立包含。不得为解决头文件的非 inline 定义而删除既有功能；随附 runner 将生产实现和消费者放在一个 translation unit，示例也如此构建。

公开类型（字段顺序不限）如下：
```cpp
struct se2 { double x=0,z=0,yaw=0; };
struct request {
 int start_frame=0; se2 placement;
 std::vector<std::vector<int>> candidates;
 std::vector<std::vector<float>> queries;
 std::vector<se2> targets;
 double feature_weight=1, position_weight=1, heading_weight=1;
 double seam_position_weight=1, seam_velocity_weight=1, jump_cost=0;
 size_t expansion_budget=100000;
};
struct result {
 bool has_route=false, optimal=false;
 double cost=std::numeric_limits<double>::infinity(), lower_bound=0;
 size_t expanded=0;
 std::vector<int> frames;
 std::vector<se2> placements, world_roots;
};
result solve(const database&, const std::vector<std::pair<int,int>>& jumps,
             const request&);
void sample(const database&, int frame, se2 placement,
            std::vector<vec3>& model_positions,
            std::vector<quat>& model_rotations);
```

坐标与代价：沿用上游 Y 向上。se2 在 XZ 平面作用，yaw 绕 +Y 右手旋转，应用 x'=cos(yaw)x+sin(yaw)z+tx，z'=-sin(yaw)x+cos(yaw)z+tz。根为骨0，且只能有XZ平移和Y旋转；根的源变换为 G[f]。四元数 q/-q 等价。placement=A 是整份源动画到世界的刚性变换，不是根自身。其他骨无缩放，局部父索引严格小于自身。被 start_frame、candidates 或 jumps 引用的每个 frame 必须恰好属于一段 [range_start,range_stop)，区间不重叠，可留不被使用的间隙。

初始状态 (f=start_frame,A=placement)。一条边消费一个 tick。只有 f 的自然后继 n=f+1 仍在同一段，才可扩展。自然边目的 n；显式 jumps 的 (f,g) 是另一种允许边（可跨段），其目的 g 必须能在后续需要时再自然推进，不把末帧夹取当推进。所有边目的都必须出现在 candidates[t] 中。重复候选/重复跳转去重，不改变解；自然边不算 jump。自然边保持 A；跳转边令 A'=A*G[n]*inverse(G[g])。因此跳转的世界根等于旧动作先推进一个 tick 的根，源姿态取 g，之后继续用 A'。返回的 frames/placements/world_roots 长度为 H，只包含每一步之后的状态。

每步的节点代价：feature_weight * sum_d(((queries[t][d]-offset[d])/scale[d]-features[g][d])²)，加 position_weight*世界根XZ到targets[t]的距离平方，加 heading_weight*世界根朝向与target的 (cos,sin) 向量距离平方。不要对 yaw 做不连续的直接相减。所有累加用 double。features 已经归一化，query 是原始单位。

显式跳转另加 jump_cost，以及 seam_position_weight*sum_b |P_n[b]-P_g[b]|² + seam_velocity_weight*sum_b |V_n[b]-V_g[b]|²（b>0）。P、V 均通过上游 forward_kinematics_velocity 求出，再表达在各自当前根的坐标里。V 是模型空间速度旋到当前根轴下，保留根运动贡献；不是对去根位置做差分，也不减根速度。单位为米和米/秒。根对齐后这就是同一坐标系的接缝比较；自然边接缝代价为零。H 是 candidates/queries/targets 的共同长度，1..16；frames<=512、bones<=64、features<=64，每步候选1..32。图和请求由调用方给出，不要求全连接搜索，不训练神经网络，不读资源二进制。

解的排序为总代价（double 正常舍入）然后 frames 字典序。返回完整合法路线，不把不完整前缀当路线；最优并列时也要遵守字典序。不能把拥有不同 A 的相同 (t,frame) 合并。搜索允许 branch-and-bound/best-first 等精确方法，不允许截取 beam 后声称最优。expanded 计实际展开的非终点前缀数，不能超过 expansion_budget。预算零也合法。可使用非负剩余代价的可采纳下界；无须指定某种启发式，但提供的下界必须覆盖尚未探索的所有路线，不得用 incumbent cost 冒充。

耗尽预算时保留发现的最好完整路线（若有），optimal=false，并给出包含全局最优值的下界；若完整搜索已证明最优则 optimal=true 且 lower_bound=cost。无路线且已穷尽时 has_route=false、optimal=true，cost=lower_bound=+inf。未穷尽且无路线时 has_route=false、optimal=false、cost=+inf，lower_bound 必须是有效下界。可在预算内找到并保留初始可行解，任何搜索工作都要诚实计入 expanded；同一个请求可用更大的预算从头重算。

sample 实际调用上游 FK，整骨架施加该 placement，输出世界骨架的 model positions/rotations，供原 linear_blend_skinning_positions 消费。禁止另写一个仅示例使用的蒙皮器。合法帧末端允许采样，solve 的边则仍须有自然后继。非法索引、维度、不有限输入、非正scale、负权重、非单位骨四元数（平方长度误差>1e-4）、非法根/骨架/区间都抛 invalid_argument；输入不变，sample失败时两个输出不变。给所有数组提供实际有限合法值；不要求读取缺失/坏的上游二进制文件。

新测试 checks/motion_route.cpp 使用 task_support/check.h 的 task_cases/task_case_count，placement/search/skinning 三组，每组有真实 TASK_CHECK。不写main。独立枚举小图上的全部路线并用独立SE2/FK参照核对成本、位置和字典序。必须有两条前缀到同一frame但placement不同、短期好而长期差、根旋转非交换、非单位特征scale、相同位置不同速度的接缝、段末、断图、零预算/部分预算/足额预算。比较小预算报告下界与枚举真值，不只比较两次 solve。skinning 用含非零rest骨的合成三角形，核对实际原LBS顶点。

examples/motion_route.cpp 接收 SVG 输出路径，程序生成至少两段带转弯和四骨的动画、小型三角形蒙皮，求至少四步路线，重放 sample 和原LBS，写出非空的 <svg> 和实际 <polygon>，显示多帧蒙皮轮廓及目标/实际根轨迹；数值失败非零退出。完成数值检查并成功写出后，打印单独一行 ROUTE_DEMO_COMPLETE。不使用窗口、raylib、网络或上游非代码数据集。
