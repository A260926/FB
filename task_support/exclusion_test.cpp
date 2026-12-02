// CPU convex exclusion window tests for ImDrawList.
//
// These tests talk to the CPU draw list only (no backend): they submit geometry through the public
// API, then interpret the final ImDrawCmd/IdxBuffer/VtxBuffer contents directly. A small independent
// geometry oracle (point-in-convex-polygon + Sutherland-Hodgman) checks the clipping result.
#include "imgui.h"
#include "imgui_internal.h"
#include <cmath>
#include <cstdio>
#include <vector>

static int g_failures = 0;
#define CHECK(_COND) do { if (!(_COND)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #_COND); g_failures++; } } while (0)
#define CHECK_CLOSE(_A, _B, _EPS) do { double _a = (_A), _b = (_B); if (std::fabs(_a - _b) > (_EPS)) { std::printf("FAIL %s:%d  |%g - %g| > %g\n", __FILE__, __LINE__, _a, _b, (double)(_EPS)); g_failures++; } } while (0)

static constexpr float kEps = 1e-4f;

//-----------------------------------------------------------------------------
// Independent geometry oracle (written separately from the implementation).
//-----------------------------------------------------------------------------

// Polygon stored clockwise in screen space (y down): interior cross products are positive.
static float EdgeCross(const ImVec2& e0, const ImVec2& e1, const ImVec2& p)
{
    return (e1.x - e0.x) * (p.y - e0.y) - (e1.y - e0.y) * (p.x - e0.x);
}

static bool PointStrictInside(const std::vector<ImVec2>& poly, const ImVec2& p)
{
    for (size_t i = 0; i < poly.size(); i++)
        if (EdgeCross(poly[i], poly[(i + 1) % poly.size()], p) <= kEps)
            return false;
    return true;
}

// Sutherland-Hodgman: keep the part of the ring lying on the interior half-plane of every polygon edge.
static std::vector<ImVec2> OracleClipInside(const std::vector<ImVec2>& poly, const std::vector<ImVec2>& ring)
{
    std::vector<ImVec2> in = ring, out;
    for (size_t e = 0; e < poly.size() && !in.empty(); e++)
    {
        const ImVec2& e0 = poly[e];
        const ImVec2& e1 = poly[(e + 1) % poly.size()];
        out.clear();
        for (size_t i = 0; i < in.size(); i++)
        {
            const ImVec2& cur = in[i];
            const ImVec2& prev = in[(i + in.size() - 1) % in.size()];
            const float fc = EdgeCross(e0, e1, cur);
            const float fp = EdgeCross(e0, e1, prev);
            const bool ci = fc >= -kEps, pi = fp >= -kEps;
            if (ci != pi)
            {
                const float t = fp / (fp - fc);
                out.push_back(ImVec2(prev.x + (cur.x - prev.x) * t, prev.y + (cur.y - prev.y) * t));
            }
            if (ci)
                out.push_back(cur);
        }
        in.swap(out);
    }
    return in;
}

static double RingArea(const std::vector<ImVec2>& ring)
{
    double a = 0.0;
    for (size_t i = 0; i < ring.size(); i++)
    {
        const ImVec2& p0 = ring[i];
        const ImVec2& p1 = ring[(i + 1) % ring.size()];
        a += (double)p0.x * p1.y - (double)p1.x * p0.y;
    }
    return 0.5 * std::fabs(a);
}

struct OutTri
{
    ImDrawVert v[3];
};

// Flatten every non-callback draw command into triangles, honoring VtxOffset.
static std::vector<OutTri> CollectTriangles(const ImDrawList& dl)
{
    std::vector<OutTri> tris;
    for (int c = 0; c < dl.CmdBuffer.Size; c++)
    {
        const ImDrawCmd& cmd = dl.CmdBuffer[c];
        if (cmd.UserCallback != NULL)
            continue;
        for (unsigned int i = 0; i < cmd.ElemCount; i += 3)
        {
            const unsigned int i0 = cmd.IdxOffset + i;
            OutTri t;
            for (int k = 0; k < 3; k++)
            {
                const unsigned int vi = cmd.VtxOffset + dl.IdxBuffer[i0 + k];
                IM_ASSERT(vi < (unsigned int)dl.VtxBuffer.Size);
                t.v[k] = dl.VtxBuffer[vi];
            }
            tris.push_back(t);
        }
    }
    return tris;
}

