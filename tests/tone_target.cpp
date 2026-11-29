//=====================================================================
//
// tone_target.cpp - 梯度域 HDR 压缩与 RenderHelp HDR 捕获的任务测试
//
// 分三组注册：
//   capture - 用真实 DrawPrimitive 验证 HDR 捕获（高动态颜色、不同 w、
//             alpha 丢弃不占深度、独立快照、状态错误、普通绘制不变）；
//   pyramid - 小尺寸奇数图上独立计算对数亮度金字塔与乘性衰减；
//   poisson - 用稠密约束系统独立核对全图最小二乘解及各种边界情况。
//
// 本文件不定义 main，main 由 task_support/driver.c 提供。
//
//=====================================================================
#include "RenderHelp.h"
#include "tone_map.h"

#include <cmath>
#include <cstddef>
#include <vector>
#include <array>
#include <random>
#include <limits>
#include <stdexcept>
#include <string>

#include "task_support/check.h"

namespace {

constexpr double ABS_EPS = 1e-7;
constexpr double REL_EPS = 1e-6;

bool approx(double a, double b) {
	return std::abs(a - b) <= ABS_EPS + REL_EPS * std::abs(b);
}

bool approx3(const std::array<double, 3>& a, const std::array<double, 3>& b) {
	for (int k = 0; k < 3; ++k)
		if (!approx(a[k], b[k])) return false;
	return true;
}

double lum(const std::array<double, 3>& c) {
	return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
}

// 暴露普通 Bitmap / 深度缓存，确认 HDR 绘制不会改动它们
struct Inspect : RenderHelp {
	using RenderHelp::RenderHelp;
	unsigned pixel(int x, int y) const { return _frame_buffer->GetPixel(x, y); }
	float depth(int x, int y) const { return _depth_buffer[y][x]; }
};

//---------------------------------------------------------------------
// 独立参考实现：对数亮度金字塔 + 乘性衰减
//---------------------------------------------------------------------

struct RefLevel { int rw, rh; std::vector<double> h; };

std::vector<double> reference_attenuation(const tone::Frame& frame,
                                          double alpha, double beta) {
	const int W = frame.width, H = frame.height;
	const size_t N = (size_t)W * H;
	std::vector<RefLevel> pyr;
	pyr.push_back(RefLevel{W, H, std::vector<double>(N)});
	for (size_t i = 0; i < N; ++i)
		pyr[0].h[i] = std::log(std::max(lum(frame.rgb[i]), 1e-6));
	while (pyr.back().rw != 1 || pyr.back().rh != 1) {
		const RefLevel& s = pyr.back();
		RefLevel d;
		d.rw = (s.rw + 1) / 2;
		d.rh = (s.rh + 1) / 2;
		d.h.assign((size_t)d.rw * d.rh, 0.0);
		for (int dy = 0; dy < d.rh; ++dy) {
			int sy0 = dy * 2, sy1 = (sy0 + 1 < s.rh) ? sy0 + 1 : sy0;
			for (int dx = 0; dx < d.rw; ++dx) {
				int sx0 = dx * 2, sx1 = (sx0 + 1 < s.rw) ? sx0 + 1 : sx0;
				d.h[dy * d.rw + dx] =
					(s.h[sy0 * s.rw + sx0] + s.h[sy0 * s.rw + sx1] +
					 s.h[sy1 * s.rw + sx0] + s.h[sy1 * s.rw + sx1]) * 0.25;
			}
		}
		pyr.push_back(std::move(d));
	}
	std::vector<double> att(N, 1.0);
	for (size_t l = 0; l < pyr.size(); ++l) {
		const RefLevel& lv = pyr[l];
		const size_t n = (size_t)lv.rw * lv.rh;
		std::vector<double> gv(n), phi(n, 1.0);
		double scale = (double)(1u << l);
		double mean = 0.0;
		for (int y = 0; y < lv.rh; ++y) {
			for (int x = 0; x < lv.rw; ++x) {
				double dx = (x + 1 < lv.rw)
					? (lv.h[y * lv.rw + x + 1] - lv.h[y * lv.rw + x]) / scale : 0.0;
				double dy = (y + 1 < lv.rh)
					? (lv.h[(y + 1) * lv.rw + x] - lv.h[y * lv.rw + x]) / scale : 0.0;
				gv[y * lv.rw + x] = std::sqrt(dx * dx + dy * dy);
				mean += gv[y * lv.rw + x];
			}
		}
		mean /= (double)n;
		if (mean != 0.0) {
			for (size_t i = 0; i < n; ++i) {
				if (gv[i] == 0.0) phi[i] = 1.0;
				else phi[i] = std::min(1.0,
					std::pow(std::max(gv[i], 1e-12) / (alpha * mean), beta - 1.0));
			}
		}
		// 归一化像素中心双线性 clamp 上采样
		for (int y = 0; y < H; ++y) {
			double v = ((double)y + 0.5) * (double)lv.rh / (double)H - 0.5;
			v = std::min(std::max(v, 0.0), (double)lv.rh - 1.0);
			int y0 = (int)std::floor(v), y1 = std::min(y0 + 1, lv.rh - 1);
			double fy = v - y0;
			for (int x = 0; x < W; ++x) {
				double u = ((double)x + 0.5) * (double)lv.rw / (double)W - 0.5;
				u = std::min(std::max(u, 0.0), (double)lv.rw - 1.0);
				int x0 = (int)std::floor(u), x1 = std::min(x0 + 1, lv.rw - 1);
				double fx = u - x0;
				double top = phi[y0 * lv.rw + x0] * (1.0 - fx) +
				             phi[y0 * lv.rw + x1] * fx;
				double bot = phi[y1 * lv.rw + x0] * (1.0 - fx) +
				             phi[y1 * lv.rw + x1] * fx;
				att[y * W + x] *= top * (1.0 - fy) + bot * fy;
			}
		}
	}
	return att;
}

// 独立参考：对数亮度
std::vector<double> reference_h(const tone::Frame& frame) {
	std::vector<double> out(frame.rgb.size());
	for (size_t i = 0; i < out.size(); ++i)
		out[i] = std::log(std::max(lum(frame.rgb[i]), 1e-6));
	return out;
}

//---------------------------------------------------------------------
// 独立参考：稠密最小二乘。L + (1/n) 11^T 正定，零均值 b 下其解即
// 满足 sum(x)=0 的唯一最小二乘解
//---------------------------------------------------------------------

std::vector<double> dense_solve(const tone::Frame& frame,
                                const std::vector<double>& att) {
	const int W = frame.width, H = frame.height;
	const int n = W * H;
	std::vector<double> h = reference_h(frame);
	std::vector<double> A((size_t)n * n, 0.0), b(n, 0.0);
	auto at = [&](int r, int c) -> double& { return A[(size_t)r * n + c]; };
	for (int y = 0; y < H; ++y) {
		for (int x = 0; x < W; ++x) {
			int p = y * W + x;
			if (x + 1 < W) {
				int q = p + 1;
				double g = (h[q] - h[p]) * 0.5 * (att[p] + att[q]);
				at(p, p) += 1.0; at(q, q) += 1.0;
				at(p, q) -= 1.0; at(q, p) -= 1.0;
				b[p] -= g; b[q] += g;
			}
			if (y + 1 < H) {
				int q = p + W;
				double g = (h[q] - h[p]) * 0.5 * (att[p] + att[q]);
				at(p, p) += 1.0; at(q, q) += 1.0;
				at(p, q) -= 1.0; at(q, p) -= 1.0;
				b[p] -= g; b[q] += g;
			}
		}
	}
	for (int i = 0; i < n; ++i)
		for (int j = 0; j < n; ++j)
			at(i, j) += 1.0 / (double)n;
	// 高斯消元（带部分选主元），增广矩阵
	std::vector<std::vector<double>> aug(n, std::vector<double>(n + 1));
	for (int i = 0; i < n; ++i) {
		for (int j = 0; j < n; ++j) aug[i][j] = at(i, j);
		aug[i][n] = b[i];
	}
	for (int col = 0; col < n; ++col) {
		int piv = col;
		for (int r = col + 1; r < n; ++r)
			if (std::abs(aug[r][col]) > std::abs(aug[piv][col])) piv = r;
		std::swap(aug[piv], aug[col]);
		double d = aug[col][col];
		for (int k = 0; k <= n; ++k) aug[col][k] /= d;
		for (int r = 0; r < n; ++r) {
			if (r == col) continue;
			double f = aug[r][col];
			for (int k = 0; k <= n; ++k) aug[r][k] -= f * aug[col][k];
		}
	}
	std::vector<double> x(n);
	for (int i = 0; i < n; ++i) x[i] = aug[i][n];
	return x;
}

// 由返回的 x 独立重算相对残差
double reference_residual(const tone::Frame& frame,
                          const std::vector<double>& att,
                          const std::vector<double>& x) {
	const int W = frame.width, H = frame.height;
	const int n = W * H;
	std::vector<double> h = reference_h(frame);
	std::vector<double> b(n, 0.0);
	for (int y = 0; y < H; ++y) {
		for (int cx = 0; cx < W; ++cx) {
			int p = y * W + cx;
			if (cx + 1 < W) {
				int q = p + 1;
				double g = (h[q] - h[p]) * 0.5 * (att[p] + att[q]);
				b[p] -= g; b[q] += g;
			}
			if (y + 1 < H) {
				int q = p + W;
				double g = (h[q] - h[p]) * 0.5 * (att[p] + att[q]);
				b[p] -= g; b[q] += g;
			}
		}
	}
	std::vector<double> lx(n, 0.0);
	for (int y = 0; y < H; ++y) {
		for (int cx = 0; cx < W; ++cx) {
			int p = y * W + cx;
			if (cx > 0)     lx[p] += x[p] - x[p - 1];
			if (cx + 1 < W) lx[p] += x[p] - x[p + 1];
			if (y > 0)      lx[p] += x[p] - x[p - W];
			if (y + 1 < H)  lx[p] += x[p] - x[p + W];
		}
	}
	double rn = 0.0, bn = 0.0;
	for (int i = 0; i < n; ++i) {
		rn += (lx[i] - b[i]) * (lx[i] - b[i]);
		bn += b[i] * b[i];
	}
	return std::sqrt(rn) / std::max(std::sqrt(bn), 1e-15);
}

tone::Frame make_frame(int w, int h, unsigned seed, double scale = 1.0) {
	tone::Frame f;
	f.width = w;
	f.height = h;
	f.rgb.resize((size_t)w * h);
	std::mt19937 rng(seed);
	std::uniform_real_distribution<double> dist(0.0, 1.0);
	for (auto& c : f.rgb) {
		// 包含少量零亮度像素与高光像素
		double r = dist(rng), g = dist(rng), b = dist(rng);
		if (dist(rng) < 0.1) { r = g = b = 0.0; }
		if (dist(rng) < 0.1) { r *= 8.0; g *= 6.0; b *= 4.0; }
		c = {{r * scale, g * scale, b * scale}};
	}
	return f;
}

// 屏幕空间重心 + 透视矫正插值的独立计算
float perspective_varying(const Vec4f pos[3], float t[3], int W, int H,
                          int cx, int cy) {
	Vec2f spf[3];
	for (int i = 0; i < 3; ++i) {
		Vec4f ndc = pos[i] * (1.0f / pos[i].w);
		spf[i].x = (ndc.x + 1.0f) * W * 0.5f;
		spf[i].y = (1.0f - ndc.y) * H * 0.5f;
	}
	Vec2f px((float)cx + 0.5f, (float)cy + 0.5f);
	float a = std::abs(vector_cross(spf[1] - px, spf[2] - px));
	float b = std::abs(vector_cross(spf[2] - px, spf[0] - px));
	float c = std::abs(vector_cross(spf[0] - px, spf[1] - px));
	float s = a + b + c;
	a /= s; b /= s; c /= s;
	float rhw = a / pos[0].w + b / pos[1].w + c / pos[2].w;
	float w = 1.0f / rhw;
	return (a / pos[0].w * w) * t[0] +
	       (b / pos[1].w * w) * t[1] +
	       (c / pos[2].w * w) * t[2];
}

} // namespace

