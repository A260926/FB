# 离散概率网络的公开契约

输入完全原创，Rain/Sprinkler/Wet是教学标签，无真实健康或维修数据。

variables依数组顺序定义值域；每变量parents显式有序。CPT的父状态笛卡尔积以最后父变量变化最快，cpt每一行按当前values顺序给概率。无父变量有且只有一行。query保留调用者顺序，联合输出以最后query变量变化最快。

evidence.hard把变量固定到一个字符串值。soft按变量值域顺序给似然权重，可不归一但必须非负有限；硬软同存时只保留硬值并乘该值权重。evidenceMass是原分布乘似然后的总质量，不是把soft先归一后的概率。

eliminationOrder恰列出非query变量各一次，硬观测变量若不在query里仍在列表。每个实际中间因子有id、scope及values；trace记录multiply/sum操作和输入输出id。新因子输出scope对应表项数在分配前同maxFactorEntries比较，超界status=budget，不发布joint/marginals/evidenceMass。

成功joint/marginals是归一结果；零质量inconsistent的evidenceMass=0，joint/marginals=null。输入非法invalid也不发布数值结论。不得把预算不足当不一致或用均匀分布替代。概率比较误差绝对1e-10。

公开小例：Rain先验.2、Sprinkler先验.3且独立，Wet是两者OR。Wet=true质量.44，联合[00,01,10,11]=[0,6/11,7/22,3/22]，P(Rain=true)=5/11；对Wet仅给false=.1,true=.9软似然时质量.452，P(Rain=true)=45/113。这里只给固定边界消费者，不提供任意网络求解实现。
