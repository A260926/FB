//=====================================================================
//
// tone_map.cpp - 梯度域 HDR 压缩示例
//
// 用真实网格几何与 Blinn-Phong 材质构造一个带强烈高光的场景：
// 远处是暗的棋盘墙面，近处是一块弯曲的网格片，高光处线性颜色远超
// 1，普通 LDR 输出会压成一整块白色。程序先用 RenderHelp 的 HDR
// 捕获保留线性浮点帧，再调用 tone::compress 做梯度域压缩，最后：
//
//   <out_dir>/capture.ppm    原始 HDR 帧经 sRGB 变换（高光处裁白）
//   <out_dir>/compressed.ppm 压缩后的线性结果经 sRGB 变换
//
// 并打印压缩迭代次数与根据实际解重算的相对残差。
//
//=====================================================================
#include "RenderHelp.h"
#include "tone_map.h"

#include <cmath>
#include <cstdio>
#include <cstdint>
#include <algorithm>
#include <string>
#include <vector>
#include <array>

namespace {

constexpr int kWidth = 120;
constexpr int kHeight = 90;
constexpr float kNear = 2.0f;
constexpr float kFar = 8.0f;
constexpr float kFocal = 1.5f;
constexpr float kPi = 3.14159265358979323846f;

// 世界坐标 -> 齐次裁剪坐标：保留真实 w，rhw=1/w 随深度变化
Vec4f project(float X, float Y, float Z) {
	Vec4f clip;
	clip.w = Z;
	clip.x = X * kFocal;
	clip.y = Y * kFocal;
	clip.z = (Z - kNear) / (kFar - kNear) * Z;
	return clip;
}

// 弯曲网格片：中央鼓起，Z 随位置变化
float surface_z(float X, float Y) {
	return 3.0f + 0.8f *
		std::cos((X / 1.3f) * kPi * 0.5f) *
		std::cos((Y / 0.9f) * kPi * 0.5f);
}

// 曲面解析法线，朝相机（-z）方向
Vec3f surface_normal(float X, float Y) {
	const float eps = 0.01f;
	float dzdx = (surface_z(X + eps, Y) - surface_z(X - eps, Y)) / (2.0f * eps);
	float dzdy = (surface_z(X, Y + eps) - surface_z(X, Y - eps)) / (2.0f * eps);
	return vector_normalize(Vec3f(dzdx, dzdy, -1.0f));
}

// 线性光 -> sRGB 分段传输函数
float linear_to_srgb(float c) {
	if (c <= 0.0031308f) return 12.92f * c;
	return 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}

// 写 P6 PPM（行序自上而下），HDR 值先夹到 [0,1] 再做 sRGB 与四舍五入
bool write_ppm(const std::string& path, const tone::Frame& frame, bool hdr) {
	FILE* fp = std::fopen(path.c_str(), "wb");
	if (!fp) return false;
	std::fprintf(fp, "P6\n%d %d\n255\n", frame.width, frame.height);
	std::vector<uint8_t> bytes((size_t)frame.width * frame.height * 3);
	for (size_t i = 0; i < frame.rgb.size(); ++i) {
		for (int k = 0; k < 3; ++k) {
			float c = (float)frame.rgb[i][k];
			if (hdr && c > 1.0f) c = 1.0f;   // 原始 HDR 直接显示时高光裁白
			float s = linear_to_srgb(c);
			int v = (int)std::floor(s * 255.0f + 0.5f);
			if (v < 0) v = 0;
			if (v > 255) v = 255;
			bytes[i * 3 + k] = (uint8_t)v;
		}
	}
	std::fwrite(bytes.data(), 1, bytes.size(), fp);
	std::fclose(fp);
	return true;
}

} // namespace

