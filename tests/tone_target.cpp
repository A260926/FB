#include "RenderHelp.h"
#include "task_support/check.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

//=====================================================================
// 测试辅助
//=====================================================================

// 访问受保护成员的子类
struct Inspect : RenderHelp {
	using RenderHelp::RenderHelp;
	unsigned pixel(int x, int y) const { return _frame_buffer->GetPixel(x, y); }
	float depth(int x, int y) const { return _depth_buffer[y][x]; }
};

static bool near(double a, double b, double abs_tol, double rel_tol) {
	double diff = std::fabs(a - b);
	return diff <= abs_tol + rel_tol * std::fabs(b);
}

static double luminance(double r, double g, double b) {
	return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

// 严格判定的三角形：三个顶点坐标固定，返回固定颜色。
struct TriangleRange {
	float x0, y0, x1, y1, x2, y2;
	Vec4f color;
};

static void set_triangle_color(RenderHelp& rh, const TriangleRange& tri) {
	rh.SetVertexShader([&](int index, ShaderContext& output) -> Vec4f {
		output.varying_vec4f[0] = tri.color;
		if (index == 0) return Vec4f(tri.x0, tri.y0, 0.5f, 1.0f);
		if (index == 1) return Vec4f(tri.x1, tri.y1, 0.5f, 1.0f);
		return Vec4f(tri.x2, tri.y2, 0.5f, 1.0f);
	});
	rh.SetPixelShader([&](ShaderContext& input) -> Vec4f {
		return input.varying_vec4f[0];
	});
}

// 严格求解参照系统用的稠密高斯消元（测试侧独立实现，小图使用）
static std::vector<double> dense_solve(std::vector<double> A,
		std::vector<double> b, int n) {
	for (int col = 0; col < n; ++col) {
		int pivot = col;
		for (int r = col + 1; r < n; ++r)
			if (std::fabs(A[(size_t)r * n + col]) > std::fabs(A[(size_t)pivot * n + col]))
				pivot = r;
		if (std::fabs(A[(size_t)pivot * n + col]) < 1e-18) {
			// 奇异：跳过（理论上不会出现）
			continue;
		}
		if (pivot != col) {
			for (int c = 0; c < n; ++c)
				std::swap(A[(size_t)col * n + c], A[(size_t)pivot * n + c]);
			std::swap(b[col], b[pivot]);
		}
		double pv = A[(size_t)col * n + col];
		for (int r = 0; r < n; ++r) {
			if (r == col) continue;
			double factor = A[(size_t)r * n + col] / pv;
			if (factor == 0.0) continue;
			for (int c = col; c < n; ++c)
				A[(size_t)r * n + c] -= factor * A[(size_t)col * n + c];
			b[r] -= factor * b[col];
		}
	}
	std::vector<double> x(n, 0.0);
	for (int i = 0; i < n; ++i) {
		double d = A[(size_t)i * n + i];
		x[i] = std::fabs(d) < 1e-18 ? 0.0 : b[i] / d;
	}
	return x;
}

// 独立的金字塔 + 衰减计算（逐字按规范，测试侧另写一份）
static std::vector<double> reference_attenuation(const tone::Frame& frame,
		double alpha, double beta) {
	int W = frame.width, H = frame.height;
	std::vector<double> h((size_t)W * H);
	for (size_t p = 0; p < h.size(); ++p) {
		double Y = luminance(frame.rgb[p][0], frame.rgb[p][1], frame.rgb[p][2]);
		h[p] = std::log(std::max(Y, 1e-6));
	}

	// 金字塔
	std::vector<std::vector<double> > levels;
	std::vector<int> lw, lh;
	levels.push_back(h);
	lw.push_back(W);
	lh.push_back(H);
	while (lw.back() != 1 || lh.back() != 1) {
		int pw = lw.back(), ph = lh.back();
		const std::vector<double>& prev = levels.back();
		int nw = (pw + 1) / 2, nh = (ph + 1) / 2;
		std::vector<double> next((size_t)nw * nh, 0.0);
		for (int y = 0; y < nh; ++y) {
			for (int x = 0; x < nw; ++x) {
				double sum = 0.0;
				int count = 0;
				for (int dy = 0; dy < 2; ++dy) {
					int sy = 2 * y + dy;
					if (sy >= ph) continue;
					for (int dx = 0; dx < 2; ++dx) {
						int sx = 2 * x + dx;
						if (sx >= pw) continue;
						sum += prev[(size_t)sy * pw + sx];
						++count;
					}
				}
				next[(size_t)y * nw + x] = sum / count;
			}
		}
		levels.push_back(next);
		lw.push_back(nw);
		lh.push_back(nh);
	}

	std::vector<double> att((size_t)W * H, 1.0);
	for (size_t l = 0; l < levels.size(); ++l) {
		int w = lw[l], hh = lh[l];
		std::vector<double> v = levels[l];
		std::vector<double> g((size_t)w * hh, 0.0);
		double scale = std::pow(2.0, (double)l);
		double sum = 0.0;
		for (int y = 0; y < hh; ++y) {
			for (int x = 0; x < w; ++x) {
				size_t p = (size_t)y * w + x;
				double dx = (x + 1 < w) ? (v[p + 1] - v[p]) / scale : 0.0;
				double dy = (y + 1 < hh) ? (v[p + w] - v[p]) / scale : 0.0;
				g[p] = std::sqrt(dx * dx + dy * dy);
				sum += g[p];
			}
		}
		double m = sum / (double)(w * hh);
		std::vector<double> phi((size_t)w * hh, 1.0);
		if (m != 0.0) {
			for (size_t p = 0; p < phi.size(); ++p) {
				if (g[p] == 0.0) { phi[p] = 1.0; continue; }
				phi[p] = std::min(1.0,
					std::pow(std::max(g[p], 1e-12) / (alpha * m), beta - 1.0));
			}
		}
		// 上采样到原尺寸
		for (int y = 0; y < H; ++y) {
			double vv = ((double)y + 0.5) * hh / H - 0.5;
			double cy = std::min(std::max(vv, 0.0), (double)(hh - 1));
			int y0 = (int)std::floor(cy);
			y0 = std::min(std::max(y0, 0), hh - 1);
			int y1 = (y0 + 1 < hh) ? y0 + 1 : hh - 1;
			double fy = cy - y0;
			for (int x = 0; x < W; ++x) {
				double uu = ((double)x + 0.5) * w / W - 0.5;
				double cx = std::min(std::max(uu, 0.0), (double)(w - 1));
				int x0 = (int)std::floor(cx);
				x0 = std::min(std::max(x0, 0), w - 1);
				int x1 = (x0 + 1 < w) ? x0 + 1 : w - 1;
				double fx = cx - x0;
				double top = phi[(size_t)y0 * w + x0] * (1 - fx) + phi[(size_t)y0 * w + x1] * fx;
				double bottom = phi[(size_t)y1 * w + x0] * (1 - fx) + phi[(size_t)y1 * w + x1] * fx;
				att[(size_t)y * W + x] *= top * (1 - fy) + bottom * fy;
			}
		}
	}
	return att;
}

// 用独立稠密矩阵求解参照的 x，返回 x 以及对应残差
static std::vector<double> reference_poisson(const tone::Frame& frame,
		const std::vector<double>& att, int W, int H) {
	int n = W * H;
	std::vector<double> h(n);
	for (int i = 0; i < n; ++i) {
		double Y = luminance(frame.rgb[i][0], frame.rgb[i][1], frame.rgb[i][2]);
		h[i] = std::log(std::max(Y, 1e-6));
	}
	std::vector<double> A((size_t)n * n, 0.0);
	std::vector<double> b(n, 0.0);
	for (int y = 0; y < H; ++y) {
		for (int x = 0; x < W; ++x) {
			int p = y * W + x;
			if (x + 1 < W) {
				int q = p + 1;
				double G = (h[q] - h[p]) * 0.5 * (att[p] + att[q]);
				b[p] -= G; b[q] += G;
				A[(size_t)p * n + p] += 1; A[(size_t)q * n + q] += 1;
				A[(size_t)p * n + q] -= 1; A[(size_t)q * n + p] -= 1;
			}
			if (y + 1 < H) {
				int q = p + W;
				double G = (h[q] - h[p]) * 0.5 * (att[p] + att[q]);
				b[p] -= G; b[q] += G;
				A[(size_t)p * n + p] += 1; A[(size_t)q * n + q] += 1;
				A[(size_t)p * n + q] -= 1; A[(size_t)q * n + p] -= 1;
			}
		}
	}
	// 零均值约束：增加 1/N 全 1（正定化）
	for (int r = 0; r < n; ++r)
		for (int c = 0; c < n; ++c)
			A[(size_t)r * n + c] += 1.0 / n;
	std::vector<double> x = dense_solve(A, b, n);
	double mean = 0.0;
	for (int i = 0; i < n; ++i) mean += x[i];
	mean /= n;
	for (int i = 0; i < n; ++i) x[i] -= mean;
	return x;
}

//=====================================================================
// capture 组
//=====================================================================

static int case_hdr_high_colors() {
	Inspect rh(8, 8);
	const Vec3f bg(0.1f, 0.12f, 0.15f);
	unsigned fb_before = rh.pixel(4, 4);
	rh.BeginHDR(bg);
	TriangleRange tri = {-0.8f, -0.8f, 0.8f, -0.8f, 0.0f, 0.8f,
		Vec4f(2.5f, 0.75f, 0.25f, 1.0f)};
	set_triangle_color(rh, tri);
	TASK_CHECK(rh.DrawPrimitive());
	tone::Frame f = rh.EndHDR();
	TASK_CHECK(f.width == 8 && f.height == 8);
	TASK_CHECK(f.rgb.size() == 64);
	// 中心像素：颜色保持线性 HDR，未被压成白色
	TASK_CHECK(near(f.rgb[4 * 8 + 4][0], 2.5, 1e-6, 1e-6));
	TASK_CHECK(near(f.rgb[4 * 8 + 4][1], 0.75, 1e-6, 1e-6));
	TASK_CHECK(near(f.rgb[4 * 8 + 4][2], 0.25, 1e-6, 1e-6));
	// 角点保留背景
	TASK_CHECK(near(f.rgb[0][0], bg.x, 1e-6, 1e-6));
	TASK_CHECK(near(f.rgb[0][1], bg.y, 1e-6, 1e-6));
	TASK_CHECK(near(f.rgb[0][2], bg.z, 1e-6, 1e-6));
	// 普通帧缓存没有被 HDR 绘制修改
	TASK_CHECK(rh.pixel(4, 4) == fb_before);
	TASK_CHECK(rh.depth(4, 4) == 0.0f);
	// 帧可脱离设备保存
	tone::Frame copy = f;
	rh.Reset();
	TASK_CHECK(copy.width == 8 && copy.rgb.size() == 64);
	TASK_CHECK(near(copy.rgb[4 * 8 + 4][0], 2.5, 1e-6, 1e-6));
	return 0;
}

static int case_hdr_w_and_perspective() {
	RenderHelp rh(10, 10);
	// 顶点不同 w，插值需要透视正确：近端颜色偏红、远端偏蓝。
	const Vec4f c0(3.0f, 0.0f, 0.0f, 1.0f);
	const Vec4f c1(0.0f, 0.0f, 4.0f, 1.0f);
	const Vec4f c2(0.0f, 3.0f, 0.0f, 1.0f);
	static const float ndc_x[3] = {-0.8f, 0.8f, 0.0f};
	static const float ndc_y[3] = {-0.8f, -0.8f, 0.8f};
	static const float wv[3] = {0.5f, 1.0f, 2.0f};
	rh.SetVertexShader([&](int index, ShaderContext& output) -> Vec4f {
		output.varying_vec4f[0] = index == 0 ? c0 : (index == 1 ? c1 : c2);
		// 齐次坐标需满足 |x|,|y| <= w 且 0 <= z <= w；乘 w 后归一化得到 ndc。
		return Vec4f(ndc_x[index] * wv[index], ndc_y[index] * wv[index],
			0.5f * wv[index], wv[index]);
	});
	rh.SetPixelShader([](ShaderContext& input) -> Vec4f {
		return input.varying_vec4f[0];
	});
	rh.BeginHDR(Vec3f(0, 0, 0));
	TASK_CHECK(rh.DrawPrimitive());
	tone::Frame f = rh.EndHDR();
	// 三个顶点颜色都超过 1 且各自保留
	bool seen_r = false, seen_g = false, seen_b = false;
	for (size_t p = 0; p < f.rgb.size(); ++p) {
		if (f.rgb[p][0] > 1.0) seen_r = true;
		if (f.rgb[p][1] > 1.0) seen_g = true;
		if (f.rgb[p][2] > 1.0) seen_b = true;
	}
	TASK_CHECK(seen_r && seen_g && seen_b);

	// 透视正确性：比较同一位置在真实透视插值与普通屏幕线性插值下的结果。
	// 顶点 0 (w=0.5) 在其附近应占更大权重。
	const float px[3] = {-0.8f, 0.8f, 0.0f};
	const float py[3] = {-0.8f, -0.8f, 0.8f};
	float spx[3], spy[3];
	for (int i = 0; i < 3; ++i) {
		spx[i] = (px[i] + 1.0f) * 10 * 0.5f;
		spy[i] = (1.0f - py[i]) * 10 * 0.5f;
	}
	// 取靠近顶点 0 的像素中心 (2.5, 8.5)
	float qx = 2.5f, qy = 8.5f;
	float d0x = spx[1] - spx[0], d0y = spy[1] - spy[0];
	float d1x = spx[2] - spx[0], d1y = spy[2] - spy[0];
	float denom = d0x * d1y - d0y * d1x;
	float bx = (qx - spx[0]) * d1y - (qy - spy[0]) * d1x;
	float by = d0x * (qy - spy[0]) - d0y * (qx - spx[0]);
	float b1 = bx / denom, b2 = by / denom, b0 = 1.0f - b1 - b2;
	// 透视正确系数
	float w = 1.0f / (b0 / wv[0] + b1 / wv[1] + b2 / wv[2]);
	float p0 = (b0 / wv[0]) * w;
	float p1 = (b1 / wv[1]) * w;
	float p2 = (b2 / wv[2]) * w;
	float persp = p0 * c0.r + p1 * c1.r + p2 * c2.r;
	float linear = b0 * c0.r + b1 * c1.r + b2 * c2.r;
	float actual = 0.0f;
	int cx = (int)qx, cy = (int)qy;
	if (cx >= 0 && cx < 10 && cy >= 0 && cy < 10)
		actual = (float)f.rgb[(size_t)cy * 10 + cx][0];
	TASK_CHECK(std::fabs(actual - persp) < std::fabs(actual - linear));
	return 0;
}

static int case_hdr_discard_alpha() {
	Inspect rh(8, 8);
	// 背景先画满（低 w），再用 alpha=0 的前景覆盖（高 w）。
	const Vec4f bg_color(0.2f, 0.5f, 0.9f, 1.0f);
	const Vec4f fg_color(5.0f, 0.0f, 0.0f, 0.0f);
	rh.BeginHDR(Vec3f(0.05f, 0.05f, 0.05f));

	TriangleRange back = {-0.9f, -0.9f, 0.9f, -0.9f, 0.0f, 0.9f, bg_color};
	set_triangle_color(rh, back);
	TASK_CHECK(rh.DrawPrimitive());

	TriangleRange front = {-0.5f, -0.5f, 0.5f, -0.5f, 0.0f, 0.5f, fg_color};
	set_triangle_color(rh, front);
	TASK_CHECK(rh.DrawPrimitive());

	tone::Frame f = rh.EndHDR();
	// 中心：前景 alpha=0 被丢弃，背景仍可见
	TASK_CHECK(near(f.rgb[4 * 8 + 4][0], bg_color.r, 1e-6, 1e-6));
	TASK_CHECK(near(f.rgb[4 * 8 + 4][1], bg_color.g, 1e-6, 1e-6));
	TASK_CHECK(near(f.rgb[4 * 8 + 4][2], bg_color.b, 1e-6, 1e-6));
	return 0;
}

static int case_hdr_depth_occlude() {
	Inspect rh(8, 8);
	rh.BeginHDR(Vec3f(0, 0, 0));
	// 近处红色（rhw 大），远处蓝色（rhw 小），后画蓝色不应覆盖。
	TriangleRange near_tri = {-0.5f, -0.5f, 0.5f, -0.5f, 0.0f, 0.5f,
		Vec4f(2.0f, 0.0f, 0.0f, 1.0f)};
	rh.SetVertexShader([&](int index, ShaderContext& output) -> Vec4f {
		output.varying_vec4f[0] = near_tri.color;
		float z = 0.3f;
		if (index == 0) return Vec4f(near_tri.x0, near_tri.y0, z, 0.5f);
		if (index == 1) return Vec4f(near_tri.x1, near_tri.y1, z, 0.5f);
		return Vec4f(near_tri.x2, near_tri.y2, z, 0.5f);
	});
	rh.SetPixelShader([](ShaderContext& input) -> Vec4f {
		return input.varying_vec4f[0];
	});
	TASK_CHECK(rh.DrawPrimitive());
	// 同样屏幕三角形，更远 w=1 (rhw=1)
	TriangleRange far_tri = {-0.7f, -0.7f, 0.7f, -0.7f, 0.0f, 0.7f,
		Vec4f(0.0f, 0.0f, 3.0f, 1.0f)};
	rh.SetVertexShader([&](int index, ShaderContext& output) -> Vec4f {
		output.varying_vec4f[0] = far_tri.color;
		float z = 0.3f;
		if (index == 0) return Vec4f(far_tri.x0, far_tri.y0, z, 1.0f);
		if (index == 1) return Vec4f(far_tri.x1, far_tri.y1, z, 1.0f);
		return Vec4f(far_tri.x2, far_tri.y2, z, 1.0f);
	});
	TASK_CHECK(rh.DrawPrimitive());
	tone::Frame f = rh.EndHDR();
	// 中心仍是近处红色
	TASK_CHECK(near(f.rgb[4 * 8 + 4][0], 2.0, 1e-6, 1e-6));
	TASK_CHECK(near(f.rgb[4 * 8 + 4][2], 0.0, 1e-6, 1e-6));
	// HDR 深度与普通深度分离：普通深度未被 HDR 绘制写入
	for (int y = 0; y < 8; ++y)
		for (int x = 0; x < 8; ++x)
			TASK_CHECK(rh.depth(x, y) == 0.0f);
	return 0;
}

static int case_hdr_snapshot_independent() {
	RenderHelp rh(6, 5);
	rh.BeginHDR(Vec3f(0.1f, 0.2f, 0.3f));
	tone::Frame f1 = rh.EndHDR();
	tone::Frame copy = f1;
	// 再开一次做不同内容
	rh.BeginHDR(Vec3f(1.5f, 1.0f, 0.5f));
	tone::Frame f2 = rh.EndHDR();
	TASK_CHECK(near(f1.rgb[0][0], 0.1, 1e-6, 1e-6));
	TASK_CHECK(near(copy.rgb[0][0], 0.1, 1e-6, 1e-6));
	// 两次快照互相独立
	TASK_CHECK(near(f2.rgb[0][0], 1.5, 1e-6, 1e-6));
	TASK_CHECK(f2.rgb[0][0] != f1.rgb[0][0]);
	// EndHDR 之后可以继续普通绘制，且不受 HDR 影响
	Inspect rh2(6, 5);
	rh2.SetVertexShader([](int index, ShaderContext&) {
		// 半平面三角形，保证在视锥内且屏幕面积非零
		static const float p[3][2] = {{-0.8f, -0.8f}, {0.8f, -0.8f}, {0.0f, 0.8f}};
		return Vec4f(p[index][0], p[index][1], 0.0f, 1);
	});
	rh2.SetPixelShader([](ShaderContext&) { return Vec4f(1, 0, 0, 1); });
	rh2.BeginHDR(Vec3f(0, 0, 0));
	TASK_CHECK(rh2.DrawPrimitive());
	tone::Frame hdr = rh2.EndHDR();
	unsigned before = rh2.pixel(3, 2);
	rh2.DrawPrimitive();
	TASK_CHECK(rh2.pixel(3, 2) == vector_to_color(Vec4f(1, 0, 0, 1)));
	(void)before;
	(void)hdr;
	return 0;
}

static int case_hdr_state_errors() {
	Inspect rh(4, 4);
	// 无 Begin 的 End 抛 logic_error 且状态不变
	bool threw = false;
	try { rh.EndHDR(); } catch (const std::logic_error&) { threw = true; }
	TASK_CHECK(threw);
	// 重复 Begin 抛 logic_error，且不改变已有捕获
	rh.BeginHDR(Vec3f(1, 1, 1));
	threw = false;
	try { rh.BeginHDR(Vec3f(2, 2, 2)); } catch (const std::logic_error&) { threw = true; }
	TASK_CHECK(threw);
	tone::Frame f = rh.EndHDR();
	TASK_CHECK(f.rgb[0][0] == 1.0);   // 原捕获内容未被替换
	// Clear 取消未结束捕获
	rh.BeginHDR(Vec3f(3, 3, 3));
	rh.Clear();
	threw = false;
	try { rh.EndHDR(); } catch (const std::logic_error&) { threw = true; }
	TASK_CHECK(threw);
	// Init / Reset 取消未结束捕获
	rh.BeginHDR(Vec3f(0, 0, 0));
	rh.Init(5, 5);
	threw = false;
	try { rh.EndHDR(); } catch (const std::logic_error&) { threw = true; }
	TASK_CHECK(threw);
	rh.BeginHDR(Vec3f(0, 0, 0));
	rh.Reset();
	threw = false;
	try { rh.EndHDR(); } catch (const std::logic_error&) { threw = true; }
	TASK_CHECK(threw);
	return 0;
}

static int case_hdr_wireframe_error() {
	Inspect rh(4, 4);
	rh.BeginHDR(Vec3f(0, 0, 0));
	rh.SetRenderState(true, true);   // 线框
	rh.SetVertexShader([](int, ShaderContext&) { return Vec4f(0, 0, 0.5f, 1); });
	rh.SetPixelShader([](ShaderContext&) { return Vec4f(1, 1, 1, 1); });
	bool threw = false;
	try { rh.DrawPrimitive(); } catch (const std::logic_error&) { threw = true; }
	TASK_CHECK(threw);
	rh.SetRenderState(false, true);
	tone::Frame f = rh.EndHDR();
	// 抛出前未改动像素
	for (size_t p = 0; p < f.rgb.size(); ++p)
		TASK_CHECK(f.rgb[p][0] == 0.0);
	return 0;
}

static int case_hdr_default_unchanged() {
	Inspect rh(8, 8);
	rh.SetVertexShader([](int index, ShaderContext&) {
		static const float p[3][2] = {{-0.8f, -0.8f}, {0.8f, -0.8f}, {0.0f, 0.8f}};
		return Vec4f(p[index][0], p[index][1], 0.0f, 1);
	});
	rh.SetPixelShader([](ShaderContext&) { return Vec4f(2.0f, 3.0f, 0.5f, 1); });
	unsigned before = rh.pixel(4, 4);
	TASK_CHECK(rh.DrawPrimitive());
	// 默认绘制保持字节颜色（钳制）
	unsigned expected = vector_to_color(Vec4f(2.0f, 3.0f, 0.5f, 1));
	TASK_CHECK(rh.pixel(4, 4) == expected);
	(void)before;
	return 0;
}

//=====================================================================
// pyramid 组
//=====================================================================

// 构造小奇数尺寸帧
static tone::Frame make_frame(int W, int H, const std::vector<double>& values) {
	tone::Frame f;
	f.width = W; f.height = H;
	f.rgb.resize((size_t)W * H);
	for (size_t i = 0; i < f.rgb.size(); ++i) {
		f.rgb[i][0] = values[i];
		f.rgb[i][1] = values[i] * 0.8;
		f.rgb[i][2] = values[i] * 0.5;
	}
	return f;
}

static int case_pyramid_attenuation_matches() {
	int W = 5, H = 3;
	std::vector<double> values((size_t)W * H);
	for (int i = 0; i < (int)values.size(); ++i) values[i] = 0.1 + 0.3 * i;
	tone::Frame frame = make_frame(W, H, values);
	tone::Options opt;
	tone::Result r = tone::compress(frame, opt);
	std::vector<double> expected = reference_attenuation(frame, opt.alpha, opt.beta);
	TASK_CHECK(r.attenuation.size() == (size_t)W * H);
	for (size_t i = 0; i < expected.size(); ++i)
		TASK_CHECK(near(r.attenuation[i], expected[i], 1e-7, 1e-6));
	return 0;
}

static int case_pyramid_constant() {
	int W = 7, H = 5;
	tone::Frame frame;
	frame.width = W; frame.height = H;
	frame.rgb.assign((size_t)W * H, {1.0, 1.0, 1.0});
	tone::Options opt;
	tone::Result r = tone::compress(frame, opt);
	// 常量灰图：attenuation 全 1，输出 key/(1+key)
	for (size_t i = 0; i < r.attenuation.size(); ++i)
		TASK_CHECK(near(r.attenuation[i], 1.0, 1e-12, 1e-12));
	for (size_t i = 0; i < r.log_luminance.size(); ++i)
		TASK_CHECK(near(r.log_luminance[i], 0.0, 1e-10, 1e-10));
	for (size_t i = 0; i < r.linear.rgb.size(); ++i)
		TASK_CHECK(near(r.linear.rgb[i][0], opt.key / (1.0 + opt.key), 1e-12, 1e-12));
	return 0;
}

static int case_pyramid_odd_dims() {
	int W = 11, H = 3;
	std::vector<double> values((size_t)W * H);
	for (int y = 0; y < H; ++y)
		for (int x = 0; x < W; ++x)
			values[(size_t)y * W + x] = 0.05 + (x + 2 * y) * 0.2;
	tone::Frame frame = make_frame(W, H, values);
	tone::Options opt;
	opt.alpha = 0.2; opt.beta = 0.7;
	tone::Result r = tone::compress(frame, opt);
	std::vector<double> expected = reference_attenuation(frame, opt.alpha, opt.beta);
	// 大图也逐点核对金字塔上采样结果
	for (size_t i = 0; i < expected.size(); ++i)
		TASK_CHECK(near(r.attenuation[i], expected[i], 1e-7, 1e-6));
	return 0;
}

//=====================================================================
// poisson 组
//=====================================================================

// 与独立稠密系统比较全图结果，返回是否在误差范围内
static bool check_against_dense(const tone::Frame& frame, const tone::Options& opt,
		double abs_tol = 1e-7, double rel_tol = 1e-6) {
	tone::Result r = tone::compress(frame, opt);
	std::vector<double> att = reference_attenuation(frame, opt.alpha, opt.beta);
	int W = frame.width, H = frame.height;
	std::vector<double> expected = reference_poisson(frame, att, W, H);
	for (size_t i = 0; i < expected.size(); ++i) {
		double diff = std::fabs(r.log_luminance[i] - expected[i]);
		if (!(diff <= abs_tol + rel_tol * std::fabs(expected[i]))) return false;
	}
	return true;
}

static int case_poisson_odd_system() {
	int W = 5, H = 3;
	std::vector<double> values((size_t)W * H);
	for (size_t i = 0; i < values.size(); ++i) values[i] = 0.08 + 0.25 * i;
	tone::Frame frame = make_frame(W, H, values);
	tone::Options opt;
	TASK_CHECK(check_against_dense(frame, opt));
	return 0;
}

static int case_poisson_non_integrable() {
	int W = 3, H = 2;
	// 不可积梯度：交替值
	std::vector<double> values = {0.1, 2.0, 0.2, 5.0, 0.3, 0.4};
	tone::Frame frame = make_frame(W, H, values);
	tone::Options opt;
	opt.tolerance = 1e-10;
	tone::Result r = tone::compress(frame, opt);
	std::vector<double> att = reference_attenuation(frame, opt.alpha, opt.beta);
	std::vector<double> expected = reference_poisson(frame, att, W, H);
	for (size_t i = 0; i < expected.size(); ++i)
		TASK_CHECK(near(r.log_luminance[i], expected[i], 1e-7, 1e-6));
	// 残差为最小二乘意义下的最小值（非零）
	TASK_CHECK(r.relative_residual > 0.0);
	TASK_CHECK(r.relative_residual <= opt.tolerance);
	return 0;
}

static int case_poisson_single_row() {
	int W = 4, H = 1;
	std::vector<double> values = {0.5, 1.0, 2.0, 0.25};
	tone::Frame frame = make_frame(W, H, values);
	tone::Options opt;
	tone::Result r = tone::compress(frame, opt);
	std::vector<double> att = reference_attenuation(frame, opt.alpha, opt.beta);
	std::vector<double> expected = reference_poisson(frame, att, W, H);
	for (size_t i = 0; i < expected.size(); ++i)
		TASK_CHECK(near(r.log_luminance[i], expected[i], 1e-7, 1e-6));
	return 0;
}

static int case_poisson_single_col() {
	int W = 1, H = 4;
	std::vector<double> values = {0.5, 1.0, 2.0, 0.25};
	tone::Frame frame = make_frame(W, H, values);
	tone::Options opt;
	tone::Result r = tone::compress(frame, opt);
	std::vector<double> att = reference_attenuation(frame, opt.alpha, opt.beta);
	std::vector<double> expected = reference_poisson(frame, att, W, H);
	for (size_t i = 0; i < expected.size(); ++i)
		TASK_CHECK(near(r.log_luminance[i], expected[i], 1e-7, 1e-6));
	return 0;
}

static int case_poisson_1x1() {
	tone::Frame frame;
	frame.width = 1; frame.height = 1;
	frame.rgb.assign(1, {0.4, 0.4, 0.4});
	tone::Options opt;
	tone::Result r = tone::compress(frame, opt);
	// 无边/零 b：x=0、残差 0、迭代 0
	TASK_CHECK(r.log_luminance.size() == 1);
	TASK_CHECK(r.log_luminance[0] == 0.0);
	TASK_CHECK(r.relative_residual == 0.0);
	TASK_CHECK(r.iterations == 0);
	TASK_CHECK(near(r.attenuation[0], 1.0, 1e-12, 1e-12));
	// 输出 C/(1+C)；灰图 Y=0.4，Yd=key -> C = 0.18 * (0.4/0.4)
	double Yd = opt.key;
	double C = Yd;
	double out = C / (1.0 + C);
	TASK_CHECK(near(r.linear.rgb[0][0], out, 1e-9, 1e-9));
	return 0;
}

static int case_poisson_beta_one() {
	int W = 3, H = 3;
	std::vector<double> values((size_t)W * H);
	for (size_t i = 0; i < values.size(); ++i) values[i] = 0.1 + 0.4 * i;
	tone::Frame frame = make_frame(W, H, values);
	tone::Options opt;
	opt.beta = 1.0;
	tone::Result r = tone::compress(frame, opt);
	TASK_CHECK(r.relative_residual <= opt.tolerance);
	// beta=1 时 log_luminance = h - mean(h)（phi 恒为 1，目标梯度即原梯度）
	std::vector<double> h;
	for (size_t i = 0; i < frame.rgb.size(); ++i)
		h.push_back(std::log(std::max(luminance(frame.rgb[i][0], frame.rgb[i][1],
			frame.rgb[i][2]), 1e-6)));
	double mean_h = 0.0;
	for (size_t i = 0; i < h.size(); ++i) mean_h += h[i];
	mean_h /= (double)h.size();
	for (size_t i = 0; i < h.size(); ++i)
		TASK_CHECK(near(r.log_luminance[i], h[i] - mean_h, 1e-7, 1e-6));
	return 0;
}

static int case_poisson_scale_invariance() {
	int W = 5, H = 3;
	std::vector<double> values((size_t)W * H);
	// 全部亮度都在 floor (1e-6) 以上
	for (size_t i = 0; i < values.size(); ++i) values[i] = 3.0 + 0.5 * i;
	tone::Frame frame = make_frame(W, H, values);
	tone::Options opt;
	opt.tolerance = 1e-9;
	tone::Result base = tone::compress(frame, opt);
	// 亮度整体乘以 10（所有 Y 都在 floor 以上）
	tone::Frame scaled = frame;
	for (size_t i = 0; i < scaled.rgb.size(); ++i)
		for (int c = 0; c < 3; ++c) scaled.rgb[i][c] *= 10.0;
	tone::Result result = tone::compress(scaled, opt);
	for (size_t i = 0; i < base.log_luminance.size(); ++i)
		TASK_CHECK(near(result.log_luminance[i], base.log_luminance[i], 1e-7, 1e-6));
	return 0;
}

static int case_poisson_unconverged() {
	int W = 4, H = 4;
	std::vector<double> values((size_t)W * H);
	for (size_t i = 0; i < values.size(); ++i)
		values[i] = 0.05 + (i % 3) * 1.0 + (i % 5) * 0.5;
	tone::Frame frame = make_frame(W, H, values);
	tone::Options opt;
	opt.tolerance = 1e-14;
	opt.max_iterations = 1;
	bool threw = false;
	try { tone::compress(frame, opt); } catch (const std::runtime_error&) { threw = true; }
	TASK_CHECK(threw);
	// 输入未被修改
	for (size_t i = 0; i < frame.rgb.size(); ++i)
		TASK_CHECK(near(frame.rgb[i][0], values[i], 1e-12, 1e-12));
	return 0;
}

static int case_poisson_invalid_arguments() {
	tone::Frame frame = make_frame(3, 2, {0.1, 0.4, 0.9, 0.2, 0.5, 1.5});
	tone::Options opt;
	bool threw;
	// 非法标量参数
	opt.alpha = 0.0; threw = false;
	try { tone::compress(frame, opt); } catch (const std::invalid_argument&) { threw = true; }
	TASK_CHECK(threw);
	opt = tone::Options(); opt.alpha = 1.5; threw = false;
	try { tone::compress(frame, opt); } catch (const std::invalid_argument&) { threw = true; }
	TASK_CHECK(threw);
	opt = tone::Options(); opt.beta = 0.0; threw = false;
	try { tone::compress(frame, opt); } catch (const std::invalid_argument&) { threw = true; }
	TASK_CHECK(threw);
	opt = tone::Options(); opt.key = 0.0; threw = false;
	try { tone::compress(frame, opt); } catch (const std::invalid_argument&) { threw = true; }
	TASK_CHECK(threw);
	opt = tone::Options(); opt.tolerance = 1.0; threw = false;
	try { tone::compress(frame, opt); } catch (const std::invalid_argument&) { threw = true; }
	TASK_CHECK(threw);
	opt = tone::Options(); opt.max_iterations = 0; threw = false;
	try { tone::compress(frame, opt); } catch (const std::invalid_argument&) { threw = true; }
	TASK_CHECK(threw);
	// 尺寸非法 / rgb 大小不符
	tone::Frame bad;
	bad.width = 0; bad.height = 3; bad.rgb.assign(3, {0, 0, 0});
	threw = false;
	try { tone::compress(bad); } catch (const std::invalid_argument&) { threw = true; }
	TASK_CHECK(threw);
	tone::Frame mismatch;
	mismatch.width = 3; mismatch.height = 2; mismatch.rgb.assign(5, {0, 0, 0});
	threw = false;
	try { tone::compress(mismatch); } catch (const std::invalid_argument&) { threw = true; }
	TASK_CHECK(threw);
	// 负分量 / 非有限分量
	tone::Frame neg = frame;
	neg.rgb[0][0] = -1.0;
	threw = false;
	try { tone::compress(neg); } catch (const std::invalid_argument&) { threw = true; }
	TASK_CHECK(threw);
	tone::Frame inf = frame;
	inf.rgb[1][1] = std::numeric_limits<double>::infinity();
	threw = false;
	try { tone::compress(inf); } catch (const std::invalid_argument&) { threw = true; }
	TASK_CHECK(threw);
	// 输入帧未被破坏
	static const double original[6] = {0.1, 0.4, 0.9, 0.2, 0.5, 1.5};
	for (size_t i = 0; i < frame.rgb.size(); ++i)
		TASK_CHECK(near(frame.rgb[i][0], original[i], 1e-12, 1e-12));
	return 0;
}

static int case_poisson_zero_mean_and_residual() {
	int W = 5, H = 4;
	std::vector<double> values((size_t)W * H);
	for (size_t i = 0; i < values.size(); ++i) values[i] = 0.02 + 0.7 * (i % 7) + 0.3 * i;
	tone::Frame frame = make_frame(W, H, values);
	tone::Options opt;
	opt.tolerance = 1e-10;
	tone::Result r = tone::compress(frame, opt);
	double mean = 0.0;
	for (size_t i = 0; i < r.log_luminance.size(); ++i) mean += r.log_luminance[i];
	mean /= (double)r.log_luminance.size();
	TASK_CHECK(std::fabs(mean) <= 1e-10);
	TASK_CHECK(r.relative_residual <= opt.tolerance);
	TASK_CHECK(r.iterations > 0);
	// 残差与独立重算一致
	std::vector<double> att = r.attenuation;
	std::vector<double> h((size_t)W * H);
	for (size_t i = 0; i < h.size(); ++i)
		h[i] = std::log(std::max(luminance(frame.rgb[i][0], frame.rgb[i][1], frame.rgb[i][2]), 1e-6));
	std::vector<double> b((size_t)W * H, 0.0);
	for (int y = 0; y < H; ++y) {
		for (int x = 0; x < W; ++x) {
			int p = y * W + x;
			if (x + 1 < W) {
				int q = p + 1;
				double G = (h[q] - h[p]) * 0.5 * (att[p] + att[q]);
				b[p] -= G; b[q] += G;
			}
			if (y + 1 < H) {
				int q = p + W;
				double G = (h[q] - h[p]) * 0.5 * (att[p] + att[q]);
				b[p] -= G; b[q] += G;
			}
		}
	}
	std::vector<double> Lx((size_t)W * H, 0.0);
	for (int y = 0; y < H; ++y) {
		for (int x = 0; x < W; ++x) {
			int p = y * W + x;
			double v = 0.0;
			int deg = 0;
			if (x > 0) { v -= r.log_luminance[p - 1]; ++deg; }
			if (x + 1 < W) { v -= r.log_luminance[p + 1]; ++deg; }
			if (y > 0) { v -= r.log_luminance[p - W]; ++deg; }
			if (y + 1 < H) { v -= r.log_luminance[p + W]; ++deg; }
			Lx[p] = v + deg * r.log_luminance[p];
		}
	}
	double num = 0.0, den = 0.0;
	for (size_t i = 0; i < Lx.size(); ++i) {
		num += (Lx[i] - b[i]) * (Lx[i] - b[i]);
		den += b[i] * b[i];
	}
	double expected = std::sqrt(num) / std::max(std::sqrt(den), 1e-15);
	TASK_CHECK(near(r.relative_residual, expected, 1e-10, 1e-6));
	return 0;
}

//=====================================================================
// 用例注册
//=====================================================================

const task_case task_cases[] = {
	{"capture", "hdr_high_colors", case_hdr_high_colors},
	{"capture", "hdr_w_perspective", case_hdr_w_and_perspective},
	{"capture", "hdr_discard_alpha", case_hdr_discard_alpha},
	{"capture", "hdr_depth_occlude", case_hdr_depth_occlude},
	{"capture", "hdr_snapshot_independent", case_hdr_snapshot_independent},
	{"capture", "hdr_state_errors", case_hdr_state_errors},
	{"capture", "hdr_wireframe_error", case_hdr_wireframe_error},
	{"capture", "hdr_default_unchanged", case_hdr_default_unchanged},
	{"pyramid", "attenuation_matches", case_pyramid_attenuation_matches},
	{"pyramid", "constant", case_pyramid_constant},
	{"pyramid", "odd_dims", case_pyramid_odd_dims},
	{"poisson", "odd_system", case_poisson_odd_system},
	{"poisson", "non_integrable", case_poisson_non_integrable},
	{"poisson", "single_row", case_poisson_single_row},
	{"poisson", "single_col", case_poisson_single_col},
	{"poisson", "one_by_one", case_poisson_1x1},
	{"poisson", "beta_one", case_poisson_beta_one},
	{"poisson", "scale_invariance", case_poisson_scale_invariance},
	{"poisson", "unconverged", case_poisson_unconverged},
	{"poisson", "zero_mean_residual", case_poisson_zero_mean_and_residual},
	{"pyramid", "invalid_arguments", case_poisson_invalid_arguments},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
