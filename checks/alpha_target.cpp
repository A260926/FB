// Alpha cutout occlusion culling correctness checks.
//
// Three groups are registered with the task driver:
//   coverage    - direct rendering: hole safety, solid culling, cutoff edge cases, winding,
//                 near/screen clipping, equal depth and the opaque-equivalence / empty-texture rules
//   perspective - non-constant w, tilted surfaces and model matrices checked against an independent
//                 per-pixel perspective UV + bilinear reference implementation
//   bins        - bin/replay equivalence, tail bins, transparent front / opaque back layering and
//                 replay after the input vertices, indices and matrix have been released
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>
#include "MaskedOcclusionCulling.h"
#include "task_support/check.h"

using M = MaskedOcclusionCulling;

namespace
{
	constexpr int W = 128;
	constexpr int H = 64;

	struct Tex
	{
		unsigned w, h, stride;
		std::vector<unsigned char> px;
		explicit Tex(unsigned width, unsigned height, unsigned rowPad = 0)
			: w(width), h(height), stride(width + rowPad), px((size_t)(width + rowPad) * height, 0) {}
		M::AlphaTextureView View() const { return M::AlphaTextureView{ px.data(), w, h, stride }; }
	};

	// Independent bilinear sampler implementing exactly the documented contract.
	float RefSample(const M::AlphaTextureView &t, float u, float v)
	{
		if (u < 0.0f) u = 0.0f; if (u > 1.0f) u = 1.0f;
		if (v < 0.0f) v = 0.0f; if (v > 1.0f) v = 1.0f;
		float fx = u * (float)(t.mWidth - 1);
		float fy = v * (float)(t.mHeight - 1);
		int x0 = (int)fx, y0 = (int)fy;
		if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
		float tx = fx - (float)x0, ty = fy - (float)y0;
		int x1 = x0 + 1; if (x1 >= (int)t.mWidth)  x1 = (int)t.mWidth - 1;
		int y1 = y0 + 1; if (y1 >= (int)t.mHeight) y1 = (int)t.mHeight - 1;
		const unsigned char *r0 = t.mPixels + (size_t)y0 * t.mStrideBytes;
		const unsigned char *r1 = t.mPixels + (size_t)y1 * t.mStrideBytes;
		float top = (float)r0[x0] * (1.0f - tx) + (float)r0[x1] * tx;
		float bot = (float)r1[x0] * (1.0f - tx) + (float)r1[x1] * tx;
		return top * (1.0f - ty) + bot * ty;
	}

	// Reference plane fit in absolute screen coordinates for one perspective attribute.
	struct AttrPlane { float a, dx, dy; };
	AttrPlane FitPlane(const float sx[3], const float sy[3], const float val[3])
	{
		float dx1 = sx[1] - sx[0], dy1 = sy[1] - sy[0];
		float dx2 = sx[2] - sx[0], dy2 = sy[2] - sy[0];
		float inv = 1.0f / (dx1 * dy2 - dy1 * dx2);
		float d1 = val[1] - val[0], d2 = val[2] - val[0];
		AttrPlane p;
		p.dx = (d1 * dy2 - dy1 * d2) * inv;
		p.dy = (dx1 * d2 - d1 * dx2) * inv;
		p.a = val[0] - p.dx * sx[0] - p.dy * sy[0];
		return p;
	}

	struct RefVertex { float x, y, w, u, v; };

	// Independent software rasterizer of one alpha triangle. Produces the exact set of pixel
	// centers covered by the MOC edge rules (conservative half-open test is unnecessary: we only
	// need a superset check, so use the standard top-left style test on pixel centers) together
	// with the perspective correct sampled alpha and the depth 1/w.
	struct RefPixel { float depth; bool covered; bool alphaPass; };

