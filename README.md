# 原创合成织造输入与完整求解契约
此数据仅模拟升综式织造草图，不连接机械。warp列、pick行均从0开始。threading[warp]指定此经线属于哪个综框；tieup[treadle][shaft]为0或1，表示此踏板是否提升该综框；treadling[pick]指定该纬次只按一个踏板。成布格cloth[pick][warp]=tieup[treadling[pick]][threading[warp]]，1表示经线在上，0表示纬线在上。不做真实织物力学或图形渲染算法。

GET /api/project返回当前草图。POST /api/solve接受{target:矩形0/1/null数组,locks:{tieup:[{treadle,shaft,value}],treadling:[{pick,treadle}]}}，基于当前threading和原始tieup/treadling求候选，不写回当前草图。null格无要求，其余格必须满足。locks要求指定位置为指定值，不一定等于原值。cost=与当前tieup不同的位数+与当前treadling不同的纬次数；返回全局最小cost。多个最优解按踏板优先、综框次优先展开的tieup位串字典序，再按treadling数字数组字典序取最小，0先于1。成功返回{feasible:true,cost,proposal:{tieup,treadling},cloth}；不可实现返回{feasible:false,reason,contradictionRows:[...]},不提供猜测候选。contradictionRows至少含一组使失败可复查的目标纬次，不要求最小核；普通非法输入返回422。

支持1..4综框、1..4踏板、1..12纬次、1..24经线；超出范围明确422，不以超时返回不可实现。同综框经线在同一纬次必须同上同下，故目标同一行对同综框列给相反值必不可实现。treadling锁定与tieup锁定共同参与，不能先独立求每一行再拼成可能不一致的踏盘。POST /api/apply接受整个proposal并校验后替换当前tieup/treadling，不能改threading或尺寸。GET /api/export给完整项目，用相同格式重载。

样例当前成布是两种交替行。target要求第0/2纬经线全在上，第1/3纬保持原行；只需把tieup[0][1]从0改1，最小cost=1，treadling不变。这里只给输入和独立小样例期望，不提供求解算法。起点只读API和页面，其余API明确501。
