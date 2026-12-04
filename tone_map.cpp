#include "tone_map.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <vector>

namespace tone {
namespace {

inline bool is_finite(double v) { return std::isfinite(v); }

// BT.709 亮度
inline double luminance(const std::array<double, 3>& c) {
	return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
}

struct Level {
	int w = 0;
	int h = 0;
	std::vector<double> v;
};

// 构造对数亮度金字塔：第 0 层就是 h，每层宽高 ceil(n/2)，
// 新像素为上层对应有效 2x2 子块的平均（不补零、不复制边界）。
std::vector<Level> build_pyramid(const std::vector<double>& h0, int W, int H) {
	std::vector<Level> levels;
	Level first;
	first.w = W;
	first.h = H;
	first.v = h0;
	levels.push_back(std::move(first));

	while (levels.back().w != 1 || levels.back().h != 1) {
		const Level& cur = levels.back();
		Level next;
		next.w = (cur.w + 1) / 2;
		next.h = (cur.h + 1) / 2;
		next.v.assign(static_cast<size_t>(next.w) * next.h, 0.0);

		for (int j = 0; j < next.h; ++j) {
			for (int i = 0; i < next.w; ++i) {
				double sum = 0.0;
				int count = 0;
				for (int dy = 0; dy < 2; ++dy) {
					int y = 2 * j + dy;
					if (y >= cur.h) continue;
					for (int dx = 0; dx < 2; ++dx) {
						int x = 2 * i + dx;
						if (x >= cur.w) continue;
						sum += cur.v[static_cast<size_t>(y) * cur.w + x];
						++count;
					}
				}
				next.v[static_cast<size_t>(j) * next.w + i] =
					count > 0 ? sum / count : 0.0;
			}
		}
		levels.push_back(std::move(next));
	}
	return levels;
}

// 把某一层按归一化像素中心双线性 clamp 采样回原图尺寸：
// u = (x + .5) * Wl / W - .5，夹到 [0, Wl-1] 后对相邻中心插值。
std::vector<double> upsample(const Level& level, int W, int H) {
	std::vector<double> out(static_cast<size_t>(W) * H, 0.0);
	int lw = level.w;
	int lh = level.h;

	for (int y = 0; y < H; ++y) {
		double v = (static_cast<double>(y) + 0.5) * lh / H - 0.5;
		double cy = v < 0.0 ? 0.0 : (v > lh - 1 ? lh - 1 : v);
		int y0 = static_cast<int>(std::floor(cy));
		if (y0 < 0) y0 = 0;
		if (y0 > lh - 1) y0 = lh - 1;
		int y1 = y0 + 1 < lh ? y0 + 1 : lh - 1;
		double fy = cy - y0;

		for (int x = 0; x < W; ++x) {
			double u = (static_cast<double>(x) + 0.5) * lw / W - 0.5;
			double cx = u < 0.0 ? 0.0 : (u > lw - 1 ? lw - 1 : u);
			int x0 = static_cast<int>(std::floor(cx));
			if (x0 < 0) x0 = 0;
			if (x0 > lw - 1) x0 = lw - 1;
			int x1 = x0 + 1 < lw ? x0 + 1 : lw - 1;
			double fx = cx - x0;

			double c00 = level.v[static_cast<size_t>(y0) * lw + x0];
			double c01 = level.v[static_cast<size_t>(y0) * lw + x1];
			double c10 = level.v[static_cast<size_t>(y1) * lw + x0];
			double c11 = level.v[static_cast<size_t>(y1) * lw + x1];

			double top = c00 * (1.0 - fx) + c01 * fx;
			double bottom = c10 * (1.0 - fx) + c11 * fx;
			out[static_cast<size_t>(y) * W + x] =
				top * (1.0 - fy) + bottom * fy;
		}
	}
	return out;
}

// 从对数亮度金字塔得到最终的乘性梯度衰减（各层上采样值的乘积）。
std::vector<double> build_attenuation(const std::vector<Level>& levels,
		int W, int H, double alpha, double beta) {
	std::vector<double> att(static_cast<size_t>(W) * H, 1.0);

	for (size_t l = 0; l < levels.size(); ++l) {
		const Level& level = levels[l];
		size_t n = static_cast<size_t>(level.w) * level.h;
		std::vector<double> g(n, 0.0);
		double scale = std::ldexp(1.0, static_cast<int>(l));
		double sum = 0.0;

		for (int y = 0; y < level.h; ++y) {
			for (int x = 0; x < level.w; ++x) {
				size_t p = static_cast<size_t>(y) * level.w + x;
				double dx = 0.0;
				double dy = 0.0;
				if (x + 1 < level.w)
					dx = (level.v[p + 1] - level.v[p]) / scale;
				if (y + 1 < level.h)
					dy = (level.v[p + level.w] - level.v[p]) / scale;
				double gg = std::sqrt(dx * dx + dy * dy);
				g[p] = gg;
				sum += gg;
			}
		}

		double mean = n > 0 ? sum / static_cast<double>(n) : 0.0;
		std::vector<double> phi(n, 1.0);
		if (mean > 0.0) {
			for (size_t p = 0; p < n; ++p) {
				double gg = g[p];
				if (gg > 0.0) {
					double ratio = std::max(gg, 1e-12) / (alpha * mean);
					double value = std::pow(ratio, beta - 1.0);
					phi[p] = std::min(1.0, value);
				}
			}
		}

		Level phi_level;
		phi_level.w = level.w;
		phi_level.h = level.h;
		phi_level.v = std::move(phi);
		std::vector<double> up = upsample(phi_level, W, H);
		for (size_t p = 0; p < att.size(); ++p) att[p] *= up[p];
	}

	return att;
}

// 稠密约束系统的稀疏表示：A = L + (1/N) * ones，L 为图拉普拉斯。
// 这样 A 正定，且解严格满足 sum(x) = 0 与 Lx = b。
struct PoissonSystem {
	int W = 0;
	int H = 0;
	std::vector<double> b;      // 目标散度
	std::vector<double> diag;   // 拉普拉斯对角（邻接边数）