	std::vector<RefPixel> RefRaster(const RefVertex cv[3], const M::AlphaTextureView &tex, float cutoff)
	{
		std::vector<RefPixel> img((size_t)W * H);
		// Project to D3D screen coordinates matching the library (y down).
		float sx[3], sy[3], sz[3], uw[3], vw[3], iw[3];
		for (int i = 0; i < 3; ++i)
		{
			float rcp = 1.0f / cv[i].w;
			sx[i] = cv[i].x * rcp * (W * 0.5f) + (W * 0.5f);
			sy[i] = -cv[i].y * rcp * (H * 0.5f) + (H * 0.5f);
			sz[i] = rcp;
			uw[i] = cv[i].u * rcp;
			vw[i] = cv[i].v * rcp;
			iw[i] = rcp;
		}
		AttrPlane pu = FitPlane(sx, sy, uw);
		AttrPlane pv = FitPlane(sx, sy, vw);
		AttrPlane pi = FitPlane(sx, sy, iw);
		AttrPlane pz = FitPlane(sx, sy, sz);

		float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[0] - sx[2]) * (sy[0] - sy[1]);
		for (int py = 0; py < H; ++py)
		{
			for (int px = 0; px < W; ++px)
			{
				// Sample at pixel center; the library coverage is a superset around edges and the
				// checks only require safety of reported occlusion, never exact edge equality.
				float qx = (float)px + 0.5f, qy = (float)py + 0.5f;
				float w0 = ((sx[1] - qx) * (sy[2] - qy) - (sx[2] - qx) * (sy[1] - qy)) / area;
				float w1 = ((sx[2] - qx) * (sy[0] - qy) - (sx[0] - qx) * (sy[2] - qy)) / area;
				float w2 = 1.0f - w0 - w1;
				const float eps = -1e-4f;
				if (w0 < eps || w1 < eps || w2 < eps)
					continue;
				float gIW = pi.a + pi.dx * qx + pi.dy * qy;
				float gUW = pu.a + pu.dx * qx + pu.dy * qy;
				float gVW = pv.a + pv.dx * qx + pv.dy * qy;
				float inv = 1.0f / gIW;
				float u = gUW * inv, v = gVW * inv;
				RefPixel &rp = img[(size_t)py * W + px];
				rp.covered = true;
				rp.depth = pz.a + pz.dx * qx + pz.dy * qy;
				rp.alphaPass = RefSample(tex, u, v) >= cutoff;
			}
		}
		return img;
	}

	// Central 4x4 transparent hole inside a 12x12 texture (with row padding), solid border all
	// around, plus a graded strip so the bilinear threshold boundary crosses texel interiors.
	Tex MakeHoleTexture()
	{
		Tex t(12, 12, 3);
		for (unsigned y = 0; y < t.h; ++y)
			for (unsigned x = 0; x < t.w; ++x)
			{
				unsigned char a;
				if (x >= 4 && x <= 7 && y >= 4 && y <= 7)
					a = 0;                                   // central transparent hole
				else if (x < 2)
					a = (unsigned char)(20 * y);              // gradient strip for cutoff equality
				else
					a = 255;                                  // solid border
				t.px[(size_t)y * t.stride + x] = a;
			}
		return t;
	}

	M *MakeMoc(M::Implementation impl)
	{
		M *m = M::Create(impl);
		if (m == nullptr) return nullptr;
		m->SetResolution(W, H);
		m->SetNearClipPlane(1.0f);
		m->ClearBuffer();
		return m;
	}

	// Oversized quad at the given w mapping the texture across the surface. It extends past the
	// screen edges so conservative coverage reaches the boundary subtiles (see the opaque baseline).
	void FullScreenQuad(std::vector<M::AlphaVertex> &v, std::vector<unsigned> &ix, float w)
	{
		v = {
			{ -1.8f, -1.8f, 0.0f, w, 0.0f, 0.0f },
			{  1.8f, -1.8f, 0.0f, w, 1.0f, 0.0f },
			{  1.8f,  1.8f, 0.0f, w, 1.0f, 1.0f },
			{ -1.8f,  1.8f, 0.0f, w, 0.0f, 1.0f },
		};
		ix = { 0, 1, 2, 0, 2, 3 };
	}

	// Every TestRect that the library claims OCCLUDED must be backed by alpha passing reference
	// pixels at nearer-or-equal depth. We approximate the conservative requirement by checking that
	// no claimed-occluded rectangle center lands on a known transparent reference pixel (which would
	// be an illegal false occlusion).
	void CheckHoleSafety(M *m, const RefVertex cv[3], const M::AlphaTextureView &tex, float cutoff, int &ok)
	{
		std::vector<RefPixel> ref = RefRaster(cv, tex, cutoff);
		// Probe a grid of rectangles, each well inside one 8x4 subtile region.
		for (int ny = 0; ny < H; ny += 4)
		{
			for (int nx = 0; nx < W; nx += 8)
			{
				float ndcX0 = ((float)nx - W * 0.5f) / (W * 0.5f);
				float ndcX1 = ((float)(nx + 6) - W * 0.5f) / (W * 0.5f);
				float ndcY0 = -((float)(ny + 3) - H * 0.5f) / (H * 0.5f);
				float ndcY1 = -((float)ny - H * 0.5f) / (H * 0.5f);
				float queryW = 4.0f;
				M::CullingResult r = m->TestRect(ndcX0, ndcY0, ndcX1, ndcY1, queryW);
				if (r == M::OCCLUDED)
				{
					// The covered, alpha-rejecting reference pixels under this probe must not be the
					// reason for occlusion: at least one covered reference pixel here must pass.
					bool passSeen = false, anyCovered = false;
					for (int yy = ny; yy < ny + 4 && yy < H; ++yy)
						for (int xx = nx; xx < nx + 8 && xx < W; ++xx)
						{
							RefPixel &rp = ref[(size_t)yy * W + xx];
							if (!rp.covered) continue;
							anyCovered = true;
							if (rp.alphaPass) passSeen = true;
						}
					if (!anyCovered || passSeen) ok = 1; else ok = 0;
				}
			}
		}
	}

	// Find an 8x4 subtile whose covered reference pixels all pass the alpha test, away from the
	// screen borders, and return the matching interior NDC rectangle. TestRect only reports
	// OCCLUDED when every subtile it visits is fully occluded, so this is a safe place to assert
	// that solid alpha regions really do cull objects behind them.
	bool FindSolidQuery(const std::vector<RefPixel> &ref, float &x0, float &y0, float &x1, float &y1)
	{
		for (int ny = 8; ny + 4 <= H - 8; ny += 4)
			for (int nx = 8; nx + 8 <= W - 8; nx += 8)
			{
				bool allCovered = true, allPass = true;
				for (int yy = ny; yy < ny + 4; ++yy)
					for (int xx = nx; xx < nx + 8; ++xx)
					{
						const RefPixel &rp = ref[(size_t)yy * W + xx];
						if (!rp.covered) allCovered = false;
						if (!rp.alphaPass) allPass = false;
					}
				if (allCovered && allPass)
				{
					x0 = ((float)nx - W * 0.5f) / (W * 0.5f);
					x1 = ((float)(nx + 7) - W * 0.5f) / (W * 0.5f);
					y1 = -((float)ny - H * 0.5f) / (H * 0.5f);
					y0 = -((float)(ny + 3) - H * 0.5f) / (H * 0.5f);
					return true;
				}
			}
		return false;
	}

	// Returns 0 if the library correctly occludes a query placed on a fully solid reference subtile.
	int CheckSolidCulls(M *m, const std::vector<RefPixel> &ref, float queryW)
	{
		float sx0, sy0, sx1, sy1;
		if (!FindSolidQuery(ref, sx0, sy0, sx1, sy1)) return 0;
		return m->TestRect(sx0, sy0, sx1, sy1, queryW) == M::OCCLUDED ? 0 : 1;
	}
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// coverage group
/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