// Interior samples of an output triangle must stay out of the window.
static void CheckTriDoesNotEnterWindow(const OutTri& t, const std::vector<ImVec2>& poly)
{
    const ImVec2 c((t.v[0].pos.x + t.v[1].pos.x + t.v[2].pos.x) / 3.0f,
                   (t.v[0].pos.y + t.v[1].pos.y + t.v[2].pos.y) / 3.0f);
    const ImVec2 samples[4] =
    {
        c,
        ImVec2((t.v[0].pos.x + c.x) * 0.5f, (t.v[0].pos.y + c.y) * 0.5f),
        ImVec2((t.v[1].pos.x + c.x) * 0.5f, (t.v[1].pos.y + c.y) * 0.5f),
        ImVec2((t.v[2].pos.x + c.x) * 0.5f, (t.v[2].pos.y + c.y) * 0.5f),
    };
    for (const ImVec2& s : samples)
        CHECK(!PointStrictInside(poly, s));
}

static float WindingSign(const OutTri& t)
{
    const float a = (t.v[1].pos.x - t.v[0].pos.x) * (t.v[2].pos.y - t.v[0].pos.y)
                  - (t.v[1].pos.y - t.v[0].pos.y) * (t.v[2].pos.x - t.v[0].pos.x);
    return (a > 0.0f) - (a < 0.0f);
}

//-----------------------------------------------------------------------------
// Callbacks
//-----------------------------------------------------------------------------

static int          g_callback_calls = 0;
static int          g_callback_data_seen = 0;
static void TestCallback(const ImDrawList*, const ImDrawCmd* cmd)
{
    g_callback_calls++;
    g_callback_data_seen = *(const int*)cmd->UserCallbackData;
}

// Backend simulation: resolve stored callback payloads (normally done by Render()) then invoke.
static void InvokeCallbacks(ImDrawList* dl)
{
    if (dl->_CallbacksDataBuf.Size > 0)
        for (ImDrawCmd& cmd : dl->CmdBuffer)
            if (cmd.UserCallback != NULL && cmd.UserCallbackDataOffset != -1 && cmd.UserCallbackDataSize > 0)
                cmd.UserCallbackData = dl->_CallbacksDataBuf.Data + cmd.UserCallbackDataOffset;
    for (const ImDrawCmd& cmd : dl->CmdBuffer)
        if (cmd.UserCallback != NULL)
            cmd.UserCallback(dl, &cmd);
}

static ImDrawList* MakeDrawList()
{
    ImDrawList* dl = IM_NEW(ImDrawList)(ImGui::GetDrawListSharedData());
    dl->_ResetForNewFrame();
    // The standalone draw list does not go through NewFrame(): enable AA and unit pixel density
    // so anti-aliased fills/lines really emit fringe vertices and sample the baked line texture.
    dl->_SetPixelDensity(1.0f);
    dl->Flags |= ImDrawFlags_AAFill | ImDrawFlags_AALines;
    return dl;
}

// A clockwise convex hexagon used as the exclusion window.
static std::vector<ImVec2> MakeWindow()
{
    std::vector<ImVec2> p =
    {
        ImVec2(40, 30), ImVec2(80, 30), ImVec2(100, 60),
        ImVec2(80, 90), ImVec2(40, 90), ImVec2(20, 60),
    };
    return p;
}

static bool InRect(const ImVec2& p, const ImVec2& mn, const ImVec2& mx)
{
    return p.x >= mn.x - kEps && p.x <= mx.x + kEps && p.y >= mn.y - kEps && p.y <= mx.y + kEps;
}

// Barycentric weights (w0,w1,w2) of p inside triangle (a,b,c).
static void Barycentric(const ImVec2& p, const ImVec2& a, const ImVec2& b, const ImVec2& c,
                        float& w0, float& w1, float& w2)
{
    const ImVec2 v0(b.x - a.x, b.y - a.y), v1(c.x - a.x, c.y - a.y), v2(p.x - a.x, p.y - a.y);
    const float d00 = v0.x * v0.x + v0.y * v0.y;
    const float d01 = v0.x * v1.x + v0.y * v1.y;
    const float d11 = v1.x * v1.x + v1.y * v1.y;
    const float d20 = v2.x * v0.x + v2.y * v0.y;
    const float d21 = v2.x * v1.x + v2.y * v1.y;
    const float denom = d00 * d11 - d01 * d01;
    w1 = (d11 * d20 - d01 * d21) / denom;
    w2 = (d00 * d21 - d01 * d20) / denom;
    w0 = 1.0f - w1 - w2;
}

static bool PointInTri(const ImVec2& p, const ImVec2& a, const ImVec2& b, const ImVec2& c)
{
    float w0, w1, w2;
    Barycentric(p, a, b, c, w0, w1, w2);
    return w0 >= -kEps && w1 >= -kEps && w2 >= -kEps;
}

