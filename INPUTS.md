# 主导资源公平的公开契约

capacities以资源名给正容量。tenants含id、demand、weight、minUnits、maxUnits；每个demand必须恰好有全部资源键。输入均有限，0<=minUnits<=maxUnits。需求允许某资源为0，但不能全0。

一个租户只有一个x_i，used_r=sum_i x_i*d_ir。主导系数a_i=max_r(d_ir/C_r)>0，normalizedShare=a_i*x_i/weight_i；不是把每资源份额相加，也不是先减保底。目标是所有normalizedShare排序后的字典序最大，即带上下界的加权max-min。输入与输出都不修改传入对象。

保底资源总消耗超过任一容量即infeasible，不输出“尽量满足”的部分分配。非法类型/缺资源/无界数返回invalid。解释针对最终配额：达到maxUnits或某使用资源饱和；不使用该资源的租户不因此被冻结。多租户相同瓶颈不靠id抢占。

当前输入不含步骤、观察、分支或完成凭证。公开算例只给固定消费者对照，不提供分配器实现。
