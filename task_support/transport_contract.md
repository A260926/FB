# 自适应叶级六向输运

transport.hpp 固定公开接口。坐标向量和RGB均为三个double。cell的level为0..20，整数x/y/z各在[0,2^level)，对应root.origin+root.side*(x,y,z)/2^level、边长root.side/2^level。输入叶顺序任意，输出radiance/mean保持输入顺序。叶集合须不重叠、无缺口地覆盖根，细化处必须由完整8子树覆盖；禁止同盒重复、祖孙同时出现。root.side正有限，原点有限；叶extinction有限非负，albedo有限在[0,1]，emission逐通道有限非负。输入至少1叶。构造必须复制所需数据且不修改输入；非法输入抛invalid_argument。没有外部依赖或在线素材。

方向d依次+X,-X,+Y,-Y,+Z,-Z，单位速率、角权重w=1/6。每叶i的边长h_i、体积V_i=h_i^3；sigma_s=extinction*albedo，sigma_a=extinction-sigma_s，j_i=emission，j的量纲为每单位长度的辐射源而非已乘消光的颜色。未知数L_i,d是叶内常数RGB，M_i=sum_d L_i,d/6。方程逐通道为

  (sigma_t_i V_i + h_i^2) L_i,d
  - sum_{incoming internal patches (j,i)} area_patch L_j,d
  - sigma_s_i V_i M_i
  = j_i V_i + sum_{incoming root patches} area_patch B_d.

一个坐标轴方向只有一张入面、一张出面。内界面按真实共面交叠矩形划片；面积在两侧完全相同，不能各算一份不相容面积。不要求2:1平衡。Boundary[d]是在相应射入根域一面的入射辐射，整面常值且RGB非负有限，外流是相应边界叶的L_i,d；方向标签是传播方向，不是边界外法线。真空叶sigma_t=0时不除零，仍传递辐射。faces()每个内面片只保存一次，以a的外法线axis/sign指向b；根边界b=SIZE_MAX。反向关系由同面片恢复。叶各面片面积之和须等于h²，没有重叠、缺口或点/线接触面积。

solve求解整个6N系统，可采用有向扫掠预条件、稀疏Krylov或其他方法，不限定具体算法。不得构造(6N)^2稠密矩阵、仅固定扫几轮或以相邻迭代差代替残差。返回residual为max_i,d,c |完整方程左侧-右侧| / max(1,max_i,d,c |右侧|)，须<=Options.tolerance。tolerance有限且0<值<=1e-3，max_applications>0。operator_applications计每次完整稀疏算子评估，含独立残差核对；上限到达尚未收敛抛runtime_error，不能返回成功。至少在tolerance=1e-9、max_applications=20000时使小型有吸收/高反照率(0.99)正常案例成功，不能统一拒绝合法散射。若出现显著负辐射或非有限量要失败；不能逐叶clamp掩盖残差。

balance()按同一解计算RGB：incoming/outgoing为全部根边界的面积×方向辐射×1/6之和；absorbed=sum_i sigma_a_i V_i M_i；emitted=sum_i j_i V_i。应满足incoming+emitted-outgoing-absorbed接近零，误差可由累积方程残差估计。Field的public radiance/mean是可读结果；调用方不得改写它们后再调用balance/integrate，写进文档。内部所需快照独立持有，不引用外部vector或已析构Medium。多个Field互不覆盖。

Field::integrate沿O+tD的[tmin,tmax]，D不归一化，所有值有限、方向非零、0<=tmin<=tmax。RGB background有限非负。先裁到根域，根外真空；零长/未相交返回背景。叶内使用源S_i=j_i+sigma_s_i M_i；实际长度ds=|D|*(t_out-t_in)，T=exp(-sigma_t_i ds)，E=S_i*(-expm1(-sigma_t_i ds))/sigma_t_i，sigma_t=0时E=S_i*ds。按近到远预乘合成，最后加累计T*background。不把边界入射再加进此形式解；它已参与散射源的求解。共享面、边或角不得重复积分零长度；边界归属确定且方向反转/切段组合一致。无效Field或射线抛invalid_argument；TraceStats每次归零，cell_tests记录真实叶盒相交检查次数，不能不计准备阶段逐叶扫描。

存储随叶数N与面片数F增长，不能分配最细均匀网。邻接建图用层级/空间键寻找邻面，topology_tests记录实际叶对几何面关系测试数(不是成功面数)，构造与准备阶段均计入；8192叶以上的案例须小于N*(max_level+1)*128，不能执行完整N²遍历再谎报。对于大量局部细化、测试射线只经过一小条区域的材料，cell_tests须小于N/8；所有叶盒都求交后排序不符合此要求。小网格独立参照可以用全叶对和稠密求解，限制只针对生产路径。

write_transport_preview(path,albedo)在内存中生成至少两层细化的介质。复用原FBM/SDF与火焰色表；场景和相机相同，仅散射系数随albedo变化。无参数旧CLI及原函数继续保持。CLI --transport PATH调用默认0.85；examples/transport_preview.cpp接收argv[1]并调用albedo=0。每张至少32×32，P6/maxval255，有限非恒色图。两种模式都经过同一个Medium、solve、Field::integrate生产链。可把原噪声函数提到共用模块；如新增生产文件须加入link_target.sh各构建入口，不复制不同实现的噪声或成像器。