// Reference source triangles of a primitive, captured without any exclusion window.
struct RefTri { ImDrawVert v[3]; };
static std::vector<RefTri> ReferenceImageQuad(ImTextureID tex, const ImVec2 q[4], const ImVec2 quv[4])
{
    ImDrawList* ref = MakeDrawList();
    ref->AddImageQuad(ImTextureRef(tex), q[0], q[1], q[2], q[3], quv[0], quv[1], quv[2], quv[3], IM_COL32_WHITE);
    std::vector<RefTri> out;
    for (const OutTri& t : CollectTriangles(*ref))
    {
        RefTri r; r.v[0] = t.v[0]; r.v[1] = t.v[1]; r.v[2] = t.v[2]; out.push_back(r);
    }
    IM_DELETE(ref);
    return out;
}

// Every output vertex must match the barycentric interpolation of its source triangle's attributes.
static void CheckBarycentricAttributes(const std::vector<OutTri>& tris, const std::vector<RefTri>& src)
{
    for (const OutTri& t : tris)
    {
        const ImVec2 cen((t.v[0].pos.x + t.v[1].pos.x + t.v[2].pos.x) / 3.0f,
                         (t.v[0].pos.y + t.v[1].pos.y + t.v[2].pos.y) / 3.0f);
        int which = -1;
        for (size_t s = 0; s < src.size(); s++)
            if (PointInTri(cen, src[s].v[0].pos, src[s].v[1].pos, src[s].v[2].pos))
                which = (int)s;
        CHECK(which >= 0);
        if (which < 0)
            continue;
        const RefTri& st = src[which];
        for (int k = 0; k < 3; k++)
        {
            float w0, w1, w2;
            Barycentric(t.v[k].pos, st.v[0].pos, st.v[1].pos, st.v[2].pos, w0, w1, w2);
            const float exp_u = w0 * st.v[0].uv.x + w1 * st.v[1].uv.x + w2 * st.v[2].uv.x;
            const float exp_v = w0 * st.v[0].uv.y + w1 * st.v[1].uv.y + w2 * st.v[2].uv.y;
            CHECK_CLOSE(t.v[k].uv.x, exp_u, 2e-3);
            CHECK_CLOSE(t.v[k].uv.y, exp_v, 2e-3);
            for (int ch = 0; ch < 4; ch++)
            {
                const int shift = (ch == 0) ? IM_COL32_R_SHIFT : (ch == 1) ? IM_COL32_G_SHIFT : (ch == 2) ? IM_COL32_B_SHIFT : IM_COL32_A_SHIFT;
                const float exp_c = w0 * ((st.v[0].col >> shift) & 0xFF) + w1 * ((st.v[1].col >> shift) & 0xFF) + w2 * ((st.v[2].col >> shift) & 0xFF);
                const float got_c = (float)((t.v[k].col >> shift) & 0xFF);
                CHECK(std::fabs(got_c - exp_c) <= 1.5f);
            }
        }
    }
}

//-----------------------------------------------------------------------------
// Test 1: baseline draw list without any exclusion window.
// Textured images + anti-aliased lines across two channels, with a state
// callback inserted between the channels' geometry.
//-----------------------------------------------------------------------------

