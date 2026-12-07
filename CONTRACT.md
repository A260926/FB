输入数据以data/scenario.json为例。baseRadius Rb∈[1,10000]，rollerRadius r∈[0.01,1000]，offset e有限且abs(e)<Rb+r，并要求y0=sqrt((Rb+r)^2-e²)>=1；pressureLimit∈[0,π/2)。knots为2..32个ID唯一的记录{theta,lift,d1,d2}，theta严格递增，第一项0、末项2π，相邻差>=0.001；lift∈[0,1000]，d1∈[-1000,1000]（长度/弧度），d2∈[-10000,10000]（长度/弧度²）。首尾lift/d1/d2以绝对1e-10相等。所有数有限。每段s(θ)是满足两端s/s'/s''的唯一至多五次多项式，归一参数u=(θ-θ0)/h时，端点一阶条件乘h、二阶条件乘h²。输入修改不保留旧段系数。须用s'的全部区间内实根与端点检查s>=-1e-9；更低的内部升程判422，包含segmentId/theta和value，不能只校验端点。微小负舍入可按0报告。

二维旋转R(φ)(x,y)=(x cosφ-y sinφ,x sinφ+y cosφ)，J(x,y)=(-y,x)。y=y0+s，C=R(-θ)(e,y)，C'=R(-θ)(y,s'-e)，C''=R(-θ)(2s'-e,s''-y)。N=JC'/|C'|，P=C-rN。α=atan2(e-s',y)，κ=cross(C',C'')/|C'|³，m=1+rκ。正的N是本约定向外法向；s=0,e=0时C顺时针绕半径Rb+r，P半径Rb，κ=-1/(Rb+r)。此处lift有效性保证y>=1，故速度不为0。

极值候选集合：每段端点；压力角驻点方程H=-s''y-(e-s')s'=0；令D=y²+(s'-e)²，B=y(s''-y)-(s'-e)(2s'-e)，曲率驻点方程G=2B'D-3BD'=0，撇号均为真实θ导数。H/G是有限次多项式；去除仅数值零的最高阶系数时须相对其系数尺度处理，不能把短段的大系数截没。恒零方程标为flat；否则找到全部(θ0,θ1)实根，包含偶重根，不能只依赖端点变号。可以用导数递归隔离、Sturm或区间方法；不限制具体算法。重复/跨段端点按角度1e-8合并。比较value以绝对1e-7为同值，取最早θ；非平坦孤立极值θ误差<=1e-6，value绝对或相对1e-7。常量/多点同值按上述规则，不要求恢复无限根。maxAbsPressure是在候选上比较abs(α)，minCurvature比较κ，minMargin比较m。最小m>1e-8为regular，m<-1e-8为undercut，其余critical；超过pressureLimit+1e-8才记压力角越限。分析不由显示/导出采样决定。

segmentId统一取该段起点结点的id；闭合末端2π按最后一段处理，不另造段。

HTTP：app.NewHandler(input []byte)创建version=1的有效项目。GET /project->{version,project}，GET /input为原始输入。POST /project以完整项目JSON为body，先验证及重建全部运动，成功替换并version+1；失败422且含error.code/path或segmentId，不改变旧项目和version。POST /pose {theta}，theta∈[0,2π]，返回{version,theta,segmentId,lift,d1,d2,pitch:[x,y],normal:[x,y],profile:[x,y],pressureAngle,curvature,margin}。段边界归后段，末端2π归最后段；几何在首尾相等。

POST /analyze {displayStep}，displayStep∈[0.001,1]，返回{version,maxAbsPressure,minCurvature,minMargin,status,pressureExceeded,samples}；三个极值对象都是{theta,value,segmentId,kind}，kind为endpoint/stationary/flat。samples是按下述离散网格的pose数组，峰值对象仍按连续分析取得。POST /export {step}，step同范围，返回{version,points:[[x,y],...],svg:string}。显示/导出网格为0、所有j*step<2π、全部结点、2π的升序并集，合并差<=1e-10，包含两个闭合端点；每点真正求P。svg为带闭合path的独立SVG，不是预制文件，points与svg表达同一轮廓。有效但undercut仍能查看和导出，并带status标签；不尝试修复成另一个轮廓。JSON保存导入采用GET/POST /project的project，不保存派生系数代替原运动条件。cmd/app支持-addr，默认127.0.0.1:8080，提供页面和接口。

公开可手算材料：Rb10,r2,e0,全圈s=0时κ=-1/12,m=5/6,α=0，P半径10。Rb10,r2,e3的静止圈在θ0时P=(2.5,sqrt(135)*5/6)。rise从θ0到π/2升4且两端一二阶导为0：s=4f(u)，f=10u³-15u⁴+6u⁵；在π/4有s2,s'=15/π,s''0。其压力角最负点的u是(0.05,0.5)内4*f'(u)^2-f''(u)*(12+4*f(u))=0的根，固定消费者只对这一解析特例独立二分；一般运动段仍需完整求根分析。默认fixture随后以同样规律返回并dwell到2π，最大绝对压力并列时取rise上的最早根。

输入的provenance明确标为人工构造的公开合成输入，数值与约束为产品内部示例，不声称来自行业标准。
入口：实现 app.NewHandler(input []byte) http.Handler，并提供 cmd/app 本地Web服务与可交互原生JS页面。保留 /input 只读原材料入口。目标用 bash task_support/run.sh，先运行新增app/task_cases_test.go中TestTaskNormal、TestTaskInteraction、TestTaskFailure（使用task_support/taskcheck.Run和c.Check），再运行不可由自写测试替代的公开HTTP消费者并构建cmd/app。
