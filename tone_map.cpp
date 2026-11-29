//=====================================================================
//
// tone_map.cpp - 梯度域 HDR 压缩实现
//
// 流程：
//   1. 由线性 RGB 计算亮度 Y 与对数亮度 h = log(max(Y, 1e-6))；
//   2. 构建非幂二尺寸的对数亮度金字塔（每层宽高各为 ceil(n/2)，
//      新像素取上层有效 2x2 子块平均）；
//   3. 每层用前向差分计算梯度幅度与平均梯度，得到该层的梯度衰减
//      phi_l，按归一化像素中心双线性 clamp 采样回原图尺寸，各层
//      相乘得到全分辨率乘性衰减；
//   4. 用衰减后的目标梯度构造散度 b，在整张图上求解
//      min ||grad(x) - G||^2 且 sum(x)=0 的最小二乘问题（图拉
//      普拉斯方程 Lx = b），采用带零均值投影的共轭梯度法，存储
//      随像素数线性增长，不构造稠密矩阵；
//   5. 由解 x 恢复压缩后的线性颜色。
//
//=====================================================================
#include "tone_map.h"

#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>
#include <array>

namespace tone {

namespace {

constexpr double kLuminanceFloor = 1e-6;
constexpr double kGradientFloor = 1e-12;
constexpr double kNormFloor = 1e-15;

// 金字塔单层
struct PyramidLevel {
	int width;
	int height;
	std::vector<double> h;
};

inline int idx(int x, int y, int width) {
	return y * width + x;
}

// 校验 Options，非法时抛 invalid_argument
void validate_options(const Options& opt) {
	if (!std::isfinite(opt.alpha) || !(opt.alpha > 0.0) || opt.alpha > 1.0)
		throw std::invalid_argument("tone::compress: alpha must be within (0, 1]");
	if (!std::isfinite(opt.beta) || !(opt.beta > 0.0) || opt.beta > 1.0)
		throw std::invalid_argument("tone::compress: beta must be within (0, 1]");
	if (!std::isfinite(opt.key) || !(opt.key > 0.0))
		throw std::invalid_argument("tone::compress: key must be positive");
	if (!std::isfinite(opt.tolerance) || !(opt.tolerance > 0.0) ||
		!(opt.tolerance < 1.0))
		throw std::invalid_argument("tone::compress: tolerance must be within (0, 1)");
	if (opt.max_iterations <= 0)
		throw std::invalid_argument("tone::compress: max_iterations must be positive");
}

// 校验 Frame，非法时抛 invalid_argument
void validate_frame(const Frame& frame) {
	if (frame.width <= 0 || frame.height <= 0)
		throw std::invalid_argument("tone::compress: frame width/height must be positive");
	const size_t count = (size_t)frame.width * (size_t)frame.height;
	if (frame.rgb.size() != count)
		throw std::invalid_argument("tone::compress: frame rgb size does not match dimensions");
	for (const std::array<double, 3>& c : frame.rgb) {
		for (int k = 0; k < 3; ++k) {
			if (!std::isfinite(c[k]) || c[k] < 0.0)
				throw std::invalid_argument("tone::compress: rgb components must be finite and non-negative");
		}
	}
}

// 由上层构造下一层：宽高各为 ceil(n/2)，每个新像素是对应上层
// 有效 2x2 子块的平均，不补零、不复制边界
PyramidLevel reduce_level(const PyramidLevel& src) {
	PyramidLevel dst;
	dst.width = (src.width + 1) / 2;
	dst.height = (src.height + 1) / 2;
	dst.h.assign((size_t)dst.width * dst.height, 0.0);
	for (int dy = 0; dy < dst.height; ++dy) {
		const int sy0 = dy * 2;
		const int sy1 = (sy0 + 1 < src.height) ? sy0 + 1 : sy0;
		for (int dx = 0; dx < dst.width; ++dx) {
			const int sx0 = dx * 2;
			const int sx1 = (sx0 + 1 < src.width) ? sx0 + 1 : sx0;
			const double sum =
				src.h[idx(sx0, sy0, src.width)] +
				src.h[idx(sx1, sy0, src.width)] +
				src.h[idx(sx0, sy1, src.width)] +
				src.h[idx(sx1, sy1, src.width)];
			dst.h[idx(dx, dy, dst.width)] = sum * 0.25;
		}
	}
	return dst;
}

// 计算一层的梯度衰减 phi_l：
//   前向差分 dx=(h[x+1]-h[x])/2^l，缺邻居取 0，dy 同理；
//   g=sqrt(dx^2+dy^2)，m 为本层所有 g 的平均；
//   m=0 或 g=0 时 phi=1，否则
//   phi=min(1, (max(g,1e-12)/(alpha*m))^(beta-1))。
std::vector<double> level_phi(const PyramidLevel& level, int level_index,
                              double alpha, double beta) {
	const int w = level.width;
	const int h = level.height;
	const size_t n = (size_t)w * h;
	std::vector<double> phi(n, 1.0);
	const double scale = std::ldexp(1.0, level_index);
	double mean_g = 0.0;
	for (int y = 0; y < h; ++y) {
		for (int x = 0; x < w; ++x) {
			const double dx = (x + 1 < w)
				? (level.h[idx(x + 1, y, w)] - level.h[idx(x, y, w)]) / scale
				: 0.0;
			const double dy = (y + 1 < h)
				? (level.h[idx(x, y + 1, w)] - level.h[idx(x, y, w)]) / scale
				: 0.0;
			mean_g += std::sqrt(dx * dx + dy * dy);
		}
	}
	mean_g /= (double)n;
	if (mean_g == 0.0)
		return phi;  // 本层无梯度，phi 全为 1
	const double exponent = beta - 1.0;
	for (size_t i = 0; i < n; ++i) {
		const double hc = level.h[i];
		int x = (int)(i % (size_t)w);
		int y = (int)(i / (size_t)w);
		const double dx = (x + 1 < w)
			? (level.h[idx(x + 1, y, w)] - hc) / scale
			: 0.0;
		const double dy = (y + 1 < h)
			? (level.h[idx(x, y + 1, w)] - hc) / scale
			: 0.0;
		const double g = std::sqrt(dx * dx + dy * dy);
		if (g == 0.0) {
			phi[i] = 1.0;
		} else {
			const double ratio = std::max(g, kGradientFloor) / (alpha * mean_g);
			phi[i] = std::min(1.0, std::pow(ratio, exponent));
		}
	}
	return phi;
}

// 按归一化像素中心把单层 phi 双线性 clamp 采样到原图尺寸。
// 原图中心 (x+.5)/W 对应层纹理坐标 u=(x+.5)*Wl/W-.5，再夹到
// [0, Wl-1] 后在相邻像素中心之间插值；v 同理。
std::vector<double> upsample(const std::vector<double>& src, int sw, int sh,
                             int dw, int dh) {
	std::vector<double> out((size_t)dw * dh, 1.0);
	for (int y = 0; y < dh; ++y) {
		double v = ((double)y + 0.5) * (double)sh / (double)dh - 0.5;
		if (v < 0.0) v = 0.0;
		if (v > (double)sh - 1.0) v = (double)sh - 1.0;
		int y0 = (int)std::floor(v);
		int y1 = y0 + 1;
		if (y1 >= sh) y1 = sh - 1;
		double fy = v - (double)y0;
		for (int x = 0; x < dw; ++x) {
			double u = ((double)x + 0.5) * (double)sw / (double)dw - 0.5;
			if (u < 0.0) u = 0.0;
			if (u > (double)sw - 1.0) u = (double)sw - 1.0;
			int x0 = (int)std::floor(u);
			int x1 = x0 + 1;
			if (x1 >= sw) x1 = sw - 1;
			double fx = u - (double)x0;
			const double c00 = src[idx(x0, y0, sw)];
			const double c10 = src[idx(x1, y0, sw)];
			const double c01 = src[idx(x0, y1, sw)];
			const double c11 = src[idx(x1, y1, sw)];
			const double top = c00 * (1.0 - fx) + c10 * fx;
			const double bot = c01 * (1.0 - fx) + c11 * fx;
			out[idx(x, y, dw)] = top * (1.0 - fy) + bot * fy;
		}
	}
	return out;
}

// 图拉普拉斯乘向量：(Lx)_p = sum_neighbors(x_p - x_q)，
// 图外不造边、不环绕、无屏蔽项
std::vector<double> laplacian_apply(const std::vector<double>& x, int w, int h) {
	const size_t n = (size_t)w * h;
	std::vector<double> out(n, 0.0);
	for (int cy = 0; cy < h; ++cy) {
		for (int cx = 0; cx < w; ++cx) {
			const size_t p = (size_t)idx(cx, cy, w);
			double acc = 0.0;
			if (cx > 0)     acc += x[p] - x[p - 1];
			if (cx + 1 < w) acc += x[p] - x[p + 1];
			if (cy > 0)     acc += x[p] - x[p - (size_t)w];
			if (cy + 1 < h) acc += x[p] - x[p + (size_t)w];
			out[p] = acc;
		}
	}
	return out;
}

// 减去全图均值，把向量投影到零均值子空间（零均值约束）
void project_zero_mean(std::vector<double>& v) {
	double sum = 0.0;
	for (double c : v) sum += c;
	const double mean = sum / (double)v.size();
	for (double& c : v) c -= mean;
}

} // namespace

Result compress(const Frame& frame, const Options& options) {
	validate_options(options);
	validate_frame(frame);

	const int W = frame.width;
	const int H = frame.height;
	const size_t N = (size_t)W * H;

	// 1. 亮度与对数亮度
	std::vector<double> h(N, 0.0);
	for (size_t i = 0; i < N; ++i) {
		const std::array<double, 3>& c = frame.rgb[i];
		const double Y = 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
		h[i] = std::log(std::max(Y, kLuminanceFloor));
	}

	// 2. 对数亮度金字塔，第 0 层即 h，降至 1x1 结束
	std::vector<PyramidLevel> pyramid;
	pyramid.push_back(PyramidLevel{W, H, h});
	while (pyramid.back().width != 1 || pyramid.back().height != 1) {
		pyramid.push_back(reduce_level(pyramid.back()));
	}

	// 3. 每层 phi 上采样回原尺寸后连乘，得到全分辨率衰减
	std::vector<double> attenuation(N, 1.0);
	for (size_t l = 0; l < pyramid.size(); ++l) {
		const PyramidLevel& level = pyramid[l];
		std::vector<double> phi =
			level_phi(level, (int)l, options.alpha, options.beta);
		if (level.width == W && level.height == H) {
			for (size_t i = 0; i < N; ++i) attenuation[i] *= phi[i];
		} else {
			std::vector<double> up =
				upsample(phi, level.width, level.height, W, H);
			for (size_t i = 0; i < N; ++i) attenuation[i] *= up[i];
		}
	}

	// 4. 目标梯度 Gpq=(hq-hp)*(phi_p+phi_q)/2，只在真实内边上构造；
	//    b 为目标散度：边 p->q 对 b_p 贡献 -G，对 b_q 贡献 +G
	std::vector<double> b(N, 0.0);
	for (int y = 0; y < H; ++y) {
		for (int x = 0; x < W; ++x) {
			const size_t p = (size_t)idx(x, y, W);
			if (x + 1 < W) {
				const size_t q = p + 1;
				const double g = (h[q] - h[p]) *
					0.5 * (attenuation[p] + attenuation[q]);
				b[p] -= g;
				b[q] += g;
			}
			if (y + 1 < H) {
				const size_t q = p + (size_t)W;
				const double g = (h[q] - h[p]) *
					0.5 * (attenuation[p] + attenuation[q]);
				b[p] -= g;
				b[q] += g;
			}
		}
	}

	Result result;
	result.linear.width = W;
	result.linear.height = H;
	result.linear.rgb.resize(N);
	result.log_luminance.assign(N, 0.0);
	result.attenuation = attenuation;

	double bnorm = 0.0;
	for (double c : b) bnorm += c * c;
	bnorm = std::sqrt(bnorm);

	// 无边（1x1）或零散度：x=0、残差 0、迭代 0
	if (N <= 1 || bnorm == 0.0) {
		result.relative_residual = 0.0;
		result.iterations = 0;
	} else {
		// 5. 零均值约束下的共轭梯度法求解 Lx = b（L 半正定，零均值
		//    子空间上正定）。只保存若干全图像素数组，存储 O(W*H)。
		std::vector<double> x(N, 0.0);
		std::vector<double> r = b;              // x=0 时 r = b - Lx
		std::vector<double> p = r;
		std::vector<double> ap(N, 0.0);         // 复用缓冲，避免每轮分配
		const double target = options.tolerance * std::max(bnorm, kNormFloor);
		double rs_old = 0.0;
		for (double c : r) rs_old += c * c;
		bool converged = false;
		int used = 0;
		for (int it = 1; it <= options.max_iterations; ++it) {
			used = it;
			ap = laplacian_apply(p, W, H);
			project_zero_mean(ap);
			double pap = 0.0;
			for (size_t i = 0; i < N; ++i) pap += p[i] * ap[i];
			if (!(pap > 0.0))
				throw std::runtime_error("tone::compress: solver breakdown");
			const double step = rs_old / pap;
			for (size_t i = 0; i < N; ++i) {
				x[i] += step * p[i];
				r[i] -= step * ap[i];
			}
			project_zero_mean(x);
			project_zero_mean(r);
			double rs_new = 0.0;
			for (double c : r) rs_new += c * c;
			if (std::sqrt(rs_new) <= target) {
				converged = true;
				break;
			}
			const double beta_cg = rs_new / rs_old;
			for (size_t i = 0; i < N; ++i)
				p[i] = r[i] + beta_cg * p[i];
			rs_old = rs_new;
		}
		if (!converged) {
			// 迭代耗尽不能返回成功，也不修改输入或此前结果
			throw std::runtime_error(
				"tone::compress: failed to reach tolerance within max_iterations");
		}
		result.iterations = used;
		result.log_luminance = x;

		// 残差必须根据实际返回的 x 重算
		std::vector<double> actual = laplacian_apply(x, W, H);
		double rnorm = 0.0;
		for (size_t i = 0; i < N; ++i) {
			const double e = actual[i] - b[i];
			rnorm += e * e;
		}
		result.relative_residual =
			std::sqrt(rnorm) / std::max(bnorm, kNormFloor);
		if (!(result.relative_residual <= options.tolerance))
			throw std::runtime_error(
				"tone::compress: recomputed residual exceeds tolerance");
	}

	// 6. 颜色恢复：Yd=key*exp(x)，原 Y>0 按 Yd/Y 缩放 RGB 后做
	//    C/(1+C)；原 Y=0 取 0。不做 gamma 与字节量化。
	for (size_t i = 0; i < N; ++i) {
		const std::array<double, 3>& src = frame.rgb[i];
		const double Y = 0.2126 * src[0] + 0.7152 * src[1] + 0.0722 * src[2];
		std::array<double, 3> out{{0.0, 0.0, 0.0}};
		if (Y > 0.0) {
			const double yd = options.key * std::exp(result.log_luminance[i]);
			const double scale = yd / Y;
			for (int k = 0; k < 3; ++k) {
				const double c = src[k] * scale;
				out[k] = c / (1.0 + c);
			}
		}
		result.linear.rgb[i] = out;
	}

	return result;
}

} // namespace tone
