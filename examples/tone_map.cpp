//=====================================================================
//
// examples/tone_map.cpp - HDR 捕获与梯度域压缩示例
//
// 用真实几何和材质渲染一面带高光与暗纹理的墙：先捕获线性 HDR，
// 再做梯度域亮度压缩，输出 capture.ppm 与 compressed.ppm。
//
// 用法：tone_map <输出目录>
//
//=====================================================================
#include "RenderHelp.h"
#include "tone_map.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

const double PI = 3.14159265358979323846;

// 标准 sRGB 分段变换（PPM 写出时使用）
double srgb_encode(double c) {
	if (c <= 0.0) return 0.0;
	if (c >= 1.0) return 1.0;
	if (c <= 0.0031308) return 12.92 * c;
	return 1.055 * std::pow(c, 1.0 / 2.4) - 0.055;
}

bool write_ppm(const std::string& path, const tone::Frame& frame,
		bool encode_srgb) {
	FILE* fp = std::fopen(path.c_str(), "wb");
	if (!fp) return false;
	std::fprintf(fp, "P6\n%d %d\n255\n", frame.width, frame.height);
	for (size_t p = 0; p < frame.rgb.size(); ++p) {
		for (int c = 0; c < 3; ++c) {
			double v = frame.rgb[p][c];
			if (encode_srgb) v = srgb_encode(v);
			double clamped = v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
			unsigned char b = (unsigned char)(clamped * 255.0 + 0.5);
			std::fputc(b, fp);
		}
	}
	std::fclose(fp);
	return true;
}

// 暗纹理：棋盘 + 细密条带，返回约 0.05..0.16 的线性亮度系数
double wall_texture(double u, double v) {
	double checker = std::floor(u * 24.0) + std::floor(v * 24.0);
	double base = std::fmod(checker, 2.0) < 1.0 ? 0.11 : 0.055;
	// 斜向细条带，提供强光旁边可辨认的细节
	double stripe = 0.5 + 0.5 * std::sin((u * 40.0 - v * 25.0) * PI);
	return base + 0.035 * stripe;
}

} // namespace

int main(int argc, char** argv) {
	std::string out_dir = argc > 1 ? argv[1] : ".";
	if (!out_dir.empty() && out_dir.back() == '/') out_dir.pop_back();

	const int W = 400;
	const int H = 300;
	RenderHelp rh(W, H);

	// 透视相机：距墙面约 2 个单位，让墙铺满画面
	Vec3f eye_pos(0.0f, 0.0f, 1.4f);
	Vec3f eye_at(0.0f, 0.0f, 0.0f);
	Vec3f eye_up(0.0f, 1.0f, 0.0f);
	Mat4x4f mat_view = matrix_set_lookat(eye_pos, eye_at, eye_up);
	Mat4x4f mat_proj = matrix_set_perspective(PI * 0.5, (double)W / H, 0.1, 100.0);
	Mat4x4f mat_mvp = mat_view * mat_proj;

	struct { Vec3f pos; Vec2f uv; } vs_input[3];
	const int VARYING_UV = 0;

	rh.SetVertexShader([&](int index, ShaderContext& output) -> Vec4f {
		output.varying_vec2f[VARYING_UV] = vs_input[index].uv;
		Vec3f p = vs_input[index].pos;
		return Vec4f(p.x, p.y, p.z, 1.0f) * mat_mvp;
	});

	// 像素着色器：暗纹理 + 一个亮得超出显示范围的高光斑（线性峰值约 8）
	rh.SetPixelShader([&](ShaderContext& input) -> Vec4f {
		Vec2f uv = input.varying_vec2f[VARYING_UV];
		double tex = wall_texture(uv.u, uv.v);
		double dx = uv.u - 0.58;
		double dy = uv.v - 0.58;
		double spec = 8.0 * std::exp(-(dx * dx + dy * dy) * 18.0);
		// 高光边缘仍有明显梯度，旁边保留暗纹理
		double r = tex + spec * 1.00;
		double g = tex * 0.92 + spec * 0.86;
		double b = tex * 0.78 + spec * 0.70;
		return Vec4f((float)r, (float)g, (float)b, 1.0f);
	});

	// 墙面由两个三角形组成（世界空间 z = -0.6，法向 +z）
	Vec3f corners[4] = {
		Vec3f(-1.7f, -1.7f, -0.6f),
		Vec3f(1.7f, -1.7f, -0.6f),
		Vec3f(1.7f, 1.7f, -0.6f),
		Vec3f(-1.7f, 1.7f, -0.6f),
	};
	Vec2f uvs[4] = {Vec2f(0, 0), Vec2f(1, 0), Vec2f(1, 1), Vec2f(0, 1)};

	rh.BeginHDR(Vec3f(0.002f, 0.002f, 0.003f));
	int tris[2][3] = {{0, 1, 2}, {0, 2, 3}};
	for (int t = 0; t < 2; ++t) {
		for (int k = 0; k < 3; ++k) {
			vs_input[k].pos = corners[tris[t][k]];
			vs_input[k].uv = uvs[tris[t][k]];
		}
		rh.DrawPrimitive();
	}
	tone::Frame capture = rh.EndHDR();

	// 梯度域压缩
	tone::Options opt;
	opt.alpha = 0.1;
	opt.beta = 0.85;
	opt.key = 0.18;
	opt.tolerance = 1e-8;
	opt.max_iterations = 2000;
	tone::Result result = tone::compress(capture, opt);

	// capture.ppm 直接按线性值量化（高光压成白块）；
	// compressed.ppm 输出压缩后的线性颜色，写出时再做 sRGB 编码。
	std::string cap_path = out_dir + "/capture.ppm";
	std::string cmp_path = out_dir + "/compressed.ppm";
	if (!write_ppm(cap_path, capture, false)) {
		std::fprintf(stderr, "failed to write %s\n", cap_path.c_str());
		return 2;
	}
	if (!write_ppm(cmp_path, result.linear, true)) {
		std::fprintf(stderr, "failed to write %s\n", cmp_path.c_str());
		return 3;
	}

	std::printf("tone_map: captured %dx%d, residual=%.6e, iterations=%d\n",
		capture.width, capture.height, result.relative_residual,
		result.iterations);
	std::printf("wrote %s and %s\n", cap_path.c_str(), cmp_path.c_str());
	return 0;
}