	inline size_t index(int x, int y) const {
		return static_cast<size_t>(y) * W + x;
	}

	// 纯图拉普拉斯 L 作用于 in，写入 out。
	void apply_laplacian(const std::vector<double>& in,
			std::vector<double>& out) const {
		for (int y = 0; y < H; ++y) {
			for (int x = 0; x < W; ++x) {
				size_t p = index(x, y);
				double value = diag[p] * in[p];
				if (x > 0) value -= in[p - 1];
				if (x + 1 < W) value -= in[p + 1];
				if (y > 0) value -= in[p - W];
				if (y + 1 < H) value -= in[p + W];
				out[p] = value;
			}
		}
	}

	// A = L + (1/N) ones 作用于 in，写入 out。
	void apply_a(const std::vector<double>& in,
			std::vector<double>& out) const {
		double sum = 0.0;
		for (size_t i = 0; i < in.size(); ++i) sum += in[i];
		double mean = sum / static_cast<double>(in.size());
		apply_laplacian(in, out);
		for (size_t i = 0; i < out.size(); ++i) out[i] += mean;
	}
};

} // namespace

Result compress(const Frame& source, const Options& options) {
	// 参数校验
	if (!(options.alpha > 0.0 && options.alpha <= 1.0) ||
		!(options.beta > 0.0 && options.beta <= 1.0) ||
		!(options.key > 0.0) ||
		!(options.tolerance > 0.0 && options.tolerance < 1.0) ||
		options.max_iterations <= 0 ||
		!is_finite(options.alpha) || !is_finite(options.beta) ||
		!is_finite(options.key) || !is_finite(options.tolerance)) {
		throw std::invalid_argument("tone::compress: invalid options");
	}

	if (source.width <= 0 || source.height <= 0) {
		throw std::invalid_argument("tone::compress: invalid frame size");
	}
	size_t pixel_count = static_cast<size_t>(source.width) * source.height;
	if (pixel_count != source.rgb.size()) {
		throw std::invalid_argument("tone::compress: rgb size mismatch");
	}
	for (size_t i = 0; i < source.rgb.size(); ++i) {
		for (int c = 0; c < 3; ++c) {
			double value = source.rgb[i][c];
			if (!is_finite(value) || value < 0.0) {
				throw std::invalid_argument(
					"tone::compress: rgb must be finite and non-negative");
			}
		}
	}

	int W = source.width;
	int H = source.height;

	// 对数亮度 h = log(max(Y, 1e-6))
	std::vector<double> h(pixel_count, 0.0);
	for (size_t p = 0; p < pixel_count; ++p) {
		double Y = luminance(source.rgb[p]);
		h[p] = std::log(std::max(Y, 1e-6));
	}

	// 金字塔与乘性衰减
	std::vector<Level> levels = build_pyramid(h, W, H);
	std::vector<double> attenuation =
		build_attenuation(levels, W, H, options.alpha, options.beta);

	// 目标梯度与散度
	PoissonSystem sys;
	sys.W = W;
	sys.H = H;
	sys.b.assign(pixel_count, 0.0);
	sys.diag.assign(pixel_count, 0.0);

	bool zero_b = true;
	for (int y = 0; y < H; ++y) {
		for (int x = 0; x < W; ++x) {
			size_t p = sys.index(x, y);
			if (x + 1 < W) {
				size_t q = p + 1;
				double G = (h[q] - h[p]) * 0.5 *
					(attenuation[p] + attenuation[q]);
				sys.b[p] -= G;
				sys.b[q] += G;
				sys.diag[p] += 1.0;
				sys.diag[q] += 1.0;
			}
			if (y + 1 < H) {
				size_t q = p + W;
				double G = (h[q] - h[p]) * 0.5 *
					(attenuation[p] + attenuation[q]);
				sys.b[p] -= G;
				sys.b[q] += G;
				sys.diag[p] += 1.0;
				sys.diag[q] += 1.0;
			}
		}
	}
	for (size_t i = 0; i < pixel_count; ++i) {
		if (sys.b[i] != 0.0) {
			zero_b = false;
			break;
		}
	}

	Result result;
	result.log_luminance.assign(pixel_count, 0.0);
	result.attenuation = attenuation;
	result.relative_residual = 0.0;
	result.iterations = 0;

	if (!zero_b) {
		// 预处理共轭梯度求解 A x = b，A = L + ones/N。A 正定，秩一更新
		// 以向量形式实现，存储仍为 O(W*H)。对角预条件子为
		// M_ii = L_ii + 1/N（忽略正的非对角项，仍为可用的 SPD 近似）。
		std::vector<double> x(pixel_count, 0.0);
		std::vector<double> r = sys.b;
		std::vector<double> z(pixel_count, 0.0);
		std::vector<double> pvec(pixel_count, 0.0);
		std::vector<double> q(pixel_count, 0.0);

		double shift = 1.0 / static_cast<double>(pixel_count);
		std::vector<double> inv_diag(pixel_count, 0.0);
		for (size_t i = 0; i < pixel_count; ++i)
			inv_diag[i] = 1.0 / (sys.diag[i] + shift);

		// z = M^-1 r
		for (size_t i = 0; i < pixel_count; ++i) z[i] = inv_diag[i] * r[i];
		pvec = z;

		double rnorm2 = 0.0;
		for (size_t i = 0; i < pixel_count; ++i) rnorm2 += r[i] * r[i];
		double bnorm = std::sqrt(rnorm2);
		double stop = 0.5 * options.tolerance * bnorm;

		double rz = 0.0;
		for (size_t i = 0; i < pixel_count; ++i) rz += r[i] * z[i];

		int iterations = 0;
		while (iterations < options.max_iterations) {
			if (std::sqrt(rnorm2) <= stop) break;

			sys.apply_a(pvec, q);
			double pq = 0.0;
			for (size_t i = 0; i < pixel_count; ++i) pq += pvec[i] * q[i];
			if (!(pq > 0.0)) break;

			double alpha = rz / pq;
			for (size_t i = 0; i < pixel_count; ++i) {
				x[i] += alpha * pvec[i];
				r[i] -= alpha * q[i];
			}
			++iterations;

			rnorm2 = 0.0;
			for (size_t i = 0; i < pixel_count; ++i) rnorm2 += r[i] * r[i];
			if (std::sqrt(rnorm2) <= stop) break;

			for (size_t i = 0; i < pixel_count; ++i) z[i] = inv_diag[i] * r[i];
			double rz_new = 0.0;
			for (size_t i = 0; i < pixel_count; ++i) rz_new += r[i] * z[i];
			double beta = rz_new / rz;
			rz = rz_new;
			for (size_t i = 0; i < pixel_count; ++i)
				pvec[i] = z[i] + beta * pvec[i];
		}

		// 精确零均值：L 的零空间是常数向量，减去均值不改变 Lx。
		double mean = 0.0;
		for (size_t i = 0; i < pixel_count; ++i) mean += x[i];
		mean /= static_cast<double>(pixel_count);
		for (size_t i = 0; i < pixel_count; ++i) x[i] -= mean;

		// 从实际解重算残差 ||Lx - b|| / max(||b||, 1e-15)
		std::vector<double> Lx(pixel_count, 0.0);
		sys.apply_laplacian(x, Lx);
		double res = 0.0;
		for (size_t i = 0; i < pixel_count; ++i) {
			double d = Lx[i] - sys.b[i];
			res += d * d;
		}
		res = std::sqrt(res);
		double denominator = std::max(bnorm, 1e-15);
		double relative = res / denominator;

		if (relative > options.tolerance) {
			throw std::runtime_error(
				"tone::compress: did not converge within max_iterations");
		}

		result.log_luminance = std::move(x);
		result.relative_residual = relative;
		result.iterations = iterations;
	}

	// 颜色恢复：C = 原RGB * (key * exp(x) / Y)，再 C/(1+C)。
	result.linear.width = W;
	result.linear.height = H;
	result.linear.rgb.resize(pixel_count);

	for (size_t p = 0; p < pixel_count; ++p) {
		double Y = luminance(source.rgb[p]);
		double factor = 0.0;
		if (Y > 0.0) factor = options.key * std::exp(result.log_luminance[p]) / Y;
		std::array<double, 3> color;
		for (int c = 0; c < 3; ++c) {
			double C = Y > 0.0 ? source.rgb[p][c] * factor : 0.0;
			// 非负输入下 C >= 0；防御性处理舍入误差。
			if (C < 0.0) C = 0.0;
			color[c] = C / (1.0 + C);
		}
		result.linear.rgb[p] = color;
	}

	return result;
}

} // namespace tone