static void TestBaselineNoWindow()
{
    ImDrawList* dl = MakeDrawList();
    g_callback_calls = 0;
    const ImTextureID tex_a = (ImTextureID)0x1001;
    const ImTextureID tex_b = (ImTextureID)0x1002;

    dl->PushClipRect(ImVec2(5, 5), ImVec2(200, 200), false);

    dl->ChannelsSplit(2);
    // Channel 0: textured image, anti-aliased line, AA-filled circle (fringe gradient vertices).
    dl->AddImage(ImTextureRef(tex_a), ImVec2(10, 10), ImVec2(60, 60));
    dl->AddLine(ImVec2(0, 50), ImVec2(120, 50), IM_COL32(255, 0, 0, 255), 2.0f);
    dl->AddCircleFilled(ImVec2(35, 120), 12.0f, IM_COL32(0, 0, 255, 255), 24);

    // Channel 1: image, then a state callback carrying payload, then another line.
    dl->ChannelsSetCurrent(1);
    dl->AddImage(ImTextureRef(tex_b), ImVec2(70, 70), ImVec2(150, 140));
    int payload = 0x42;
    dl->AddCallback(TestCallback, &payload, sizeof(payload));
    dl->AddLine(ImVec2(70, 150), ImVec2(160, 150), IM_COL32(0, 255, 0, 255), 1.0f);

    dl->ChannelsMerge();
    dl->PopClipRect();

    // Simulate the backend walking the commands: exactly one callback invocation, payload intact.
    InvokeCallbacks(dl);

    // Exactly one callback command, carrying no indices (callbacks are never split by geometry).
    int callback_cmds = 0, callback_idx = -1;
    for (int c = 0; c < dl->CmdBuffer.Size; c++)
        if (dl->CmdBuffer[c].UserCallback != NULL)
        {
            callback_cmds++;
            callback_idx = c;
            CHECK(dl->CmdBuffer[c].ElemCount == 0);
        }
    CHECK(callback_cmds == 1);
    CHECK(g_callback_calls == 1);
    CHECK(g_callback_data_seen == 0x42);
    CHECK(callback_idx > 0 && callback_idx < dl->CmdBuffer.Size - 1);

    // Source texture references survive the channel merge.
    bool saw_tex_a = false, saw_tex_b = false;
    for (const ImDrawCmd& cmd : dl->CmdBuffer)
        if (cmd.UserCallback == NULL && cmd.ElemCount > 0)
        {
            const int id = (int)(intptr_t)cmd.GetTexID();
            saw_tex_a |= (id == (int)tex_a);
            saw_tex_b |= (id == (int)tex_b);
        }
    CHECK(saw_tex_a && saw_tex_b);

    // Every geometry command carries the pushed rectangular scissor.
    for (const ImDrawCmd& cmd : dl->CmdBuffer)
        if (cmd.UserCallback == NULL && cmd.ElemCount > 0)
        {
            CHECK(cmd.ClipRect.x == 5 && cmd.ClipRect.y == 5);
            CHECK(cmd.ClipRect.z == 200 && cmd.ClipRect.w == 200);
        }

    // Index ranges are contiguous across commands and cover the whole index buffer.
    unsigned int total_elem = 0;
    for (const ImDrawCmd& cmd : dl->CmdBuffer)
    {
        if (cmd.UserCallback != NULL)
            continue;
        CHECK(cmd.IdxOffset == total_elem);
        total_elem += cmd.ElemCount;
    }
    CHECK(total_elem == (unsigned int)dl->IdxBuffer.Size);

    const std::vector<OutTri> tris = CollectTriangles(*dl);
    CHECK((int)(tris.size() * 3) == dl->IdxBuffer.Size);

    // AA-filled circle produced transparent fringe vertices (the alpha gradient must be present).
    bool saw_transparent_fringe = false;
    for (const ImDrawVert& v : dl->VtxBuffer)
        if ((v.col & IM_COL32_A_MASK) == 0)
            saw_transparent_fringe = true;
    CHECK(saw_transparent_fringe);

    // AA lines sample the baked line texture (UVs distinct from the white pixel), not plain white.
    const ImVec2 white = ImGui::GetDrawListSharedData()->TexUvWhitePixel;
    bool saw_line_texture_uv = false;
    for (const ImDrawVert& v : dl->VtxBuffer)
        if (v.uv.x != white.x || v.uv.y != white.y)
            saw_line_texture_uv = true;
    CHECK(saw_line_texture_uv);

    const int cmd_count = dl->CmdBuffer.Size;
    const int vtx_count = dl->VtxBuffer.Size;
    IM_DELETE(dl);
    std::printf("ok  baseline no-window: cmds=%d tris=%zu vtx=%d\n", cmd_count, tris.size(), vtx_count);
}

//-----------------------------------------------------------------------------
// Test 2: exclusion window geometry semantics.
//-----------------------------------------------------------------------------