//=====================================================================
// capture 组：真实 DrawPrimitive 路径
//=====================================================================

static int capture_high_color() {
	Inspect r(8, 8);
	const Vec3f bg(0.1f, 0.1f, 0.1f);
	r.BeginHDR(bg);
	r.SetVertexShader([&](int i, ShaderContext& /*c*/) -> Vec4f {
		static const Vec4f p[3] = {
			{-0.5f, -0.5f, 0.5f, 1.0f},
			{ 0.5f, -0.5f, 0.5f, 1.0f},
			{ 0.0f,  0.5f, 0.5f, 1.0f},
		};
		return p[i];
	});
	r.SetPixelShader([&](ShaderContext&) -> Vec4f {
		return Vec4f(2.5f, 1.25f, 0.5f, 1.0f);
	});
	TASK_CHECK(r.DrawPrimitive());
	tone::Frame f = r.EndHDR();
	TASK_CHECK(f.width == 8 && f.height == 8 && f.rgb.size() == 64);
	// 高于 1 的线性颜色原样保留，没有被裁成白色
	const auto& mid = f.rgb[4 * 8 + 4];
	TASK_CHECK(std::abs(mid[0] - 2.5) < 1e-6);
	TASK_CHECK(std::abs(mid[1] - 1.25) < 1e-6);
	TASK_CHECK(std::abs(mid[2] - 0.5) < 1e-6);
	// 三角形外仍是背景，所有值有限非负
	const auto& corner = f.rgb[0];
	TASK_CHECK(std::abs(corner[0] - 0.1) < 1e-7);
	for (const auto& c : f.rgb)
		for (int k = 0; k < 3; ++k)
			TASK_CHECK(std::isfinite(c[k]) && c[k] >= 0.0);
	// 普通 Bitmap 与普通深度完全没被 HDR 绘制改动
	TASK_CHECK(r.pixel(4, 4) == r.pixel(0, 0));
	TASK_CHECK(r.depth(4, 4) == 0.0f);
	return 0;
}

