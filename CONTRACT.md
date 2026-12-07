这是内部产品数学模型，输入的observer/illumination/displayMatrix均随公开材料给定；不声称这些人工数组是某个真实CIE标准观测者或灯源。波长只用作曲线横轴，积分权重已经包含波段宽度。

数据结构以data/scenario.json为例。bands为3..31个正的严格递增有限数；observer.x/y/z与每个illum.power均同长度且非负有限，恰好2个illum且ID唯一，每个illum与y的内积>0。displayMatrix为3x3有限数。pigments为2..6个ID唯一的颜料，costPerUnit为0..1000000整数；calibration.thickness在[0.001,10]，black/white等长。recipe.totalUnits为1..24，units为同颜料顺序的非负整数且和固定；thickness为[0,10]；backing和targetReflectance每值[0,1]；maxActive为1..3；bounds为每颜料[0,totalUnits]内的整数闭区间；locked为null或界内整数，current units须满足全部约束。没有可行配方时solve返回422 error.code=NO_RECIPE；非法输入返回422并含path，版本不变。JSON数字非有限/重复ID/尺寸不匹配等先拒绝。

原料标定每波段用Rb黑底、Rw白底，要求0<Rb<1且Rb<Rw<=1。设T²=(Rw-Rb)*(1-Rb)，T=sqrt(T²)，a=(1+Rb²-T²)/(2Rb)。a<1-1e-12拒绝；|a-1|<=1e-12用K=0,S=Rb/((1-Rb)*d0)，其余b=sqrt((a-1)*(a+1)),S=asinh(b*Rb/T)/(b*d0),K=(a-1)*S；结果须有限，S>0,K>=0。不要把一般负K夹成0。固定配方K_j=Σ(units_i/U)*K_ij，S_j同式。薄层r=K/S,a=1+r,b=sqrt(r(r+2)),q=b/tanh(b*S*d)，反射R=(1-Rg*a+Rg*q)/(a-Rg+q)；K=0时q=1/(S*d)，d=0直接R=Rg。正确范围结果允许1e-12舍入夹回[0,1]，不能用不稳定exp导致溢出后蒙成黑色。

每个照明I，k=100/Σ(I*ybar)，XYZ=kΣ_j(I_j*R_j*[xbar_j,ybar_j,zbar_j])；白点为同I下R全1得到的XYZ。f(t)=cbrt(t)若t>(6/29)^3，否则t/(3*(6/29)^2)+4/29；Lab=[116f(Y/Yn)-16,500(f(X/Xn)-f(Y/Yn)),200(f(Y/Yn)-f(Z/Zn))]。目标颜色对targetReflectance用同一照明求出。ΔE76是两个Lab的欧氏距离，objective=max(两ΔE)。显示用displayMatrix乘XYZ/100，逐分量夹[0,1]后gamma(v)=12.92v(v<=0.0031308)，否则1.055*v^(1/2.4)-0.055；rgb返回0..1实数。此显示夹取只用于色块，不修改XYZ/Lab/objective。

全部可行整数向量按observer/illum原数组和pigment原顺序枚举。最优主目标以绝对1e-9判断同值；同值再按Σunits_i*costPerUnit、非零个数、units原顺序字典序最小；不可把遍历顺序当择优。普通数值输出绝对1e-7或相对1e-7，整数及版本准确。当前配方不参与目标优先，最优结果与当前份数无关，所有固定sum/lock/bounds/maxActive不可绕过。

app.NewHandler(input []byte)创建version=1的内存项目，GET /project返回{version,project}，GET /input返回原始输入；POST /project以整个project为body，完整校验/标定成功后替换并version+1；失败不改。POST /calibrate body{}返回{version,pigments:[{id,K:[],S:[]}]}不改项目。POST /evaluate body{units:[]}用这些临时配比及当前其余设置返回{version,reflectance:[],illuminants:[{id,XYZ:[],Lab:[],rgb:[],deltaE}],worstDeltaE,cost}，不修改当前配方。POST /solve body{}返回evaluate的同类输出，外加units与feasibleCount；不改当前配方或version。POST /apply body{version,units}须版本等于当前且配比满足当前约束，重新计算后只替换recipe.units并version+1，返回{version,project}；过期409，其他错误422且不改。页面保存/导入使用同一project JSON，导入走POST /project；派生参数不覆盖calibration。cmd/app支持-addr，默认127.0.0.1:8080，提供页面及上述HTTP接口。

输入的provenance明确标为人工构造的公开合成输入，数值与约束为产品内部示例，不声称来自行业标准。
入口：实现 app.NewHandler(input []byte) http.Handler，并提供 cmd/app 本地Web服务与可交互原生JS页面。保留 /input 只读原材料入口。目标用 bash task_support/run.sh，先运行新增app/task_cases_test.go中TestTaskNormal、TestTaskInteraction、TestTaskFailure（使用task_support/taskcheck.Run和c.Check），再运行不可由自写测试替代的公开HTTP消费者并构建cmd/app。