static int coverage_hole_and_solid()
{
	for (M::Implementation impl : { M::SSE2, M::SSE41, M::AVX2 })
	{
		Tex tex = MakeHoleTexture();
		M *m = MakeMoc(impl);
		if (m == nullptr) return 0;
		std::vector<M::AlphaVertex> v; std::vector<unsigned> ix;
		FullScreenQuad(v, ix, 2.0f);
		m->RenderTrianglesAlpha(v.data(), ix.data(), 2, tex.View(), 128.0f, nullptr, M::BACKFACE_NONE);

		// A reference-derived fully solid subtile must cull; the central hole must stay visible.
		RefVertex cv[3] = {
			{ v[0].x, v[0].y, v[0].w, v[0].u, v[0].v },
			{ v[1].x, v[1].y, v[1].w, v[1].u, v[1].v },
			{ v[2].x, v[2].y, v[2].w, v[2].u, v[2].v },
		};
		std::vector<RefPixel> ref = RefRaster(cv, tex.View(), 128.0f);
		TASK_CHECK(CheckSolidCulls(m, ref, 4.0f) == 0);
		TASK_CHECK(m->TestRect(-0.20f, -0.20f, 0.20f, 0.20f, 4.0f) == M::VISIBLE);
		M::Destroy(m);
	}
	return 0;
}

static int coverage_full_opaque_matches_opaque_path()
{
	Tex solid(8, 8);
	for (auto &b : solid.px) b = 255;

	for (M::Implementation impl : { M::SSE2, M::SSE41, M::AVX2 })
	{
		M *a = MakeMoc(impl), *b = MakeMoc(impl);
		if (a == nullptr || b == nullptr) return 0;
		std::vector<float> v = {
			-1.8f, -1.8f, 0, 2,  1.8f, -1.8f, 0, 2,  1.8f, 1.8f, 0, 2,  -1.8f, 1.8f, 0, 2 };
		unsigned ix[6] = { 0, 1, 2, 0, 2, 3 };
		a->RenderTriangles(v.data(), ix, 2, nullptr, M::BACKFACE_NONE);

		std::vector<M::AlphaVertex> av(4);
		for (int i = 0; i < 4; ++i)
			av[i] = { v[i * 4], v[i * 4 + 1], v[i * 4 + 2], v[i * 4 + 3],
			           (i == 0 || i == 3) ? 0.0f : 1.0f,
			           (i < 2) ? 0.0f : 1.0f };
		b->RenderTrianglesAlpha(av.data(), ix, 2, solid.View(), 128.0f, nullptr, M::BACKFACE_NONE);

		for (int gy = -8; gy <= 8; gy += 4)
			for (int gx = -8; gx <= 8; gx += 4)
			{
				float x0 = gx * 0.08f, x1 = x0 + 0.12f;
				float y0 = gy * 0.08f, y1 = y0 + 0.12f;
				TASK_CHECK(a->TestRect(x0, y0, x1, y1, 4.0f) ==
				           b->TestRect(x0, y0, x1, y1, 4.0f));
			}

		// All-255 alpha must produce a byte-for-byte identical per-pixel depth visualization.
		std::vector<float> za((size_t)W * H), zb((size_t)W * H);
		a->ComputePixelDepthBuffer(za.data(), false);
		b->ComputePixelDepthBuffer(zb.data(), false);
		for (size_t i = 0; i < za.size(); ++i) TASK_CHECK(za[i] == zb[i]);

		M::Destroy(a); M::Destroy(b);
	}
	return 0;
}