static void TestExclusionGeometry()
{
    ImDrawList* dl = MakeDrawList();
    const std::vector<ImVec2> window = MakeWindow();

    dl->PushClipRect(ImVec2(0, 0), ImVec2(220, 220), false);

    // Textured quad crossing the window.
    const ImVec2 q[4] = { ImVec2(10, 10), ImVec2(110, 10), ImVec2(110, 110), ImVec2(10, 110) };
    const ImVec2 quv[4] = { ImVec2(0, 0), ImVec2(1, 0), ImVec2(1, 1), ImVec2(0, 1) };

    dl->PushExclusionPoly(window.data(), (int)window.size());

    // (a) Triangle fully inside the window is dropped entirely.
    dl->AddTriangleFilled(ImVec2(50, 50), ImVec2(70, 50), ImVec2(60, 75), IM_COL32(10, 20, 30, 255));

    // (b) Crossing textured quad: cut into outside pieces, UVs interpolated on cut edges.
    dl->AddImageQuad(ImTextureRef((ImTextureID)0x2001), q[0], q[1], q[2], q[3],
                     quv[0], quv[1], quv[2], quv[3], IM_COL32_WHITE);

    // (c) Crossing multi-color quad: vertex colors must be interpolated on cut edges.
    const ImVec2 mc_min(60, 120), mc_max(140, 170);
    dl->AddRectFilledMultiColor(mc_min, mc_max,
                                IM_COL32(255, 0, 0, 255), IM_COL32(0, 255, 0, 255),
                                IM_COL32(0, 0, 255, 255), IM_COL32(255, 255, 0, 255));

    // (d) Crossing anti-aliased line.
    dl->AddLine(ImVec2(0, 60), ImVec2(130, 60), IM_COL32(255, 128, 0, 255), 3.0f);

    // (e) Geometry fully outside the window is preserved untouched.
    const ImVec2 out_min(150, 150), out_max(200, 200);
    dl->AddRectFilled(out_min, out_max, IM_COL32(9, 8, 7, 255));

    dl->PopExclusionPoly();

    // (f) After leaving the scope, the normal drawing path is used again.
    dl->AddRectFilled(ImVec2(160, 10), ImVec2(200, 40), IM_COL32(1, 2, 3, 255));
    dl->PopClipRect();

    const std::vector<OutTri> tris = CollectTriangles(*dl);
    CHECK(!tris.empty());

    // No output triangle reaches into the window interior.
    for (const OutTri& t : tris)
        CheckTriDoesNotEnterWindow(t, window);

    // All output triangles keep the submitted clockwise winding.
    for (const OutTri& t : tris)
        CHECK(WindingSign(t) > 0);

    // The fully-hidden triangle left no trace: its exact corners never appear as output vertices.
    const ImVec2 hidden[3] = { ImVec2(50, 50), ImVec2(70, 50), ImVec2(60, 75) };
    for (const OutTri& t : tris)
        for (int k = 0; k < 3; k++)
            for (const ImVec2& h : hidden)
                CHECK(std::fabs(t.v[k].pos.x - h.x) > kEps || std::fabs(t.v[k].pos.y - h.y) > kEps);

    // The fully-outside rect survived with its exact color (two triangles).
    int outside_rect_tris = 0;
    for (const OutTri& t : tris)
    {
        bool belongs = true;
        for (int k = 0; k < 3; k++)
            if (!InRect(t.v[k].pos, out_min, out_max))
                belongs = false;
        if (belongs)
        {
            outside_rect_tris++;
            for (int k = 0; k < 3; k++)
                CHECK(t.v[k].col == IM_COL32(9, 8, 7, 255));
        }
    }
    CHECK(outside_rect_tris == 2);

    // The post-scope rect survived untouched (two triangles, exact color).
    int post_scope_tris = 0;
    for (const OutTri& t : tris)
    {
        bool belongs = true;
        for (int k = 0; k < 3; k++)
            if (!InRect(t.v[k].pos, ImVec2(160, 10), ImVec2(200, 40)))
                belongs = false;
        if (belongs)
        {
            post_scope_tris++;
            for (int k = 0; k < 3; k++)
                CHECK(t.v[k].col == IM_COL32(1, 2, 3, 255));
        }
    }
    CHECK(post_scope_tris == 2);

    // Strict area + interpolation checks on a dedicated draw list holding ONLY the crossing image
    // quad, so totals cannot be polluted by neighboring primitives.
    {
        const std::vector<RefTri> src = ReferenceImageQuad((ImTextureID)0x2001, q, quv);

        ImDrawList* d2 = MakeDrawList();
        d2->PushExclusionPoly(window.data(), (int)window.size());
        d2->AddImageQuad(ImTextureRef((ImTextureID)0x2001), q[0], q[1], q[2], q[3],
                         quv[0], quv[1], quv[2], quv[3], IM_COL32_WHITE);
        d2->PopExclusionPoly();
        const std::vector<OutTri> cut = CollectTriangles(*d2);

        double cut_area = 0.0;
        for (const OutTri& t : cut)
            cut_area += RingArea(std::vector<ImVec2>{ t.v[0].pos, t.v[1].pos, t.v[2].pos });
        const std::vector<ImVec2> quad_ring = { q[0], q[1], q[2], q[3] };
        const double inside_area = RingArea(OracleClipInside(window, quad_ring));
        CHECK_CLOSE(cut_area + inside_area, 100.0 * 100.0, 0.02); // outside + hidden == quad area

        // UV (and white color) interpolate correctly along every cut edge, per source triangle.
        CheckBarycentricAttributes(cut, src);
        IM_DELETE(d2);
    }

    // Same strict interpolation check for a crossing multi-color quad (color gradient on cut edges).
    {
        ImDrawList* ref = MakeDrawList();
        ref->AddRectFilledMultiColor(mc_min, mc_max,
                                     IM_COL32(255, 0, 0, 255), IM_COL32(0, 255, 0, 255),
                                     IM_COL32(0, 0, 255, 255), IM_COL32(255, 255, 0, 255));
        std::vector<RefTri> src;
        for (const OutTri& t : CollectTriangles(*ref))
            src.push_back(RefTri{ { t.v[0], t.v[1], t.v[2] } });
        IM_DELETE(ref);

        ImDrawList* d3 = MakeDrawList();
        d3->PushExclusionPoly(window.data(), (int)window.size());
        d3->AddRectFilledMultiColor(mc_min, mc_max,
                                    IM_COL32(255, 0, 0, 255), IM_COL32(0, 255, 0, 255),
                                    IM_COL32(0, 0, 255, 255), IM_COL32(255, 255, 0, 255));
        d3->PopExclusionPoly();
        CheckBarycentricAttributes(CollectTriangles(*d3), src);
        IM_DELETE(d3);
    }

    // Cut vertices interpolate UVs inside the original [0,1] range.
    for (const ImDrawVert& v : dl->VtxBuffer)
    {
        CHECK(v.uv.x >= -kEps && v.uv.x <= 1.0f + kEps);
        CHECK(v.uv.y >= -kEps && v.uv.y <= 1.0f + kEps);
    }

    // The crossing AA line is still textured (line UVs, not white pixel) and stays outside the window.
    const ImVec2 white = ImGui::GetDrawListSharedData()->TexUvWhitePixel;
    bool line_uv_seen = false;
    for (const ImDrawVert& v : dl->VtxBuffer)
        if (std::fabs(v.pos.y - 60.0f) < 6.0f && (v.uv.x != white.x || v.uv.y != white.y))
        {
            line_uv_seen = true;
            CHECK(!PointStrictInside(window, v.pos));
        }
    CHECK(line_uv_seen);

    // Geometry commands keep the rectangular scissor; texture resource of the image quad is intact.
    bool saw_image_texture = false;
    for (const ImDrawCmd& cmd : dl->CmdBuffer)
        if (cmd.UserCallback == NULL && cmd.ElemCount > 0)
        {
            CHECK(cmd.ClipRect.z == 220 && cmd.ClipRect.w == 220);
            if ((int)(intptr_t)cmd.GetTexID() == 0x2001)
                saw_image_texture = true;
        }
    CHECK(saw_image_texture);

    const int tri_count = (int)tris.size();
    IM_DELETE(dl);
    std::printf("ok  exclusion geometry: tris=%d\n", tri_count);
}