int main(int argc, char** argv) {
	if (argc < 2) {
		std::fprintf(stderr, "usage: %s <output_dir>\n", argv[0]);
		return 2;
	}
	const std::string out_dir = argv[1];

	RenderHelp rh(kWidth, kHeight);
	rh.BeginHDR(Vec3f(0.01f, 0.01f, 0.012f));

	//-------------------------------------------------------------
	// 远墙面：两个三角形铺满屏幕，暗棋盘材质
	//-------------------------------------------------------------
	struct WallV { Vec4f pos; Vec2f uv; };
	const float zw = 7.0f;
	const WallV wall[4] = {
		{project(-zw / kFocal, -zw / kFocal, zw), Vec2f(0, 0)},
		{project( zw / kFocal, -zw / kFocal, zw), Vec2f(1, 0)},
		{project( zw / kFocal,  zw / kFocal, zw), Vec2f(1, 1)},
		{project(-zw / kFocal,  zw / kFocal, zw), Vec2f(0, 1)},
	};
	static const int wall_idx[2][3] = {{0, 1, 2}, {0, 2, 3}};
	int wall_tri = 0;
	rh.SetVertexShader([&](int i, ShaderContext& out) -> Vec4f {
		const WallV& v = wall[wall_idx[wall_tri][i]];
		out.varying_vec2f[0] = v.uv;
		return v.pos;
	});
	rh.SetPixelShader([&](ShaderContext& in) -> Vec4f {
		Vec2f uv = in.varying_vec2f[0];
		int cell = (int)(uv.u * 12.0f) + (int)(uv.v * 9.0f);
		float v = (cell & 1) ? 0.10f : 0.03f;
		return Vec4f(v, v, v * 1.05f, 1.0f);
	});
	for (wall_tri = 0; wall_tri < 2; ++wall_tri)
		rh.DrawPrimitive();

	//-------------------------------------------------------------
	// 近处弯曲网格片：10x8 个四边形，每块两个三角形；
	// 材质 = 暗棋盘漫反射 + Blinn-Phong 强高光
	//-------------------------------------------------------------
	const int nx = 10, ny = 8;
	struct GridV { Vec4f pos; Vec3f normal; Vec2f uv; };
	std::vector<GridV> grid((nx + 1) * (ny + 1));
	for (int j = 0; j <= ny; ++j) {
		for (int i = 0; i <= nx; ++i) {
			float X = -1.3f + 2.6f * i / nx;
			float Y = -0.9f + 1.8f * j / ny;
			float Z = surface_z(X, Y);
			grid[j * (nx + 1) + i] = {
				project(X, Y, Z),
				surface_normal(X, Y),
				Vec2f((float)i / nx, (float)j / ny)
			};
		}
	}
	const Vec3f light_dir = vector_normalize(Vec3f(0.45f, 0.55f, -0.75f));
	int tri_index = 0;
	const int tri_count = nx * ny * 2;
	rh.SetVertexShader([&](int i, ShaderContext& out) -> Vec4f {
		int cell = tri_index / 2;
		int cx = cell % nx, cy = cell / nx;
		int corners[4] = {
			cy * (nx + 1) + cx,
			cy * (nx + 1) + cx + 1,
			(cy + 1) * (nx + 1) + cx + 1,
			(cy + 1) * (nx + 1) + cx,
		};
		int order[2][3] = {{0, 1, 2}, {0, 2, 3}};
		const GridV& v = grid[corners[order[tri_index & 1][i]]];
		out.varying_vec3f[0] = v.normal;
		out.varying_vec2f[1] = v.uv;
		return v.pos;
	});
	rh.SetPixelShader([&](ShaderContext& in) -> Vec4f {
		Vec3f n = vector_normalize(in.varying_vec3f[0]);
		Vec2f uv = in.varying_vec2f[1];
		// 暗纹理：棋盘基色
		int cell = (int)(uv.u * nx) + (int)(uv.v * ny);
		float base = (cell & 1) ? 0.14f : 0.05f;
		float diff = 0.25f + 0.75f * std::max(vector_dot(n, light_dir), 0.0f);
		// 视线方向（相机在原点）与半角向量
		Vec3f view = vector_normalize(Vec3f(0.0f, 0.0f, -1.0f));
		Vec3f half_v = vector_normalize(light_dir + view);
		float spec = std::pow(std::max(vector_dot(n, half_v), 0.0f), 48.0f) * 14.0f;
		float r = base * diff + spec;
		float g = base * diff + spec;
		float b = base * diff * 0.9f + spec * 0.95f;
		return Vec4f(r, g, b, 1.0f);
	});
	for (tri_index = 0; tri_index < tri_count; ++tri_index)
		rh.DrawPrimitive();

	tone::Frame capture = rh.EndHDR();

	double peak = 0.0;
	for (const auto& c : capture.rgb)
		peak = std::max(peak, c[0]);
	std::printf("capture: %dx%d peak_linear_r=%.3f\n",
	            capture.width, capture.height, peak);

	tone::Options options;
	tone::Result result = tone::compress(capture, options);
	std::printf("compress: iterations=%d relative_residual=%.3e\n",
	            result.iterations, result.relative_residual);

	if (!write_ppm(out_dir + "/capture.ppm", capture, true)) {
		std::fprintf(stderr, "failed to write capture.ppm\n");
		return 3;
	}
	if (!write_ppm(out_dir + "/compressed.ppm", result.linear, false)) {
		std::fprintf(stderr, "failed to write compressed.ppm\n");
		return 4;
	}
	std::printf("wrote %s/capture.ppm and %s/compressed.ppm\n",
	            out_dir.c_str(), out_dir.c_str());
	return 0;
}