static int capture_perspective_w() {
	Inspect r(8, 8);
	r.BeginHDR(Vec3f(0, 0, 0));
	Vec4f pos[3] = {
		{-0.9f, -0.9f, 0.5f, 1.0f},
		{ 0.9f, -0.9f, 0.5f, 2.0f},   // 不同的 w
		{ 0.0f,  0.9f, 0.5f, 1.0f},
	};
	float tv[3] = {0.0f, 1.0f, 0.0f};
	r.SetVertexShader([&](int i, ShaderContext& c) -> Vec4f {
		c.varying_float[0] = tv[i];
		return pos[i];
	});
	r.SetPixelShader([&](ShaderContext& in) -> Vec4f {
		float t = in.varying_float[0];
		return Vec4f(t, t, t, 1.0f);
	});
	TASK_CHECK(r.DrawPrimitive());
	tone::Frame f = r.EndHDR();
	// 独立按透视矫正公式计算中心像素的 varying，与渲染结果核对
	float expected = perspective_varying(pos, tv, 8, 8, 4, 4);
	TASK_CHECK(expected > 0.0f && expected < 1.0f);
	TASK_CHECK(std::abs(f.rgb[4 * 8 + 4][0] - (double)expected) < 1e-6);
	return 0;
}

static int capture_depth_competition() {
	// 同屏幕位置两个三角形，rhw 不同者按大者胜出
	Inspect r(8, 8);
	r.BeginHDR(Vec3f(0, 0, 0));
	auto tri = [&](float w, const Vec3f& color) -> bool {
		r.SetVertexShader([&](int i, ShaderContext&) -> Vec4f {
			static const Vec4f p[3] = {
				{-0.9f, -0.9f, 0.5f, 0.0f},
				{ 0.9f, -0.9f, 0.5f, 0.0f},
				{ 0.0f,  0.9f, 0.5f, 0.0f},
			};
			Vec4f q = p[i]; q.w = w; q.z = 0.5f * w;
			return q;
		});
		r.SetPixelShader([&](ShaderContext&) -> Vec4f {
			return Vec4f(color.x, color.y, color.z, 1.0f);
		});
		return r.DrawPrimitive();
	};
	// 近（w=1, rhw=1）绿色先画，远（w=2, rhw=0.5）红色后画：红失败
	TASK_CHECK(tri(1.0f, Vec3f(0, 1, 0)));
	TASK_CHECK(tri(2.0f, Vec3f(1, 0, 0)));
	tone::Frame f1 = r.EndHDR();
	TASK_CHECK(std::abs(f1.rgb[4 * 8 + 4][1] - 1.0) < 1e-6);
	TASK_CHECK(std::abs(f1.rgb[4 * 8 + 4][0] - 0.0) < 1e-6);
	// 反过来：远的先画，近的后画并胜出
	r.BeginHDR(Vec3f(0, 0, 0));
	TASK_CHECK(tri(2.0f, Vec3f(1, 0, 0)));
	TASK_CHECK(tri(1.0f, Vec3f(0, 1, 0)));
	tone::Frame f2 = r.EndHDR();
	TASK_CHECK(std::abs(f2.rgb[4 * 8 + 4][1] - 1.0) < 1e-6);
	return 0;
}