static int coverage_empty_texture_leaves_no_occlusion()
{
	Tex empty(8, 8, 2); // all zeros
	for (M::Implementation impl : { M::SSE2, M::SSE41, M::AVX2 })
	{
		M *m = MakeMoc(impl);
		if (m == nullptr) return 0;
		std::vector<M::AlphaVertex> v; std::vector<unsigned> ix;
		FullScreenQuad(v, ix, 2.0f);
		m->RenderTrianglesAlpha(v.data(), ix.data(), 2, empty.View(), 1.0f, nullptr, M::BACKFACE_NONE);
		for (float g : { -0.8f, -0.3f, 0.2f, 0.6f })
			TASK_CHECK(m->TestRect(g, g, g + 0.1f, g + 0.1f, 4.0f) == M::VISIBLE);
		// Pixel depth buffer must contain no occluder writes (only clear values).
		std::vector<float> z((size_t)W * H);
		m->ComputePixelDepthBuffer(z.data(), false);
		for (float d : z) TASK_CHECK(!(d > 0.0f));
		M::Destroy(m);
	}
	return 0;
}

static int coverage_cutoff_equality_and_later_fill()
{
	// A texture whose sampled value along the quad center equals the cutoff exactly.
	Tex t(4, 4);
	for (auto &b : t.px) b = 100;
	for (M::Implementation impl : { M::SSE2, M::SSE41, M::AVX2 })
	{
		M *m = MakeMoc(impl);
		if (m == nullptr) return 0;
		std::vector<M::AlphaVertex> v; std::vector<unsigned> ix;
		FullScreenQuad(v, ix, 2.0f);
		// sampled value 100 == cutoff 100 must pass (>=), so it occludes.
		m->RenderTrianglesAlpha(v.data(), ix.data(), 2, t.View(), 100.0f, nullptr, M::BACKFACE_NONE);
		TASK_CHECK(m->TestRect(-0.2f, -0.2f, 0.2f, 0.2f, 4.0f) == M::OCCLUDED);

		// A strictly higher cutoff rejects everything and must not add occlusion.
		m->ClearBuffer();
		m->RenderTrianglesAlpha(v.data(), ix.data(), 2, t.View(), 101.0f, nullptr, M::BACKFACE_NONE);
		TASK_CHECK(m->TestRect(-0.2f, -0.2f, 0.2f, 0.2f, 4.0f) == M::VISIBLE);

		// Rejected holes can be filled by a later ordinary opaque occluder.
		{
			std::vector<float> op = {
				-1.8f, -1.8f, 0, 3,  1.8f, -1.8f, 0, 3,  1.8f, 1.8f, 0, 3,  -1.8f, 1.8f, 0, 3 };
			unsigned oix[6] = { 0, 1, 2, 0, 2, 3 };
			m->RenderTriangles(op.data(), oix, 2, nullptr, M::BACKFACE_NONE);
		}
		TASK_CHECK(m->TestRect(-0.2f, -0.2f, 0.2f, 0.2f, 4.0f) == M::OCCLUDED);
		M::Destroy(m);
	}
	return 0;
}

static int coverage_backface_winding()
{
	Tex tex = MakeHoleTexture();
	for (M::Implementation impl : { M::SSE2, M::SSE41, M::AVX2 })
	{
		M *m = MakeMoc(impl);
		if (m == nullptr) return 0;
		std::vector<M::AlphaVertex> v; std::vector<unsigned> ix;
		FullScreenQuad(v, ix, 2.0f);
		// This quad is clockwise in the D3D screen convention. CCW culling rejects it, so nothing is
		// written and the query stays visible; the render call itself reports VIEW_CULLED.
		M::CullingResult rr = m->RenderTrianglesAlpha(v.data(), ix.data(), 2, tex.View(), 128.0f, nullptr, M::BACKFACE_CCW);
		TASK_CHECK(rr == M::VIEW_CULLED);
		TASK_CHECK(m->TestRect(-0.2f, -0.2f, 0.2f, 0.2f, 4.0f) == M::VISIBLE);
		// CW culling accepts it and the solid region occludes.
		m->ClearBuffer();
		rr = m->RenderTrianglesAlpha(v.data(), ix.data(), 2, tex.View(), 128.0f, nullptr, M::BACKFACE_CW);
		TASK_CHECK(rr == M::VISIBLE);
		RefVertex cv[3] = {
			{ v[0].x, v[0].y, v[0].w, v[0].u, v[0].v },
			{ v[1].x, v[1].y, v[1].w, v[1].u, v[1].v },
			{ v[2].x, v[2].y, v[2].w, v[2].u, v[2].v },
		};
		std::vector<RefPixel> ref = RefRaster(cv, tex.View(), 128.0f);
		TASK_CHECK(CheckSolidCulls(m, ref, 4.0f) == 0);
		M::Destroy(m);
	}
	return 0;
}

static int coverage_equal_depth_visible()
{
	Tex solid(4, 4);
	for (auto &b : solid.px) b = 255;
	for (M::Implementation impl : { M::SSE2, M::SSE41, M::AVX2 })
	{
		M *m = MakeMoc(impl);
		if (m == nullptr) return 0;
		std::vector<M::AlphaVertex> v; std::vector<unsigned> ix;
		FullScreenQuad(v, ix, 2.0f);
		m->RenderTrianglesAlpha(v.data(), ix.data(), 2, solid.View(), 128.0f, nullptr, M::BACKFACE_NONE);
		// Equal w (2.0) to the occluder must remain visible, matching the GREATER_EQUAL rule.
		TASK_CHECK(m->TestRect(-0.2f, -0.2f, 0.2f, 0.2f, 2.0f) == M::VISIBLE);
		TASK_CHECK(m->TestRect(-0.2f, -0.2f, 0.2f, 0.2f, 1.5f) == M::VISIBLE);
		M::Destroy(m);
	}
	return 0;
}

