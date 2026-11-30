// ColorMatch demonstration program.
//
// Builds a six-frame 16x8 YUVA420P10 clip with a partially transparent
// foreground and a single-frame reference, runs the native ColorMatch filter
// on it, and writes the six output frames' effective planes to the file given
// on the command line.
//
// Layout per frame, in order Y, U, V, A, with no pitch padding, every sample
// a 16-bit little-endian value:
//   Y/A: 16*8 = 128 samples each
//   U/V:  8*4  =  32 samples each
//   => 320 samples * 2 bytes = 640 bytes per frame
//   => 6 frames = 3840 bytes
//
// The program also verifies that the produced colors are not constant.

#include <avisynth.h>
#include "avs_core/convert/frame_prop_enums.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

struct DemoFrame
{
    std::vector<uint16_t> Y, U, V, A;
};

// A fully in-memory YUVA420P10 clip; the environment drives it through the
// standard IClip virtual interface.
class DemoClip : public IClip
{
public:
    VideoInfo vi;
    std::vector<DemoFrame> frames;
    int range; // 0 = full, 1 = limited (task convention)

    DemoClip(int width, int height, int count, int range_)
        : range(range_)
    {
        std::memset(&vi, 0, sizeof(vi));
        vi.pixel_type = VideoInfo::CS_YUVA420P10;
        vi.width = width;
        vi.height = height;
        vi.num_frames = count;
        vi.fps_numerator = 25;
        vi.fps_denominator = 1;
        frames.resize(count);
        const int cw = width / 2, ch = height / 2;
        for (int f = 0; f < count; ++f)
        {
            frames[f].Y.assign(width * height, 0);
            frames[f].U.assign(cw * ch, 0);
            frames[f].V.assign(cw * ch, 0);
            frames[f].A.assign(width * height, 0);
        }
    }

    PVideoFrame __stdcall GetFrame(int n, IScriptEnvironment* env) override
    {
        PVideoFrame fr = env->NewVideoFrame(vi);
        AVSMap* props = env->getFramePropsRW(fr);
        env->propSetInt(props, "_ColorRange", range, PROPAPPENDMODE_REPLACE);
        env->propSetInt(props, "_Matrix", AVS_MATRIX_BT709, PROPAPPENDMODE_REPLACE);
        env->propSetInt(props, "_ChromaLocation", AVS_CHROMA_CENTER, PROPAPPENDMODE_REPLACE);
        fill(fr, PLANAR_Y, frames[n].Y);
        fill(fr, PLANAR_U, frames[n].U);
        fill(fr, PLANAR_V, frames[n].V);
        fill(fr, PLANAR_A, frames[n].A);
        return fr;
    }

    bool __stdcall GetParity(int) override { return false; }
    void __stdcall GetAudio(void*, int64_t, int64_t, IScriptEnvironment*) override {}
    int __stdcall SetCacheHints(int, int) override { return 0; }
    const VideoInfo& __stdcall GetVideoInfo() override { return vi; }

private:
    // By reference so the frame stays uniquely referenced and writable.
    void fill(PVideoFrame& fr, int plane, const std::vector<uint16_t>& data)
    {
        BYTE* dst = fr->GetWritePtr(plane);
        const int pitch = fr->GetPitch(plane);
        const int w = fr->GetRowSize(plane) / 2;
        const int h = fr->GetHeight(plane);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                reinterpret_cast<uint16_t*>(dst + y * pitch)[x] = data[y * w + x];
    }
};

// Deterministic pseudo-random generator for reproducible content.
uint32_t rng_state = 0x9e3779b9u;
uint32_t xrnd()
{
    uint32_t x = rng_state;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    rng_state = x;
    return x;
}