static int capture_discard_alpha() {
	Inspect r(8, 8);
	r.BeginHDR(Vec3f(0, 0, 0));
	// 近的前景三角形先画：右半片元 alpha<=0 丢弃且不能占深度
	r.SetVertexShader([&](int i, ShaderContext& c) -> Vec4f {
		static const Vec4f p[3] = {
			{-0.9f, -0.9f, 0.2f, 1.0f},
			{ 0.9f, -0.9f, 0.2f, 1.0f},
			{ 0.0f,  0.9f, 0.2f, 1.0f},
		};
		// 用 NDC x 作 varying，右半为正
		c.varying_float[0] = (i == 1) ? 1.0f : ((i == 0) ? -1.0f : 0.0f);
		return p[i];
	});
	r.SetPixelShader([&](ShaderContext& in) -> Vec4f {
		if (in.varying_float[0] > 0.0f)
			return Vec4f(1.0f, 1.0f, 1.0f, -1.0f);  // 丢弃
		return Vec4f(0.0f, 1.0f, 0.0f, 1.0f);       // 保留：绿色
	});
	TASK_CHECK(r.DrawPrimitive());
	// 远的背景三角形后画，w=2 时坐标取 ±2 才能铺满全屏，rhw 更小
	static const Vec4f bg_quad[4] = {
		{-2.0f, -2.0f, 1.8f, 2.0f},
		{ 2.0f, -2.0f, 1.8f, 2.0f},
		{ 2.0f,  2.0f, 1.8f, 2.0f},
		{-2.0f,  2.0f, 1.8f, 2.0f},
	};
	static const int bg_index[2][3] = {{0, 1, 2}, {0, 2, 3}};
	for (int t = 0; t < 2; ++t) {
		r.SetVertexShader([&, t](int i, ShaderContext&) -> Vec4f {
			return bg_quad[bg_index[t][i]];
		});
		r.SetPixelShader([&](ShaderContext&) -> Vec4f {
			return Vec4f(0.2f, 0.2f, 0.8f, 1.0f);        // 蓝灰背景
		});
		TASK_CHECK(r.DrawPrimitive());
	}
	tone::Frame f = r.EndHDR();
	// 左侧保留前景，右侧丢弃处背景可见（证明丢弃未占深度）
	const auto& left = f.rgb[4 * 8 + 2];
	const auto& right = f.rgb[4 * 8 + 6];
	TASK_CHECK(std::abs(left[1] - 1.0) < 1e-6 && left[0] < 0.01);
	TASK_CHECK(std::abs(right[2] - 0.8) < 1e-6);
	TASK_CHECK(std::abs(right[1] - 0.2) < 1e-6);
	return 0;
}