//-----------------------------------------------------------------------------
// Test 3: a callback inside the exclusion scope is emitted once and never split.
//-----------------------------------------------------------------------------

static void TestCallbackInsideExclusion()
{
    ImDrawList* dl = MakeDrawList();
    g_callback_calls = 0;
    const std::vector<ImVec2> window = MakeWindow();
    int payload = 0x77;

    dl->PushExclusionPoly(window.data(), (int)window.size());
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(120, 120), IM_COL32(10, 20, 30, 255));
    dl->AddCallback(TestCallback, &payload, sizeof(payload));
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(120, 120), IM_COL32(40, 50, 60, 255));
    dl->PopExclusionPoly();

    InvokeCallbacks(dl);

    int cb = 0, cb_at = -1;
    for (int c = 0; c < dl->CmdBuffer.Size; c++)
        if (dl->CmdBuffer[c].UserCallback != NULL)
        {
            cb++;
            cb_at = c;
            CHECK(dl->CmdBuffer[c].ElemCount == 0);
        }
    CHECK(cb == 1);
    CHECK(g_callback_data_seen == 0x77);
    CHECK(cb_at > 0 && cb_at < dl->CmdBuffer.Size - 1);
    CHECK(dl->CmdBuffer[cb_at - 1].ElemCount > 0);
    CHECK(dl->CmdBuffer[cb_at + 1].ElemCount > 0);

    const std::vector<OutTri> tris = CollectTriangles(*dl);
    for (const OutTri& t : tris)
        CheckTriDoesNotEnterWindow(t, window);

    const int tri_count = (int)tris.size();
    IM_DELETE(dl);
    std::printf("ok  callback inside exclusion: callback_cmds=%d tris=%d\n", cb, tri_count);
}

//-----------------------------------------------------------------------------
// Test 4: exclusion combined with draw channels and a rectangular clip stack.
//-----------------------------------------------------------------------------

