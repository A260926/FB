# LDPC公开模型

H是行校验、列变量的二元矩阵，至少1行1列；llr长度等于列数。fixedBits是以十进制列号为键的0/1对象，只允许有效列。alpha/clip/maxIterations/schedule必填，schedule只接受flooding或layered；缺字段、NaN/Infinity、非矩形矩阵返回invalid。H零列允许，该变量保持基础LLR。maxIterations为1..50整数。0*符号时按幅度0处理，不生成NaN。

GF2一致性检查在数值译码前进行；例如两行消元后分别x=0、x=1，即使没有度0行也必须判inconsistent。它只检固定条件与校验可行性，不据此选择一个自由变量解替代软迭代。完整输出syndrome长度等于原始行数，按H与bits逐行异或。

trace从第一完整轮起，不存第0轮。每轮含iteration(从1)、checkMessages、variableMessages、posterior；每条边按row后column排序。layered另有rows数组，每项{row,before,after}，before/after为该行更新前后全部自由变量的未裁剪belief，列顺序对应freeColumns；trace轮项也给freeColumns。原始固定列无消息边、posterior为null。limit保留最后bits、syndrome、posterior和全部执行轨迹；invalid/inconsistent的bits/syndrome/posterior为null，iterations为0，trace为空并给errors。

样例flooding第1轮收敛全0，列2 posterior=9；layered列2=7。clip=4时同列未裁剪S=9、r(1→2)=3，故q(2→1)=clip(9-3)=4，不能算clip(9)-3=1。链式三校验x0=x1、x1=x2、x2=x3，LLR=[10,-1,-1,-1]，flooding各轮硬判依次0011、0001、0000，须到第3轮收敛，不能每轮重置。

输入基线只验证合成矩阵，不实现译码器。固定消费者要求未来实际生产API运行上述差异样例；完整应用仍待开发。