static int capture_independent_snapshot() {
	Inspect r(8, 8);
	r.BeginHDR(Vec3f(0.3f, 0.3f, 0.3f));
	r.SetVertexShader([&](int i, ShaderContext&) -> Vec4f {
		static const Vec4f p[3] = {
			{-0.9f, -0.9f, 0.5f, 1.0f},
			{ 0.9f, -0.9f, 0.5f, 1.0f},
			{ 0.0f,  0.9f, 0.5f, 1.0f},
		};
		return p[i];
	});
	r.SetPixelShader([&](ShaderContext&) -> Vec4f {
		return Vec4f(4.0f, 4.0f, 4.0f, 1.0f);
	});
	TASK_CHECK(r.DrawPrimitive());
	tone::Frame saved = r.EndHDR();
	// 设备重建并画完全不同的内容，快照不受影响
	r.Init(8, 8);
	r.BeginHDR(Vec3f(9.0f, 9.0f, 9.0f));
	tone::Frame other = r.EndHDR();
	TASK_CHECK(std::abs(saved.rgb[4 * 8 + 4][0] - 4.0) < 1e-6);
	TASK_CHECK(std::abs(saved.rgb[0][0] - 0.3) < 1e-6);
	TASK_CHECK(std::abs(other.rgb[0][0] - 9.0) < 1e-6);
	TASK_CHECK(saved.rgb.data() != other.rgb.data());
	return 0;
}

static int capture_state_errors() {
	Inspect r(4, 4);
	bool threw = false;
	try { r.EndHDR(); } catch (const std::logic_error&) { threw = true; }
	TASK_CHECK(threw);
	r.BeginHDR(Vec3f(1, 1, 1));
	threw = false;
	try { r.BeginHDR(Vec3f(2, 2, 2)); } catch (const std::logic_error&) { threw = true; }
	TASK_CHECK(threw);
	// 线框模式在 HDR 中不支持，且抛错前不改任何像素
	r.SetRenderState(true, true);
	r.SetVertexShader([&](int i, ShaderContext&) -> Vec4f {
		static const Vec4f p[3] = {
			{-0.9f, -0.9f, 0.5f, 1.0f},
			{ 0.9f, -0.9f, 0.5f, 1.0f},
			{ 0.0f,  0.9f, 0.5f, 1.0f},
		};
		return p[i];
	});
	r.SetPixelShader([&](ShaderContext&) -> Vec4f {
		return Vec4f(5, 5, 5, 1);
	});
	threw = false;
	try { r.DrawPrimitive(); } catch (const std::logic_error&) { threw = true; }
	TASK_CHECK(threw);
	tone::Frame untouched = r.EndHDR();
	for (const auto& c : untouched.rgb)
		TASK_CHECK(std::abs(c[0] - 1.0) < 1e-9);
	// Clear / Init / Reset 都会取消未结束的捕获
	r.BeginHDR(Vec3f(0, 0, 0));
	r.Clear();
	threw = false;
	try { r.EndHDR(); } catch (const std::logic_error&) { threw = true; }
	TASK_CHECK(threw);
	r.BeginHDR(Vec3f(0, 0, 0));
	r.Init(4, 4);
	threw = false;
	try { r.EndHDR(); } catch (const std::logic_error&) { threw = true; }
	TASK_CHECK(threw);
	r.BeginHDR(Vec3f(0, 0, 0));
	r.Reset();
	threw = false;
	try { r.EndHDR(); } catch (const std::logic_error&) { threw = true; }
	TASK_CHECK(threw);
	// 非法背景色（重新初始化后再测，确保是参数错误而非设备错误）
	r.Init(4, 4);
	threw = false;
	try { r.BeginHDR(Vec3f(-1.0f, 0.0f, 0.0f)); }
	catch (const std::invalid_argument&) { threw = true; }
	TASK_CHECK(threw);
	return 0;
}

static int capture_default_path_unchanged() {
	Inspect r(8, 8);
	r.SetVertexShader([&](int i, ShaderContext&) -> Vec4f {
		static const Vec4f p[3] = {
			{-0.9f, -0.9f, 0.5f, 1.0f},
			{ 0.9f, -0.9f, 0.5f, 1.0f},
			{ 0.0f,  0.9f, 0.5f, 1.0f},
		};
		return p[i];
	});
	r.SetPixelShader([&](ShaderContext&) -> Vec4f {
		return Vec4f(2.0f, 0.25f, 0.5f, 1.0f);
	});
	TASK_CHECK(r.DrawPrimitive());
	// 普通路径仍是字节裁剪：高于 1 的通道压成 255
	unsigned px = r.pixel(4, 4);
	TASK_CHECK((px & 0x00ffffff) == (vector_to_color(Vec4f(2, .25f, .5f, 1)) & 0x00ffffff));
	TASK_CHECK(std::abs(r.depth(4, 4) - 1.0f) < 1e-6f);
	return 0;
}