static void TestChannelsAndClipRect()
{
    ImDrawList* dl = MakeDrawList();
    const std::vector<ImVec2> window = MakeWindow();

    dl->PushClipRect(ImVec2(0, 0), ImVec2(220, 220), false);
    dl->ChannelsSplit(2);

    dl->PushExclusionPoly(window.data(), (int)window.size());
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(120, 120), IM_COL32(11, 22, 33, 255));
    dl->AddTriangleFilled(ImVec2(50, 50), ImVec2(70, 50), ImVec2(60, 75), IM_COL32(5, 5, 5, 255));
    dl->PopExclusionPoly();

    dl->ChannelsSetCurrent(1);
    dl->PushExclusionPoly(window.data(), (int)window.size());
    dl->AddImage(ImTextureRef((ImTextureID)0x3001), ImVec2(20, 20), ImVec2(100, 100));
    dl->PopExclusionPoly();
    dl->AddRectFilled(ImVec2(150, 150), ImVec2(210, 210), IM_COL32(7, 7, 7, 255));

    dl->ChannelsMerge();
    dl->PopClipRect();

    const std::vector<OutTri> tris = CollectTriangles(*dl);
    for (const OutTri& t : tris)
        CheckTriDoesNotEnterWindow(t, window);

    for (const ImDrawCmd& cmd : dl->CmdBuffer)
        if (cmd.UserCallback == NULL && cmd.ElemCount > 0)
        {
            CHECK(cmd.ClipRect.x == 0 && cmd.ClipRect.y == 0);
            CHECK(cmd.ClipRect.z == 220 && cmd.ClipRect.w == 220);
        }

    bool saw_texture = false;
    for (const ImDrawCmd& cmd : dl->CmdBuffer)
        if (cmd.UserCallback == NULL && (int)(intptr_t)cmd.GetTexID() == 0x3001)
            saw_texture = true;
    CHECK(saw_texture);

    const int tri_count = (int)tris.size();
    IM_DELETE(dl);
    std::printf("ok  channels + clip rect: tris=%d\n", tri_count);
}

//-----------------------------------------------------------------------------
// Test 5: repeated crossing scene near the 16-bit index boundary.
//-----------------------------------------------------------------------------

static void Test16BitBoundary()
{
    ImDrawList* dl = MakeDrawList();
    dl->PushDrawFlag(ImDrawFlags_UseVtxOffset, true);
    const std::vector<ImVec2> window = MakeWindow();

    // Non-AA rects take the fast path: 4 vertices / 6 indices each. 16383 rects => 65532 vertices.
    const int rect_count = 16383;
    for (int i = 0; i < rect_count; i++)
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(2, 2), IM_COL32(1, 1, 1, 255));
    CHECK(dl->_VtxCurrentIdx == (unsigned int)(rect_count * 4));
    const unsigned int before_vtx_total = (unsigned int)dl->VtxBuffer.Size;

    // The next crossing batch would push command-relative indices at/over the 16-bit limit.
    dl->PushExclusionPoly(window.data(), (int)window.size());
    dl->AddLine(ImVec2(0, 60), ImVec2(130, 60), IM_COL32(255, 255, 255, 255), 4.0f);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(120, 120), IM_COL32(2, 2, 2, 255));
    dl->PopExclusionPoly();

    bool rolled_over = false;
    for (const ImDrawCmd& cmd : dl->CmdBuffer)
        if (cmd.VtxOffset >= before_vtx_total && cmd.VtxOffset > 0)
            rolled_over = true;
    CHECK(rolled_over);

    // Every stored index resolves in range using its command's VtxOffset.
    for (const ImDrawCmd& cmd : dl->CmdBuffer)
    {
        if (cmd.UserCallback != NULL)
            continue;
        for (unsigned int i = 0; i < cmd.ElemCount; i++)
        {
            const unsigned short raw = dl->IdxBuffer[cmd.IdxOffset + i];
            CHECK((unsigned int)raw + cmd.VtxOffset < (unsigned int)dl->VtxBuffer.Size);
        }
    }
    CHECK(dl->_VtxCurrentIdx < (1u << 16));

    const std::vector<OutTri> tris = CollectTriangles(*dl);
    for (const OutTri& t : tris)
        CheckTriDoesNotEnterWindow(t, window);

    // Repeat the crossing scene several times after the rollover.
    for (int rep = 0; rep < 8; rep++)
    {
        dl->PushExclusionPoly(window.data(), (int)window.size());
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(120, 120), IM_COL32(3, 3, 3, 255));
        dl->PopExclusionPoly();
    }
    const std::vector<OutTri> tris2 = CollectTriangles(*dl);
    for (const OutTri& t : tris2)
        CheckTriDoesNotEnterWindow(t, window);

    const int vtx_count = dl->VtxBuffer.Size;
    IM_DELETE(dl);
    std::printf("ok  16-bit boundary: vtx=%d rollover=%d tris=%zu\n", vtx_count, (int)rolled_over, tris2.size());
}

