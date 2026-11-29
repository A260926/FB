# 原始曲线覆盖接口
实现 C++17 的 `agg::rasterizer_bezier_exact`，头位于 agg-src/include/agg_rasterizer_bezier_exact.h，非模板实现位于 agg-src/src/agg_rasterizer_bezier_exact.cpp。使用已有 agg::rect_i 和 filling_rule_e。

公开 `void reset()`、`void filling_rule(filling_rule_e)`、`void add_path(path_storage&, unsigned path_id=0)`、`std::vector<double> coverage(const rect_i&) const`。默认 nonzero。add_path 读取指定 stop 分隔路径并追加快照，路径仍可正常 rewind 使用；不持有源指针。reset 清空几何，保留填充规则；每次 coverage 从当前全部快照求值，调用后继续追加、改规则、reset 都有效。空场景给全零。规则仅接受 fill_non_zero、fill_even_odd，否则 invalid_argument。返回 vector 独立拥有。

rect_i 在此明确表示左闭右开 [x1,x2)×[y1,y2)，行主序；其字段沿用现有名称。宽高零返回空，负宽高抛 invalid_argument。坐标和曲线控制点绝对值至多4096，矩形宽高至多256，均为有限数。只有 move_to、line_to、curve3、curve4、end_poly|close、stop；输入保证每条非退化轮廓简单闭合，不同轮廓互不相交或接触，但可严格嵌套，方向任意。允许重复的零长直线和降阶曲线。end_poly不带close也隐式连回起点，orientation标志不覆盖真实几何方向。损坏命令序列、非有限数值和越界数值抛 invalid_argument；检查后整次 add_path 才追加，失败保留旧快照。不要求自动验证简单性和轮廓相交的前置条件。

每个值是原始曲线定义的填充集与全局单位像素盒的交集面积，范围[0,1]；绝对误差不超过1e-9。此处不是与旧8bit covers逐字相同的要求。使用曲线与格线的参数根及多项式边界积分，允许自适应隔离/收敛根，禁止有限超采样、数值面积求积或把Bezier折线化作为面积真值。不能从控制多边形或单个中点决定覆盖。根在端点、重根相切、整条边在格线上时按几何面积解释，不多算，面积为零的接触不填。细分不足或数值无法达到精度时抛 runtime_error，不返回伪成功。非zero嵌套同向轮廓内部不重复贡献，evenodd与方向无关；求box不准影响外部轮廓判内。

同一对象对不同box、规则交替求值不串状态，整数分块拼接在1e-9内与整幅相同。禁止将独立轮廓的绝对面积相加后钳位模拟填充。解析面积的独立参照可从整段Bezier的Green多项式积分、简单单调图形的定积分，以及高精度独立根计算得到；测试侧可用收敛数值参照，但生产禁止数值面积求积。

头中另提供模板 `render_bezier_exact(const rasterizer_bezier_exact&, Renderer&, const typename Renderer::color_type&, const rect_i&)`。对box内面积先 clamp 到[0,1]，按 floor(255*A+0.5)转换cover，再调用现有 renderer_base 的 blend_pixel(x,y,color,cover)，由renderer继续裁剪。跳过cover=0允许。不得改旧渲染器或在新接口中另做RGB合成。目标例子用现有 RGB24、rendering_buffer 和 renderer_base 输出PPM。

新增 task_tests/coverage.cpp 以 TASK_CHECK 注册 integrals、topology、pipeline，分别覆盖曲线积分与降阶、嵌套规则与格线接触、分块及真实RGB blend。每组至少一条非空用例；不能只有尺寸或不崩溃判断。examples/exact_coverage.cpp 接收唯一输出文件路径，真实调用新光栅器和适配，写非空P6 PPM。`bash task_support/run.sh target`编译新实现、运行新测试和例子后联跑旧基线。支持文件不提供新接口实现。
