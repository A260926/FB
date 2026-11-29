//=====================================================================
//
// tone_map.h - 梯度域 HDR 压缩接口
//
// 先保留渲染管线输出的线性浮点 HDR Frame，再基于对数亮度金字塔计算
// 乘性梯度衰减，并在整张图上求解带零均值约束的最小二乘（泊松）问题，
// 最后恢复压缩后的线性颜色。纯 C++17 标准库实现，不依赖 GPU 与外部
// 求解库。数值约定见 task_support/tone_contract.md。
//
//=====================================================================
#ifndef _TONE_MAP_H_
#define _TONE_MAP_H_

#include <vector>
#include <array>

namespace tone {

// 一帧线性 HDR 图像，rgb 按从上到下的行序排列，每像素三个 double 通道
struct Frame {
	int width = 0;
	int height = 0;
	std::vector<std::array<double, 3>> rgb;
};

// 压缩参数
struct Options {
	double alpha = 0.1;          // 梯度衰减阈值系数，取值 (0, 1]
	double beta = 0.85;          // 梯度衰减指数，取值 (0, 1]
	double key = 0.18;           // 输出中间调亮度，取值 > 0
	double tolerance = 1e-8;     // 相对残差收敛阈值，取值 (0, 1)
	int max_iterations = 2000;   // 共轭梯度最大迭代数，取值 > 0
};

// 压缩结果
struct Result {
	Frame linear;                         // 压缩后的线性图像（已做 C/(1+C)）
	std::vector<double> log_luminance;    // 泊松解 x，满足零均值
	std::vector<double> attenuation;      // 全分辨率乘性梯度衰减 phi
	double relative_residual = 0.0;       // 由返回的 x 重算的相对残差
	int iterations = 0;                   // 实际迭代次数
};

// 执行梯度域压缩；输入非法抛 std::invalid_argument，迭代耗尽抛
// std::runtime_error，且不会修改输入 Frame
Result compress(const Frame& frame, const Options& options);

} // namespace tone

#endif // _TONE_MAP_H_