//=====================================================================
// pyramid 组：独立计算衰减，覆盖非幂二奇数尺寸与退化形状
//=====================================================================

static int pyramid_attenuation_odd_5x3() {
	tone::Frame f = make_frame(5, 3, 42);
	tone::Options o;
	tone::Result r = tone::compress(f, o);
	std::vector<double> ref = reference_attenuation(f, o.alpha, o.beta);
	TASK_CHECK(r.attenuation.size() == 15);
	for (size_t i = 0; i < ref.size(); ++i) {
		TASK_CHECK(std::isfinite(r.attenuation[i]));
		TASK_CHECK(r.attenuation[i] > 0.0 && r.attenuation[i] <= 1.0 + 1e-12);
		TASK_CHECK(approx(r.attenuation[i], ref[i]));
	}
	return 0;
}

static int pyramid_attenuation_3x5() {
	tone::Frame f = make_frame(3, 5, 7);
	tone::Options o;
	o.alpha = 0.2; o.beta = 0.7;
	tone::Result r = tone::compress(f, o);
	std::vector<double> ref = reference_attenuation(f, o.alpha, o.beta);
	for (size_t i = 0; i < ref.size(); ++i)
		TASK_CHECK(approx(r.attenuation[i], ref[i]));
	return 0;
}

static int pyramid_degenerate_shapes() {
	for (int dim = 1; dim <= 4; ++dim) {
		tone::Frame row = make_frame(dim, 1, 100 + dim);
		tone::Result rr = tone::compress(row, tone::Options());
		std::vector<double> ref_row = reference_attenuation(row, 0.1, 0.85);
		TASK_CHECK(rr.attenuation.size() == (size_t)dim);
		for (size_t i = 0; i < ref_row.size(); ++i)
			TASK_CHECK(approx(rr.attenuation[i], ref_row[i]));
		tone::Frame col = make_frame(1, dim, 200 + dim);
		tone::Result rc = tone::compress(col, tone::Options());
		std::vector<double> ref_col = reference_attenuation(col, 0.1, 0.85);
		for (size_t i = 0; i < ref_col.size(); ++i)
			TASK_CHECK(approx(rc.attenuation[i], ref_col[i]));
	}
	// 1x1：唯一像素衰减为 1，x=0、残差 0、迭代 0
	tone::Frame one = make_frame(1, 1, 1);
	tone::Result ro = tone::compress(one, tone::Options());
	TASK_CHECK(approx(ro.attenuation[0], 1.0));
	TASK_CHECK(ro.log_luminance.size() == 1 && ro.log_luminance[0] == 0.0);
	TASK_CHECK(ro.iterations == 0 && ro.relative_residual == 0.0);
	return 0;
}

static int pyramid_beta_one_and_constant() {
	tone::Frame f = make_frame(6, 4, 99);
	tone::Options o;
	o.beta = 1.0;
	tone::Result r = tone::compress(f, o);
	for (double a : r.attenuation)
		TASK_CHECK(approx(a, 1.0));
	// 常数灰图：所有梯度为 0，衰减全 1，输出 key/(1+key)
	tone::Frame gray;
	gray.width = 4; gray.height = 3;
	gray.rgb.assign(12, {{0.37, 0.37, 0.37}});
	tone::Result rg = tone::compress(gray, tone::Options());
	double expect = o.key / (1.0 + o.key);
	for (double a : rg.attenuation) TASK_CHECK(approx(a, 1.0));
	for (const auto& c : rg.linear.rgb)
		for (int k = 0; k < 3; ++k)
			TASK_CHECK(std::abs(c[k] - expect) < 1e-9);
	TASK_CHECK(rg.iterations == 0);
	return 0;
}

//=====================================================================
// poisson 组：稠密系统核对全图解
//=====================================================================

static int poisson_matches_dense_5x3() {
	tone::Frame f = make_frame(5, 3, 42);
	tone::Options o;
	tone::Result r = tone::compress(f, o);
	std::vector<double> xref = dense_solve(f, r.attenuation);
	TASK_CHECK(xref.size() == r.log_luminance.size());
	double mean = 0.0;
	for (double v : r.log_luminance) mean += v;
	mean /= (double)r.log_luminance.size();
	TASK_CHECK(std::abs(mean) <= 1e-10);
	for (size_t i = 0; i < xref.size(); ++i)
		TASK_CHECK(approx(r.log_luminance[i], xref[i]));
	// 残差由实际解重算且达到容差
	double res = reference_residual(f, r.attenuation, r.log_luminance);
	TASK_CHECK(approx(res, r.relative_residual));
	TASK_CHECK(r.relative_residual <= o.tolerance);
	TASK_CHECK(r.iterations > 0);
	return 0;
}

