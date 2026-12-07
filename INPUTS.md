# 合成轮作的公开输入

这是自定义有限规划模型，表内数字没有农学或生产含义，不把输出用作现实农业建议。

plot.nitrogen是本计划第一季开始状态。previousFamilies是更早各季家族序列，按从早到晚；null照常占一季但不属于任何家族。familyRest[f]=r表示本季前r季不得出现f。裁剪历史只保留本模型最大r季，不允许把历史重新起零。

先检minNitrogen，再按min(cap,before+delta)算after，若before+delta<0拒绝。crop.water/yield均直接取表，无面积、单价、天气或其他隐含系数。waterBudget长度等于seasons，是每季全部地块合用的上限。

fixed是独立约束，plotId+season重复且不同cropId属于invalid。可行固定项组合仍可能因水或后续状态导致infeasible。plan按季再按地块id排序；主目标总yield最大，再总water最小，最后cropId序列最小。最多2地块×3季×4作物，完整候选<=4096，可以做精确搜索，不需要无界优化器。

公开见证：A/B起始氮均2，各季水最多2；可依次[A cereal/B fallow]、[A fallow/B cereal]、[A legume/B legume]，产出5+5+4=14、用水2+2+2=6。此见证用于检查公开目标，不提供求解器代码或完整应用。
