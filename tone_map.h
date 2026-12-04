//=====================================================================
//
// tone_map.h - 梯度域 HDR 亮度压缩
//
// Frame 保存线性 HDR 颜色（非负浮点 RGB，未经裁切），compress()
// 根据对数亮度金字塔构造乘性梯度衰减，再在全图上求解带零均值约束的
// 泊松方程，最后按像素恢复颜色并做 C/(1+C) 压缩。
//
//=====================================================================
#ifndef _TONE_MAP_H_
#define _TONE_MAP_H_

#include <array>
#include <vector>

namespace tone {

// 线性 HDR 帧：按从上到下行序排列，width * height == rgb.size()
struct Frame {
	int width = 0;
	int height = 0;
	std::vector<std::array<double, 3> > rgb;
};

// 压缩参数
struct Options {
	double alpha = 0.1;          // 梯度衰减强度
	double beta = 0.85;          // 衰减指数
	double key = 0.18;           // 目标亮度
	double tolerance = 1e-8;     // 相对残差容限
	int max_iterations = 2000;   // 最大迭代次数
};

// 压缩结果
struct Result {
	Frame linear;                        // 压缩后的线性颜色 C/(1+C)
	std::vector<double> log_luminance;   // 求解出的对数亮度 x
	std::vector<double> attenuation;     // 最终乘性衰减（各层乘积）
	double relative_residual = 0;        // ||Lx-b|| / max(||b||,1e-15)
	int iterations = 0;                  // 实际迭代次数
};

// 对 source 做梯度域压缩，返回结果；不修改 source。
// 输入/参数非法抛 std::invalid_argument；
// 迭代次数用尽仍未达到 tolerance 抛 std::runtime_error。
Result compress(const Frame& source, const Options& options = Options());

} // namespace tone

#endif