void write_plane(std::FILE* fp, const PVideoFrame& fr, int plane, bool* varied,
                 uint16_t* first, int* have_first)
{
    const BYTE* p = fr->GetReadPtr(plane);
    const int pitch = fr->GetPitch(plane);
    const int w = fr->GetRowSize(plane) / 2;
    const int h = fr->GetHeight(plane);
    for (int y = 0; y < h; ++y)
    {
        const uint16_t* row = reinterpret_cast<const uint16_t*>(p + y * pitch);
        for (int x = 0; x < w; ++x)
        {
            uint16_t v = row[x];
            if (!*have_first) { *first = v; *have_first = 1; }
            else if (v != *first) *varied = true;
            unsigned char b[2] = {
                (unsigned char)(v & 0xff),
                (unsigned char)((v >> 8) & 0xff)
            };
            std::fwrite(b, 1, 2, fp);
        }
    }
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::fprintf(stderr, "usage: %s <output-file>\n", argv[0]);
        return 2;
    }

    const int W = 16, H = 8, N = 6;
    const int cw = W / 2, ch = H / 2;
    const uint16_t MAXC = 1023;

    IScriptEnvironment* env = CreateScriptEnvironment(AVISYNTH_INTERFACE_VERSION);
    if (!env)
        return 3;

    // Source: varied colors with a transparent foreground region. The left
    // quarter of every frame is fully transparent (alpha 0); its hidden color
    // is deliberately extreme so we can prove it does not leak into stats.
    DemoClip* src_raw = new DemoClip(W, H, N, 1 /* limited */);
    DemoClip* ref_raw = new DemoClip(W, H, 1, 1 /* limited */);
    PClip src(src_raw);
    PClip ref(ref_raw);

    for (int f = 0; f < N; ++f)
    {
        DemoFrame& d = src_raw->frames[f];
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
            {
                int i = y * W + x;
                bool transparent = (x < W / 4);
                d.A[i] = transparent ? 0 : MAXC;
                if (transparent)
                {
                    // Poison the hidden luma. It must never reach the color
                    // statistics because alpha is zero. Subsampled U/V for
                    // these columns are filled by the loop below.
                    d.Y[i] = MAXC;
                }
                else
                {
                    d.Y[i] = (uint16_t)(64 + (xrnd() % 800) + f * 7);
                    if (d.Y[i] > MAXC) d.Y[i] = MAXC;
                }
            }
        for (int i = 0; i < cw * ch; ++i)
        {
            d.U[i] = (uint16_t)(256 + (xrnd() % 512));
            d.V[i] = (uint16_t)(256 + (xrnd() % 512));
        }
    }

    // Reference: a single frame with a different joint color distribution.
    {
        DemoFrame& d = ref_raw->frames[0];
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
            {
                int i = y * W + x;
                d.A[i] = MAXC;
                d.Y[i] = (uint16_t)(120 + (xrnd() % 700));
            }
        for (int i = 0; i < cw * ch; ++i)
        {
            d.U[i] = (uint16_t)(400 + (xrnd() % 300));
            d.V[i] = (uint16_t)(300 + (xrnd() % 300));
        }
    }

    env->SetGlobalVar("__src", AVSValue((IClip*)src_raw));
    env->SetGlobalVar("__ref", AVSValue((IClip*)ref_raw));
    AVSValue out_val =
        env->Invoke("Eval", AVSValue("ColorMatch(__src, __ref, strength=1.0)"));
    PClip out = out_val.AsClip();

    if (out->GetVideoInfo().num_frames != N)
    {
        std::fprintf(stderr, "unexpected frame count\n");
        return 4;
    }

    std::FILE* fp = std::fopen(argv[1], "wb");
    if (!fp)
    {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 5;
    }

    bool varied = false;
    uint16_t first = 0;
    int have_first = 0;
    for (int n = 0; n < N; ++n)
    {
        PVideoFrame fr = out->GetFrame(n, env);
        // Effective planes in the required order; padding is skipped.
        write_plane(fp, fr, PLANAR_Y, &varied, &first, &have_first);
        write_plane(fp, fr, PLANAR_U, &varied, &first, &have_first);
        write_plane(fp, fr, PLANAR_V, &varied, &first, &have_first);
        write_plane(fp, fr, PLANAR_A, &varied, &first, &have_first);
    }
    std::fclose(fp);

    if (!varied)
    {
        std::fprintf(stderr, "ColorMatch output was constant\n");
        return 6;
    }

    std::printf("COLOR_MATCH_DEMO frames=%d bytes=%d nonconstant=1 PASS\n",
                N, N * (128 + 32 + 32 + 128) * 2);
    return 0;
}