static int poisson_non_integrable_gradients() {
	// 衰减后的目标梯度一般带非零环量（不可积），最小二乘仍须匹配稠密解
	tone::Frame f = make_frame(4, 4, 55);
	tone::Options o;
	tone::Result r = tone::compress(f, o);
	std::vector<double> h = reference_h(f);
	const std::vector<double>& a = r.attenuation;
	int nonzero_loops = 0;
	for (int y = 0; y + 1 < 4; ++y) {
		for (int x = 0; x + 1 < 4; ++x) {
			int p = y * 4 + x, q = p + 1, s = p + 4, t = s + 1;
			double g1 = (h[q] - h[p]) * 0.5 * (a[p] + a[q]);
			double g2 = (h[t] - h[q]) * 0.5 * (a[q] + a[t]);
			double g3 = (h[t] - h[s]) * 0.5 * (a[s] + a[t]);
			double g4 = (h[s] - h[p]) * 0.5 * (a[p] + a[s]);
			if (std::abs(g1 + g2 - g3 - g4) > 1e-12) ++nonzero_loops;
		}
	}
	TASK_CHECK(nonzero_loops > 0);
	std::vector<double> xref = dense_solve(f, a);
	for (size_t i = 0; i < xref.size(); ++i)
		TASK_CHECK(approx(r.log_luminance[i], xref[i]));
	return 0;
}

static int poisson_paths_and_single_pixel() {
	int shapes[][2] = {{1, 4}, {4, 1}, {1, 1}, {3, 1}, {1, 3}};
	for (auto& sh : shapes) {
		tone::Frame f = make_frame(sh[0], sh[1], 300 + sh[0] * 7 + sh[1]);
		tone::Result r = tone::compress(f, tone::Options());
		std::vector<double> xref = dense_solve(f, r.attenuation);
		for (size_t i = 0; i < xref.size(); ++i)
			TASK_CHECK(approx(r.log_luminance[i], xref[i]));
		double res = reference_residual(f, r.attenuation, r.log_luminance);
		TASK_CHECK(approx(res, r.relative_residual));
		if (sh[0] * sh[1] == 1)
			TASK_CHECK(r.iterations == 0 && r.relative_residual == 0.0);
	}
	return 0;
}

static int poisson_beta_one_reconstructs_h() {
	tone::Frame f = make_frame(5, 3, 42);
	tone::Options o;
	o.beta = 1.0;
	tone::Result r = tone::compress(f, o);
	std::vector<double> h = reference_h(f);
	double mean = 0.0;
	for (double v : h) mean += v;
	mean /= (double)h.size();
	for (size_t i = 0; i < h.size(); ++i)
		TASK_CHECK(approx(r.log_luminance[i], h[i] - mean));
	TASK_CHECK(r.relative_residual <= o.tolerance);
	return 0;
}

static int poisson_scale_invariance() {
	// 所有亮度都在 floor 以上时，整体缩放只给 h 加常数，结果不变
	tone::Frame f = make_frame(5, 3, 42, 3.0);  // 先放大避免零值
	for (auto& c : f.rgb)
		c = {{c[0] + 0.01, c[1] + 0.01, c[2] + 0.01}};
	tone::Frame f2;
	f2.width = f.width; f2.height = f.height;
	f2.rgb.reserve(f.rgb.size());
	for (const auto& c : f.rgb)
		f2.rgb.push_back({{c[0] * 7.3, c[1] * 7.3, c[2] * 7.3}});
	tone::Result r1 = tone::compress(f, tone::Options());
	tone::Result r2 = tone::compress(f2, tone::Options());
	for (size_t i = 0; i < r1.attenuation.size(); ++i) {
		TASK_CHECK(approx(r1.attenuation[i], r2.attenuation[i]));
		TASK_CHECK(approx(r1.log_luminance[i], r2.log_luminance[i]));
		TASK_CHECK(approx3(r1.linear.rgb[i], r2.linear.rgb[i]));
	}
	return 0;
}

static int poisson_color_recovery_and_zeros() {
	tone::Frame f = make_frame(4, 3, 88);
	tone::Options o;
	tone::Result r = tone::compress(f, o);
	TASK_CHECK(r.linear.rgb.size() == f.rgb.size());
	for (size_t i = 0; i < f.rgb.size(); ++i) {
		double Y = lum(f.rgb[i]);
		if (Y == 0.0) {
			for (int k = 0; k < 3; ++k)
				TASK_CHECK(r.linear.rgb[i][k] == 0.0);
		} else {
			double yd = o.key * std::exp(r.log_luminance[i]);
			for (int k = 0; k < 3; ++k) {
				double c = f.rgb[i][k] * yd / Y;
				TASK_CHECK(approx(r.linear.rgb[i][k], c / (1.0 + c)));
				TASK_CHECK(r.linear.rgb[i][k] >= 0.0 &&
				           r.linear.rgb[i][k] < 1.0);
			}
		}
	}
	return 0;
}