static int coverage_near_and_side_clipping()
{
	Tex tex = MakeHoleTexture();
	for (M::Implementation impl : { M::SSE2, M::SSE41, M::AVX2 })
	{
		M *m = MakeMoc(impl);
		if (m == nullptr) return 0;
		// Triangle straddling the near plane (w < nearDist) and both side planes, asymmetric.
		M::AlphaVertex v[3] = {
			{ -2.5f, -1.2f, 0.0f, 0.5f, 0.0f, 0.0f },
			{  2.5f, -1.2f, 0.0f, 3.5f, 1.0f, 0.0f },
			{  0.6f,  1.4f, 0.0f, 3.0f, 0.7f, 1.0f },
		};
		unsigned ix[3] = { 0, 1, 2 };
		m->RenderTrianglesAlpha(v, ix, 1, tex.View(), 128.0f, nullptr, M::BACKFACE_NONE, M::CLIP_PLANE_ALL);

		RefVertex cv[3] = {
			{ v[0].x, v[0].y, v[0].w, v[0].u, v[0].v },
			{ v[1].x, v[1].y, v[1].w, v[1].u, v[1].v },
			{ v[2].x, v[2].y, v[2].w, v[2].u, v[2].v },
		};
		int holeOk = 1;
		CheckHoleSafety(m, cv, tex.View(), 128.0f, holeOk);
		TASK_CHECK(holeOk);
		M::Destroy(m);
		}
		return 0;
	}

static int perspective_tilted_nonconstant_w()
{
	Tex tex = MakeHoleTexture();
	for (M::Implementation impl : { M::SSE2, M::SSE41, M::AVX2 })
	{
		M *m = MakeMoc(impl);
		if (m == nullptr) return 0;
		// Strongly non-constant w across a tilted quad.
		M::AlphaVertex v[4] = {
			{ -1.4f, -1.0f, 0.0f, 1.5f, 0.0f, 0.0f },
			{  1.4f, -1.0f, 0.0f, 6.0f, 1.0f, 0.0f },
			{  1.4f,  1.0f, 0.0f, 6.0f, 1.0f, 1.0f },
			{ -1.4f,  1.0f, 0.0f, 1.5f, 0.0f, 1.0f },
		};
		unsigned ix[6] = { 0, 1, 2, 0, 2, 3 };
		m->RenderTrianglesAlpha(v, ix, 2, tex.View(), 128.0f, nullptr, M::BACKFACE_NONE);
		RefVertex cv[3] = {
			{ v[0].x, v[0].y, v[0].w, v[0].u, v[0].v },
			{ v[1].x, v[1].y, v[1].w, v[1].u, v[1].v },
			{ v[2].x, v[2].y, v[2].w, v[2].u, v[2].v },
		};
		int holeOk = 1;
		CheckHoleSafety(m, cv, tex.View(), 128.0f, holeOk);
		TASK_CHECK(holeOk);
		// Solid regions must still cull an object behind the tilted surface.
		std::vector<RefPixel> ref = RefRaster(cv, tex.View(), 128.0f);
		TASK_CHECK(CheckSolidCulls(m, ref, 8.0f) == 0);
		M::Destroy(m);
	}
	return 0;
}

static int perspective_model_matrix()
{
	Tex tex = MakeHoleTexture();
	// Row major (DirectX style) modelToClip matrix that scales x/y and folds the input w into the
	// output w, so the perspective attributes must be derived from the transformed w.
	float mtx[16] = {
		1.2f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.1f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
		0.0f, 0.0f, 0.5f, 1.0f,
	};
	for (M::Implementation impl : { M::SSE2, M::SSE41, M::AVX2 })
	{
		M *m = MakeMoc(impl);
		if (m == nullptr) return 0;
		if (m == nullptr) return 0;
		M::AlphaVertex v[4] = {
			{ -0.9f, -0.9f, 0.0f, 2.0f, 0.0f, 0.0f },
			{  0.9f, -0.9f, 0.0f, 3.0f, 1.0f, 0.0f },
			{  0.9f,  0.9f, 0.0f, 3.0f, 1.0f, 1.0f },
			{ -0.9f,  0.9f, 0.0f, 2.0f, 0.0f, 1.0f },
		};
		unsigned ix[6] = { 0, 1, 2, 0, 2, 3 };
		m->RenderTrianglesAlpha(v, ix, 2, tex.View(), 128.0f, mtx, M::BACKFACE_NONE);

		// Reference uses the transformed clip positions (UVs stay on the original vertices).
		auto xform = [&](const M::AlphaVertex &s) -> RefVertex {
			RefVertex r;
			r.x = mtx[0] * s.x + mtx[4] * s.y + mtx[8]  * s.w + mtx[12];
			r.y = mtx[1] * s.x + mtx[5] * s.y + mtx[9]  * s.w + mtx[13];
			r.w = mtx[3] * s.x + mtx[7] * s.y + mtx[11] * s.w + mtx[15];
			r.u = s.u; r.v = s.v;
			return r;
		};
		RefVertex cv[3] = { xform(v[0]), xform(v[1]), xform(v[2]) };
		int holeOk = 1;
		CheckHoleSafety(m, cv, tex.View(), 128.0f, holeOk);
		TASK_CHECK(holeOk);
		M::Destroy(m);
	}
	return 0;
}