//-----------------------------------------------------------------------------
// Test 6: degenerate / empty inputs must not swallow later geometry.
//-----------------------------------------------------------------------------

static void TestDegenerateInputs()
{
    ImGuiIO& io = ImGui::GetIO();
    const bool saved_assert = io.ConfigErrorRecoveryEnableAssert;
    const bool saved_log = io.ConfigErrorRecoveryEnableDebugLog;
    io.ConfigErrorRecoveryEnableAssert = false; // recoverable user errors become logged no-ops
    io.ConfigErrorRecoveryEnableDebugLog = false; // keep the test output free of expected error lines

    // Collinear (zero-area) polygon: rejected, following geometry untouched.
    {
        ImDrawList* dl = MakeDrawList();
        const ImVec2 bad[3] = { ImVec2(0, 0), ImVec2(10, 0), ImVec2(20, 0) };
        dl->PushExclusionPoly(bad, 3);
        CHECK(!dl->HasExclusionPoly());
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(50, 50), IM_COL32(4, 5, 6, 255));
        dl->PopExclusionPoly();
        CHECK(CollectTriangles(*dl).size() == 2);
        IM_DELETE(dl);
    }

    // Concave polygon: rejected (convexity is a documented requirement).
    {
        ImDrawList* dl = MakeDrawList();
        const ImVec2 concave[5] =
        {
            ImVec2(0, 0), ImVec2(50, 0), ImVec2(10, 10), ImVec2(50, 50), ImVec2(0, 50),
        };
        dl->PushExclusionPoly(concave, 5);
        CHECK(!dl->HasExclusionPoly());
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(50, 50), IM_COL32(7, 8, 9, 255));
        dl->PopExclusionPoly();
        CHECK(CollectTriangles(*dl).size() == 2);
        IM_DELETE(dl);
    }

    // Empty window scope: push then pop, following geometry is intact.
    {
        ImDrawList* dl = MakeDrawList();
        const std::vector<ImVec2> window = MakeWindow();
        dl->PushExclusionPoly(window.data(), (int)window.size());
        dl->PopExclusionPoly();
        dl->AddRectFilled(ImVec2(0, 0), ImVec2(30, 30), IM_COL32(1, 1, 1, 255));
        CHECK(CollectTriangles(*dl).size() == 2);
        IM_DELETE(dl);
    }

    // Counter-clockwise input is canonicalized internally and still clips.
    {
        ImDrawList* dl = MakeDrawList();
        const std::vector<ImVec2> cw = MakeWindow();
        std::vector<ImVec2> ccw(cw.rbegin(), cw.rend());
        dl->PushExclusionPoly(ccw.data(), (int)ccw.size());
        CHECK(dl->HasExclusionPoly());
        dl->AddTriangleFilled(ImVec2(50, 50), ImVec2(70, 50), ImVec2(60, 75), IM_COL32(1, 2, 3, 255));
        dl->PopExclusionPoly();
        CHECK(CollectTriangles(*dl).empty());
        IM_DELETE(dl);
    }

    io.ConfigErrorRecoveryEnableAssert = saved_assert;
    io.ConfigErrorRecoveryEnableDebugLog = saved_log;
    std::printf("ok  degenerate inputs handled\n");
}

int main()
{
    ImGuiContext* ctx = ImGui::CreateContext();
    // Standalone CPU draw lists need the baked anti-aliased line texture table. Provide a static
    // stand-in (valid UV span + fringe factor) so AA lines/fills work without a full font bake.
    static ImVec4 s_fake_line_uvs[IM_DRAWLIST_TEX_LINES_WIDTH_MAX + 1 + IM_DRAWLIST_TEX_LINES_DETAILED_WIDTH_COUNT];
    for (ImVec4& uv : s_fake_line_uvs)
        uv = ImVec4(0.10f, 0.20f, 0.30f, 1.0f); // (u0, u1, v, 1/thickness)
    ImDrawListSharedData* sd = ImGui::GetDrawListSharedData();
    sd->TexUvLines = s_fake_line_uvs;
    sd->TexUvWhitePixel = ImVec2(0.0f, 0.0f);

    TestBaselineNoWindow();
    TestCallbackInsideExclusion();
    TestExclusionGeometry();
    TestChannelsAndClipRect();
    Test16BitBoundary();
    TestDegenerateInputs();

    ImGui::DestroyContext(ctx);

    if (g_failures == 0)
    {
        std::printf("ALL EXCLUSION TESTS PASSED\n");
        return 0;
    }
    std::printf("%d CHECK(S) FAILED\n", g_failures);
    return 1;
}