static int poisson_exhaustion_keeps_inputs() {
	tone::Frame f = make_frame(8, 8, 11);
	tone::Frame backup = f;
	tone::Options good;
	tone::Result prior = tone::compress(f, good);
	tone::Result prior_copy = prior;
	tone::Options bad;
	bad.max_iterations = 1;
	bool threw = false;
	try {
		tone::compress(f, bad);
	} catch (const std::runtime_error&) {
		threw = true;
	}
	TASK_CHECK(threw);
	// 输入 Frame 未被修改
	TASK_CHECK(f.width == backup.width && f.height == backup.height);
	TASK_CHECK(f.rgb.size() == backup.rgb.size());
	for (size_t i = 0; i < f.rgb.size(); ++i)
		TASK_CHECK(approx3(f.rgb[i], backup.rgb[i]));
	// 此前的结果未被修改
	TASK_CHECK(prior.iterations == prior_copy.iterations);
	TASK_CHECK(approx(prior.relative_residual, prior_copy.relative_residual));
	for (size_t i = 0; i < prior.log_luminance.size(); ++i)
		TASK_CHECK(approx(prior.log_luminance[i], prior_copy.log_luminance[i]));
	// 正常参数重新调用仍然成功
	tone::Result again = tone::compress(f, good);
	TASK_CHECK(again.relative_residual <= good.tolerance);
	return 0;
}

static int poisson_invalid_arguments() {
	auto throws_arg = [](tone::Frame f, tone::Options o) {
		try { tone::compress(f, o); }
		catch (const std::invalid_argument&) { return true; }
		return false;
	};
	tone::Frame ok = make_frame(2, 2, 5);
	tone::Options o;
	TASK_CHECK(throws_arg(ok, o) == false);
	tone::Frame bad;
	bad.width = 0; bad.height = 2; bad.rgb.assign(4, {{0, 0, 0}});
	TASK_CHECK(throws_arg(bad, o));
	bad = make_frame(2, 2, 5);
	bad.rgb.resize(3);
	TASK_CHECK(throws_arg(bad, o));
	bad = make_frame(2, 2, 5);
	bad.rgb[2][1] = -0.1;
	TASK_CHECK(throws_arg(bad, o));
	bad = make_frame(2, 2, 5);
	bad.rgb[2][1] = std::nan("");
	TASK_CHECK(throws_arg(bad, o));
	tone::Options t;
	t.alpha = 0.0;        TASK_CHECK(throws_arg(ok, t));
	t = tone::Options(); t.alpha = 1.5;  TASK_CHECK(throws_arg(ok, t));
	t = tone::Options(); t.beta = 0.0;   TASK_CHECK(throws_arg(ok, t));
	t = tone::Options(); t.beta = -1.0;  TASK_CHECK(throws_arg(ok, t));
	t = tone::Options(); t.key = 0.0;    TASK_CHECK(throws_arg(ok, t));
	t = tone::Options(); t.key = std::numeric_limits<double>::infinity();
	TASK_CHECK(throws_arg(ok, t));
	t = tone::Options(); t.tolerance = 0.0;   TASK_CHECK(throws_arg(ok, t));
	t = tone::Options(); t.tolerance = 1.0;   TASK_CHECK(throws_arg(ok, t));
	t = tone::Options(); t.max_iterations = 0; TASK_CHECK(throws_arg(ok, t));
	return 0;
}

//=====================================================================
// 注册表
//=====================================================================
const struct task_case task_cases[] = {
	{"capture", "high_color",             capture_high_color},
	{"capture", "perspective_w",          capture_perspective_w},
	{"capture", "depth_competition",      capture_depth_competition},
	{"capture", "discard_alpha",          capture_discard_alpha},
	{"capture", "independent_snapshot",   capture_independent_snapshot},
	{"capture", "state_errors",           capture_state_errors},
	{"capture", "default_path_unchanged", capture_default_path_unchanged},

	{"pyramid", "attenuation_odd_5x3",        pyramid_attenuation_odd_5x3},
	{"pyramid", "attenuation_3x5",            pyramid_attenuation_3x5},
	{"pyramid", "degenerate_shapes",          pyramid_degenerate_shapes},
	{"pyramid", "beta_one_and_constant",      pyramid_beta_one_and_constant},

	{"poisson", "matches_dense_5x3",          poisson_matches_dense_5x3},
	{"poisson", "non_integrable_gradients",   poisson_non_integrable_gradients},
	{"poisson", "paths_and_single_pixel",     poisson_paths_and_single_pixel},
	{"poisson", "beta_one_reconstructs_h",    poisson_beta_one_reconstructs_h},
	{"poisson", "scale_invariance",           poisson_scale_invariance},
	{"poisson", "color_recovery_and_zeros",   poisson_color_recovery_and_zeros},
	{"poisson", "exhaustion_keeps_inputs",    poisson_exhaustion_keeps_inputs},
	{"poisson", "invalid_arguments",          poisson_invalid_arguments},
};

const size_t task_case_count =
	sizeof(task_cases) / sizeof(task_cases[0]);