static int perspective_uv_clamp_and_padding()
{
	// UVs exceed [0,1] on purpose and rows carry padding filled with a deliberately wrong solid
	// value, so ignoring the stride would create spurious occluder pixels.
	Tex tex(6, 6, 4);
	for (unsigned y = 0; y < tex.h; ++y)
		for (unsigned x = 0; x < tex.stride; ++x)
		{
			if (x >= tex.w)
				tex.px[(size_t)y * tex.stride + x] = 200;  // padding: would wrongly pass if stride ignored
			else
				tex.px[(size_t)y * tex.stride + x] = (x == 0 || y == 0) ? 255 : 0;
		}

	for (M::Implementation impl : { M::SSE2, M::SSE41, M::AVX2 })
	{
		M *m = MakeMoc(impl);
		if (m == nullptr) return 0;
		M::AlphaVertex v[4] = {
			{ -1.4f, -1.4f, 0.0f, 2.0f, -0.5f, -0.5f },
			{  1.4f, -1.4f, 0.0f, 2.0f,  1.5f, -0.5f },
			{  1.4f,  1.4f, 0.0f, 2.0f,  1.5f,  1.5f },
			{ -1.4f,  1.4f, 0.0f, 2.0f, -0.5f,  1.5f },
		};
		unsigned ix[6] = { 0, 1, 2, 0, 2, 3 };
		m->RenderTrianglesAlpha(v, ix, 2, tex.View(), 128.0f, nullptr, M::BACKFACE_NONE);

		RefVertex cv[3] = {
			{ v[0].x, v[0].y, v[0].w, v[0].u, v[0].v },
			{ v[1].x, v[1].y, v[1].w, v[1].u, v[1].v },
			{ v[2].x, v[2].y, v[2].w, v[2].u, v[2].v },
		};
		std::vector<RefPixel> ref = RefRaster(cv, tex.View(), 128.0f);

		// Every per-pixel write the library made at a pixel the independent reference also covers
		// must be an alpha passing reference pixel. Pixels only covered by the library's
		// conservative edge rules are outside the reference triangle and therefore not compared.
		std::vector<float> z((size_t)W * H);
		m->ComputePixelDepthBuffer(z.data(), false);
		int libWrites = 0, refPass = 0, sharedCovered = 0;
		for (size_t p = 0; p < z.size(); ++p)
		{
			if (ref[p].alphaPass) ++refPass;
			if (z[p] > 0.0f)
			{
				++libWrites;
				if (ref[p].covered)
				{
					++sharedCovered;
					TASK_CHECK(ref[p].alphaPass);
				}
			}
		}
		TASK_CHECK(libWrites > 0 && refPass > 0 && sharedCovered > 0);
		// The thin clamped borders are hard to cover exactly at edges; require most of the
		// reference solid area to have been written, proving clamping really reaches the borders.
		TASK_CHECK(sharedCovered * 4 >= refPass * 3);
		// The interior samples interior texels (value 0/200 < 255 cutoff) and stays visible.
		TASK_CHECK(m->TestRect(-0.15f, -0.15f, 0.15f, 0.15f, 4.0f) == M::VISIBLE);
		M::Destroy(m);
	}
	return 0;
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// bins group
/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

namespace
{
	// Render the same scene directly and through binning on two fresh objects, then compare query
	// results across a rectangle grid and the full per-pixel depth visualization. Vectors are taken
	// by value so the release case can free them before replay.
	int CompareDirectVsBinned(M::Implementation impl, std::vector<M::AlphaVertex> v,
	                           std::vector<unsigned> ix, const M::AlphaTextureView &tex,
	                           float cutoff, unsigned nBinsW, unsigned nBinsH, bool releaseInput)
	{
		M *direct = MakeMoc(impl);
		M *binned = MakeMoc(impl);
		if (direct == nullptr || binned == nullptr) return 0;

		direct->RenderTrianglesAlpha(v.data(), ix.data(), (int)(ix.size() / 3), tex, cutoff, nullptr, M::BACKFACE_NONE);

		std::vector<M::AlphaTriList> lists(nBinsW * nBinsH);
		binned->BinTrianglesAlpha(v.data(), ix.data(), (int)(ix.size() / 3), lists.data(), nBinsW, nBinsH,
		                          tex, cutoff, nullptr, M::BACKFACE_NONE, M::CLIP_PLANE_ALL);

		unsigned bw, bh;
		binned->ComputeBinWidthHeight(nBinsW, nBinsH, bw, bh);

		if (releaseInput)
		{
			// After binning the input vertices/indices must no longer be needed. Free them and force
			// the underlying allocations to be returned before any replay happens.
			std::vector<M::AlphaVertex>().swap(v);
			std::vector<unsigned>().swap(ix);
			if (!(v.empty() && ix.empty())) return 0;
		}

		bool anyTri = false;
		for (unsigned y = 0; y < nBinsH; ++y)
			for (unsigned x = 0; x < nBinsW; ++x)
			{
				M::ScissorRect clip((int)(x * bw), (int)(y * bh),
				                    x == nBinsW - 1 ? W : (int)((x + 1) * bw),
				                    y == nBinsH - 1 ? H : (int)((y + 1) * bh));
				if (!lists[y * nBinsW + x].mTris.empty()) anyTri = true;
				binned->RenderAlphaTrilist(lists[y * nBinsW + x], &clip);
			}
		TASK_CHECK(anyTri);

		for (float gy = -0.8f; gy <= 0.7f; gy += 0.16f)
			for (float gx = -0.8f; gx <= 0.7f; gx += 0.16f)
			{
				M::CullingResult a = direct->TestRect(gx, gy, gx + 0.10f, gy + 0.10f, 4.0f);
				M::CullingResult b = binned->TestRect(gx, gy, gx + 0.10f, gy + 0.10f, 4.0f);
				TASK_CHECK(a == b);
			}

		std::vector<float> za((size_t)W * H), zb((size_t)W * H);
		direct->ComputePixelDepthBuffer(za.data(), false);
		binned->ComputePixelDepthBuffer(zb.data(), false);
		for (size_t i = 0; i < za.size(); ++i) TASK_CHECK(za[i] == zb[i]);

		M::Destroy(direct); M::Destroy(binned);
		return 0;
	}

	std::vector<M::AlphaVertex> MakeGridQuads(std::vector<unsigned> &ixOut)
	{
		// Several smaller quads spread across bins, including the tail bin, with varied w.
		std::vector<M::AlphaVertex> all;
		auto addQuad = [&](float x0, float y0, float x1, float y1, float w0, float w1)
		{
			unsigned base = (unsigned)all.size();
			all.push_back({ x0, y0, 0, w0, 0, 0 });
			all.push_back({ x1, y0, 0, w1, 1, 0 });
			all.push_back({ x1, y1, 0, w1, 1, 1 });
			all.push_back({ x0, y1, 0, w0, 0, 1 });
			unsigned q[6] = { base, base + 1, base + 2, base, base + 2, base + 3 };
			for (unsigned k : q) ixOut.push_back(k);
		};
		addQuad(-0.95f, -0.90f, -0.35f, -0.30f, 2.0f, 3.0f);
		addQuad(-0.20f, -0.20f,  0.25f,  0.30f, 2.2f, 4.0f);
		addQuad( 0.45f,  0.35f,  0.95f,  0.90f, 2.5f, 5.0f);
		addQuad( 0.30f, -0.95f,  0.95f, -0.45f, 3.0f, 3.0f);
		return all;
	}
}

static int bins_direct_equivalence_cross_and_tail()
{
	Tex tex = MakeHoleTexture();
	std::vector<unsigned> ix;
	std::vector<M::AlphaVertex> v = MakeGridQuads(ix);
	for (M::Implementation impl : { M::SSE2, M::SSE41, M::AVX2 })
	{
		// 3x2 bins leaves a non-multiple tail bin since 128/3 and 64/2 are not tile aligned edges.
		TASK_CHECK(CompareDirectVsBinned(impl, v, ix, tex.View(), 128.0f, 3, 2, false) == 0);
	}
	return 0;
}

static int bins_transparent_front_opaque_back()
{
	Tex hole = MakeHoleTexture();
	Tex solid(8, 8);
	for (auto &b : solid.px) b = 255;

	for (M::Implementation impl : { M::SSE2, M::SSE41, M::AVX2 })
	{
		M *m = MakeMoc(impl);
		if (m == nullptr) return 0;
		std::vector<M::AlphaVertex> front; std::vector<unsigned> fix;
		FullScreenQuad(front, fix, 2.0f);
		// Back opaque occluder at larger w (farther), rendered second.
		std::vector<M::AlphaVertex> backV; std::vector<unsigned> bix;
		FullScreenQuad(backV, bix, 5.0f);

		std::vector<M::AlphaTriList> lists(4);
		m->BinTrianglesAlpha(front.data(), fix.data(), 2, lists.data(), 2, 2, hole.View(), 128.0f, nullptr, M::BACKFACE_NONE);
		m->BinTrianglesAlpha(backV.data(), bix.data(), 2, lists.data(), 2, 2, solid.View(), 128.0f, nullptr, M::BACKFACE_NONE);

		unsigned bw, bh; m->ComputeBinWidthHeight(2, 2, bw, bh);
		for (unsigned y = 0; y < 2; ++y)
			for (unsigned x = 0; x < 2; ++x)
			{
				M::ScissorRect clip((int)(x * bw), (int)(y * bh),
				                    x == 1 ? W : (int)((x + 1) * bw),
				                    y == 1 ? H : (int)((y + 1) * bh));
				m->RenderAlphaTrilist(lists[y * 2 + x], &clip);
			}

		// Where the front texture has a hole, the back solid occluder still culls objects behind it.
		TASK_CHECK(m->TestRect(-0.15f, -0.15f, 0.15f, 0.15f, 8.0f) == M::OCCLUDED);
		// But an object in front of both stays visible everywhere.
		TASK_CHECK(m->TestRect(-0.15f, -0.15f, 0.15f, 0.15f, 1.5f) == M::VISIBLE);
		M::Destroy(m);
	}
	return 0;
}

static int bins_replay_after_input_release()
{
	Tex tex = MakeHoleTexture();
	for (M::Implementation impl : { M::SSE2, M::SSE41, M::AVX2 })
	{
		std::vector<unsigned> ix;
		std::vector<M::AlphaVertex> v = MakeGridQuads(ix);
		// releaseInput=true frees v and ix inside the helper before replay; the texture stays alive.
		TASK_CHECK(CompareDirectVsBinned(impl, v, ix, tex.View(), 128.0f, 2, 2, true) == 0);
	}
	return 0;
}

static int bins_clear_and_resolution()
{
	Tex solid(8, 8);
	for (auto &b : solid.px) b = 255;
	for (M::Implementation impl : { M::SSE2, M::SSE41, M::AVX2 })
	{
		M *m = MakeMoc(impl);
		if (m == nullptr) return 0;
		std::vector<M::AlphaTriList> lists(2);
		std::vector<M::AlphaVertex> v; std::vector<unsigned> ix;
		FullScreenQuad(v, ix, 2.0f);
		m->BinTrianglesAlpha(v.data(), ix.data(), 2, lists.data(), 2, 1, solid.View(), 128.0f, nullptr, M::BACKFACE_NONE);

		unsigned bw, bh; m->ComputeBinWidthHeight(2, 1, bw, bh);
		M::ScissorRect c0(0, 0, (int)bw, H), c1((int)bw, 0, W, H);
		m->RenderAlphaTrilist(lists[0], &c0);
		TASK_CHECK(m->TestRect(-0.8f, -0.2f, -0.6f, 0.2f, 4.0f) == M::OCCLUDED);
		// ClearBuffer must remove all alpha occlusion.
		m->ClearBuffer();
		TASK_CHECK(m->TestRect(-0.8f, -0.2f, -0.6f, 0.2f, 4.0f) == M::VISIBLE);

		// SetResolution then re-render keeps working with the same bin geometry.
		m->SetResolution(W, H);
		m->ClearBuffer();
		m->RenderAlphaTrilist(lists[1], &c1);
		TASK_CHECK(m->TestRect(0.6f, -0.2f, 0.8f, 0.2f, 4.0f) == M::OCCLUDED);
		M::Destroy(m);
	}
	return 0;
}

static int bins_preview_image_content()
{
	// The example is run before the tests by task_support/run.sh and writes this P3 PPM.
	std::ifstream f(".task-build/alpha.ppm");
	TASK_CHECK(f.good());
	std::string magic; int pw = 0, ph = 0, maxv = 0;
	f >> magic >> pw >> ph >> maxv;
	TASK_CHECK(magic == "P3");
	TASK_CHECK(pw >= 64 && ph >= 32);
	TASK_CHECK(maxv == 255);

	std::vector<int> rgb((size_t)pw * ph * 3);
	for (size_t i = 0; i < rgb.size(); ++i)
		f >> rgb[i];
	TASK_CHECK(f.good() || f.eof());

	auto px = [&](int x, int y, int c) -> int { return rgb[((size_t)y * pw + x) * 3 + c]; };
	// Green object visible through the transparent hole (left rect).
	TASK_CHECK(px(32, 32, 1) > 200 && px(32, 32, 0) < 60 && px(32, 32, 2) < 60);
	// Red object in the solid region (right rect), shown as culled.
	TASK_CHECK(px(96, 32, 0) > 200 && px(96, 32, 1) < 60 && px(96, 32, 2) < 60);
	// Background in the hole side away from the object stays dark (no spurious occluder fill).
	TASK_CHECK(px(32, 8, 0) < 60 && px(32, 8, 1) < 60 && px(32, 8, 2) < 60);
	// Solid side carries the darker blue tint, proving both regions are present and distinct.
	TASK_CHECK(px(96, 8, 2) > px(96, 8, 0));
	return 0;
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// Registration
/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

#define CASE(g, n) { g, #n, n }
const struct task_case task_cases[] = {
	CASE("coverage", coverage_hole_and_solid),
	CASE("coverage", coverage_full_opaque_matches_opaque_path),
	CASE("coverage", coverage_empty_texture_leaves_no_occlusion),
	CASE("coverage", coverage_cutoff_equality_and_later_fill),
	CASE("coverage", coverage_backface_winding),
	CASE("coverage", coverage_equal_depth_visible),
	CASE("coverage", coverage_near_and_side_clipping),
	CASE("perspective", perspective_tilted_nonconstant_w),
	CASE("perspective", perspective_model_matrix),
	CASE("perspective", perspective_uv_clamp_and_padding),
	CASE("bins", bins_direct_equivalence_cross_and_tail),
	CASE("bins", bins_transparent_front_opaque_back),
	CASE("bins", bins_replay_after_input_release),
	CASE("bins", bins_clear_and_resolution),
	CASE("bins", bins_preview_image_content),
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
