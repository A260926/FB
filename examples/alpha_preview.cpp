// Alpha cutout occlusion culling preview.
//
// Renders one full screen alpha quad whose texture is transparent on the left and opaque on the
// right, then issues two occlusion queries behind it. The query in the transparent hole must stay
// visible while the query over the solid region must be culled. The resulting P3 PPM image paints
// the visible object green, the culled object red and tints the solid alpha region dark blue.
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "MaskedOcclusionCulling.h"

using MOC = MaskedOcclusionCulling;

namespace
{
	constexpr int   kWidth = 128;
	constexpr int   kHeight = 64;
	constexpr unsigned kTexWidth = 16;
	constexpr unsigned kTexHeight = 16;
	constexpr unsigned kTexStride = kTexWidth + 5; // exercise row padding

	struct Pixel { unsigned char r, g, b; };
}

int main(int argc, char **argv)
{
	if (argc != 2)
	{
		std::fprintf(stderr, "usage: %s output.ppm\n", argv[0]);
		return 2;
	}

	// Vertical split texture: left half alpha 0 (hole), right half alpha 255 (solid), padded rows.
	std::vector<unsigned char> texture((size_t)kTexStride * kTexHeight, 0);
	for (unsigned y = 0; y < kTexHeight; ++y)
	{
		for (unsigned x = 0; x < kTexWidth; ++x)
			texture[(size_t)y * kTexStride + x] = x < kTexWidth / 2 ? 0 : 255;
	}
	MOC::AlphaTextureView texView{ texture.data(), kTexWidth, kTexHeight, kTexStride };

	// Oversized quad at clip w = 2 with normalized UVs. The quad extends past the screen edges so
	// the conservative rasterizer covers the boundary subtiles, matching the opaque baseline setup;
	// the u = 0.5 texture boundary still projects to the horizontal screen center.
	const MOC::AlphaVertex quadVerts[4] = {
		{ -1.8f, -1.8f, 0.0f, 2.0f, 0.0f, 0.0f },
		{  1.8f, -1.8f, 0.0f, 2.0f, 1.0f, 0.0f },
		{  1.8f,  1.8f, 0.0f, 2.0f, 1.0f, 1.0f },
		{ -1.8f,  1.8f, 0.0f, 2.0f, 0.0f, 1.0f },
	};
	const unsigned int quadIndices[6] = { 0, 1, 2, 0, 2, 3 };

	MOC *moc = MOC::Create(MOC::AVX2);
	if (moc == nullptr)
		moc = MOC::Create(MOC::SSE41);
	if (moc == nullptr)
		moc = MOC::Create(MOC::SSE2);
	if (moc == nullptr)
	{
		std::fprintf(stderr, "failed to create MaskedOcclusionCulling object\n");
		return 1;
	}

	moc->SetResolution(kWidth, kHeight);
	moc->SetNearClipPlane(1.0f);
	moc->ClearBuffer();
	moc->RenderTrianglesAlpha(quadVerts, quadIndices, 2, texView, 128.0f, nullptr, MOC::BACKFACE_NONE);

	// Query rectangles live behind the quad (w = 4 > 2).
	const float queryW = 4.0f;
	MOC::CullingResult leftResult = moc->TestRect(-0.75f, -0.25f, -0.25f, 0.25f, queryW);
	MOC::CullingResult rightResult = moc->TestRect(0.25f, -0.25f, 0.75f, 0.25f, queryW);

	if (leftResult != MOC::VISIBLE || rightResult != MOC::OCCLUDED)
	{
		std::fprintf(stderr, "unexpected query results: left=%d right=%d\n", (int)leftResult, (int)rightResult);
		MOC::Destroy(moc);
		return 1;
	}

	// Build the image. D3D screen mapping matches TestRect(): sx = ndcX*W/2 + W/2.
	std::vector<Pixel> image((size_t)kWidth * kHeight, Pixel{ 20, 20, 28 });
	for (int y = 0; y < kHeight; ++y)
		for (int x = 0; x < kWidth; ++x)
			if (x >= kWidth / 2)
				image[(size_t)y * kWidth + x] = Pixel{ 24, 24, 56 }; // tint solid region

	auto fillRect = [&](int x0, int y0, int x1, int y1, Pixel c)
	{
		for (int y = y0; y < y1; ++y)
			for (int x = x0; x < x1; ++x)
				image[(size_t)y * kWidth + x] = c;
	};

	// NDC [-0.75,-0.25] x [-0.25,0.25] -> pixels x[16,48), y[24,40). Visible through the hole.
	fillRect(16, 24, 48, 40, Pixel{ 0, 255, 0 });
	// NDC [0.25,0.75] x [-0.25,0.25] -> pixels x[80,112), y[24,40). Culled by the solid region.
	fillRect(80, 24, 112, 40, Pixel{ 255, 0, 0 });

	FILE *out = std::fopen(argv[1], "wb");
	if (out == nullptr)
	{
		std::fprintf(stderr, "cannot open %s\n", argv[1]);
		MOC::Destroy(moc);
		return 1;
	}
	std::fprintf(out, "P3\n%d %d\n255\n", kWidth, kHeight);
	for (int y = 0; y < kHeight; ++y)
	{
		for (int x = 0; x < kWidth; ++x)
		{
			const Pixel &p = image[(size_t)y * kWidth + x];
			std::fprintf(out, "%u %u %u ", (unsigned)p.r, (unsigned)p.g, (unsigned)p.b);
		}
		std::fputc('\n', out);
	}
	std::fclose(out);

	MOC::Destroy(moc);
	std::printf("ALPHA_PREVIEW left=VISIBLE right=OCCLUDED %s\n", argv[1]);
	return 0;
}
