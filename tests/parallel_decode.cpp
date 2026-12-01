// tests/parallel_decode.cpp
//
// Regression suite for the CineForm decoder parallel handoff.
//
// The encoder produces ordinary RGB 4:4:4 (RG48) samples and the decoder is
// driven through the public SDK exactly like task_support/baseline.cpp:
// PrepareToDecode(RG48, full resolution), the SDK reported dimensions and
// pitch, 16-byte aligned output and the hidden TAG_CPU_MAX metadata path.
//
// Every parallel (CPU cap 2/4) result is compared component by component
// against an independent reference decoded with a fresh cap=1 handle.  Row
// padding bytes are never part of the comparison.  The reference is always
// produced from the encoded sample by a separate cap=1 session; a parallel
// result is never used to derive an expectation.
//
// The schedule group runs scripted interleavings of two independent decoder
// instances on one control thread.  A bounded condition-variable handshake
// watches the whole scenario (so a handoff/shutdown deadlock fails the case
// instead of hanging the driver) and a read-only phase record verifies the
// ordering of open / decode-return / close handoffs.  All control calls are
// serial; no handle is ever used by more than one thread.
//
// This file defines the task_cases / task_case_count registry consumed by
// task_support/driver.c and intentionally defines no main().

#include "task_support/check.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <chrono>
#include <functional>

#include "CFHDEncoder.h"
#include "CFHDDecoder.h"
#include "CFHDMetadata.h"
#include "CFHDMetadataTags.h"

namespace tasktest {

// ---------------------------------------------------------------------------
// Deterministic, reviewable non-constant RGB48 content
// ---------------------------------------------------------------------------

struct FrameSpec {
    int width;
    int height;
    unsigned seed;
    int style;      // 0 = gradient family, 1 = checker + moving marker, 2 = stripes
    int frames;     // number of consecutive frames encoded for this spec
};

static void MakePattern(int width, int height, unsigned seed, int style, int frame,
                        std::vector<uint16_t> &pixels)
{
    pixels.assign((size_t)width * height * 3, 0);

    const int markerX = (frame * 17) % (width > 32 ? width - 32 : 1);
    const int markerY = (frame * 11) % (height > 16 ? height - 16 : 1);

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            uint32_t r = 0, g = 0, b = 0;

            if (style == 0) {
                // Distinct linear gradients with seed/frame dependent offsets.
                r = 4000u + (uint32_t)((x * 271 + y * 99 + (int)(seed * 9001u)) % 48000);
                g = 5000u + (uint32_t)((x * 71  + y * 433 + (int)(seed * 7001u)) % 47000);
                b = 6000u + (uint32_t)((x * 137 + y * 23  + (int)(seed * 5001u)) % 46000);
            } else if (style == 1) {
                // 16x16 checker blocks, smooth ramps and a bright moving marker
                // that makes frame/instance mix-ups immediately visible.
                int bx = x / 16, by = y / 16;
                int check = (bx + by + frame) & 1;
                r = (uint32_t)(check ? 8000 + (x * 97) % 20000
                                     : 40000 - (y * 53) % 20000);
                g = 12000u + (uint32_t)(((x + y) * 131 + (int)seed) % 30000);
                b = 2000u + (uint32_t)(((bx * 7 + by * 13 + frame * 5) % 7) * 6000 + (x % 8) * 200);
                if (x >= markerX && x < markerX + 16 && y >= markerY && y < markerY + 16) {
                    r = 65000; g = 1000; b = 1000;
                }
            } else {
                // High frequency stripes plus broad ramps in every plane.
                r = 32768u + (uint32_t)((x & 7) ? 12000 : -12000) + (uint32_t)((y * 37) % 4000);
                g = 32768u + (uint32_t)((y & 3) ? 9000 : -9000) + (uint32_t)((x * 53) % 4000);
                b = 16000u + (uint32_t)((((x + y) & 1) ? 14000 : 0) + (seed % 5000));
            }

            size_t k = (size_t)(y * width + x) * 3;
            pixels[k + 0] = (uint16_t)(r & 0xFFFFu);
            pixels[k + 1] = (uint16_t)(g & 0xFFFFu);
            pixels[k + 2] = (uint16_t)(b & 0xFFFFu);
        }
    }
}

struct Sample {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> bytes;
};

// ---------------------------------------------------------------------------
// Encoding (public encoder API, RG48 -> RGB 4:4:4)
// ---------------------------------------------------------------------------

static bool EncodeFrames(const FrameSpec &spec, std::vector<Sample> &samples)
{
    CFHD_EncoderRef encoder = NULL;
    if (CFHD_OpenEncoder(&encoder, NULL) != CFHD_ERROR_OKAY || encoder == NULL) {
        fprintf(stderr, "  encode: CFHD_OpenEncoder failed %dx%d\n", spec.width, spec.height);
        return false;
    }

    CFHD_Error rc = CFHD_PrepareToEncode(encoder, spec.width, spec.height,
                                          CFHD_PIXEL_FORMAT_RG48,
                                          CFHD_ENCODED_FORMAT_RGB_444,
                                          CFHD_ENCODING_FLAGS_NONE,
                                          CFHD_ENCODING_QUALITY_FILMSCAN1);
    if (rc != CFHD_ERROR_OKAY) {
        fprintf(stderr, "  encode: PrepareToEncode failed rc=%d %dx%d\n", rc, spec.width, spec.height);
        CFHD_CloseEncoder(encoder);
        return false;
    }

    for (int f = 0; f < spec.frames; ++f) {
        std::vector<uint16_t> input;
        MakePattern(spec.width, spec.height, spec.seed + (unsigned)(f * 1000u),
                    spec.style, f, input);

        if (((uintptr_t)input.data() & 15u) != 0) {
            fprintf(stderr, "  encode: input buffer not 16-byte aligned\n");
            CFHD_CloseEncoder(encoder);
            return false;
        }

        rc = CFHD_EncodeSample(encoder, (void *)input.data(), spec.width * 6);
        if (rc != CFHD_ERROR_OKAY) {
            fprintf(stderr, "  encode: CFHD_EncodeSample failed rc=%d frame=%d\n", rc, f);
            CFHD_CloseEncoder(encoder);
            return false;
        }

        void *data = NULL;
        size_t size = 0;
        rc = CFHD_GetSampleData(encoder, &data, &size);
        if (rc != CFHD_ERROR_OKAY || data == NULL || size < 128) {
            fprintf(stderr, "  encode: CFHD_GetSampleData failed rc=%d data=%p size=%zu\n",
                    rc, data, size);
            CFHD_CloseEncoder(encoder);
            return false;
        }

        Sample sample;
        sample.width = spec.width;
        sample.height = spec.height;
        sample.bytes.assign((const unsigned char *)data,
                            (const unsigned char *)data + size);
        samples.push_back(std::move(sample));
    }

    CFHD_CloseEncoder(encoder);
    return true;
}

// ---------------------------------------------------------------------------
// Decoding sessions (public decoder + metadata API)
// ---------------------------------------------------------------------------

struct AlignedBuffer {
    void *ptr = NULL;
    size_t size = 0;

    AlignedBuffer() = default;
    ~AlignedBuffer() { Free(); }
    AlignedBuffer(const AlignedBuffer &) = delete;
    AlignedBuffer &operator=(const AlignedBuffer &) = delete;

    bool Alloc(size_t bytes) {
        Free();
        size = bytes;
        if (posix_memalign(&ptr, 16, bytes) != 0 || ptr == NULL) {
            ptr = NULL;
            size = 0;
            return false;
        }
        return true;
    }
    void Free() {
        if (ptr != NULL) {
            free(ptr);
            ptr = NULL;
        }
        size = 0;
    }

    unsigned char *Bytes() { return (unsigned char *)ptr; }
    const unsigned char *Bytes() const { return (const unsigned char *)ptr; }
    uint16_t *Words() { return (uint16_t *)ptr; }
    const uint16_t *Words() const { return (const uint16_t *)ptr; }
    void *Ptr() { return ptr; }
    const void *Ptr() const { return ptr; }
};

struct Image {
    int width = 0;
    int height = 0;
    int pitch = 0;          // bytes per output row (SDK queried, 16-byte aligned)
    AlignedBuffer mem;
};

class DecoderSession {
public:
    CFHD_DecoderRef decoder = NULL;
    CFHD_MetadataRef metadata = NULL;
    int width = 0;
    int height = 0;
    int pitch = 0;

    ~DecoderSession() { Close(); }

    bool Open(const Sample &sample, unsigned cpuCap) {
        Close();

        int preparedWidth = 0, preparedHeight = 0;
        CFHD_PixelFormat format = CFHD_PIXEL_FORMAT_UNKNOWN;

        if (CFHD_OpenDecoder(&decoder, NULL) != CFHD_ERROR_OKAY || decoder == NULL) {
            fprintf(stderr, "  decode: CFHD_OpenDecoder failed\n");
            return false;
        }

        CFHD_Error rc = CFHD_PrepareToDecode(
            decoder, sample.width, sample.height, CFHD_PIXEL_FORMAT_RG48,
            CFHD_DECODED_RESOLUTION_FULL, CFHD_DECODING_FLAGS_NONE,
            (void *)sample.bytes.data(), (unsigned)sample.bytes.size(),
            &preparedWidth, &preparedHeight, &format);
        if (rc != CFHD_ERROR_OKAY) {
            fprintf(stderr, "  decode: PrepareToDecode failed rc=%d %dx%d\n",
                    rc, sample.width, sample.height);
            Close();
            return false;
        }
        if (preparedWidth != sample.width || preparedHeight != sample.height ||
            format != CFHD_PIXEL_FORMAT_RG48) {
            fprintf(stderr, "  decode: prepare returned %dx%d fmt=%d (wanted %dx%d RG48)\n",
                    preparedWidth, preparedHeight, (int)format, sample.width, sample.height);
            Close();
            return false;
        }
        width = preparedWidth;
        height = preparedHeight;

        uint32_t pixelBytes = 0, imageBytes = 0;
        int32_t imagePitch = 0;
        if (CFHD_GetPixelSize(format, &pixelBytes) != CFHD_ERROR_OKAY || pixelBytes != 6) {
            fprintf(stderr, "  decode: unexpected RG48 pixel size %u\n", pixelBytes);
            Close();
            return false;
        }
        if (CFHD_GetImagePitch(width, format, &imagePitch) != CFHD_ERROR_OKAY ||
            imagePitch < width * 6 || (imagePitch & 15) != 0) {
            fprintf(stderr, "  decode: bad pitch %d for width %d\n", imagePitch, width);
            Close();
            return false;
        }
        if (CFHD_GetImageSize(width, height, format, VIDEO_SELECT_DEFAULT,
                              STEREO3D_TYPE_DEFAULT, &imageBytes) != CFHD_ERROR_OKAY) {
            fprintf(stderr, "  decode: CFHD_GetImageSize failed\n");
            Close();
            return false;
        }
        pitch = imagePitch;

        if (CFHD_OpenMetadata(&metadata) != CFHD_ERROR_OKAY || metadata == NULL) {
            fprintf(stderr, "  decode: CFHD_OpenMetadata failed\n");
            Close();
            return false;
        }
        if (CFHD_InitSampleMetadata(metadata, METADATATYPE_ORIGINAL,
                                    (void *)sample.bytes.data(),
                                    (unsigned)sample.bytes.size()) != CFHD_ERROR_OKAY) {
            fprintf(stderr, "  decode: CFHD_InitSampleMetadata failed\n");
            Close();
            return false;
        }

        uint32_t cpus = cpuCap;
        rc = CFHD_SetActiveMetadata(decoder, metadata, TAG_CPU_MAX,
                                    METADATATYPE_HIDDEN, &cpus, sizeof(cpus));
        if (rc != CFHD_ERROR_OKAY) {
            fprintf(stderr, "  decode: SetActiveMetadata(TAG_CPU_MAX=%u) failed rc=%d\n",
                    cpuCap, rc);
            Close();
            return false;
        }
        return true;
    }

    bool Decode(const Sample &sample, Image &image) {
        image.width = width;
        image.height = height;
        image.pitch = pitch;
        size_t bytes = (size_t)height * (size_t)pitch;
        if (!image.mem.Alloc(bytes)) {
            fprintf(stderr, "  decode: aligned output alloc failed (%zu bytes)\n", bytes);
            return false;
        }
        // Sentinel fill: any component the decoder never writes is obvious
        // when compared against the cap=1 reference.
        memset(image.mem.Bytes(), 0xAA, bytes);

        CFHD_Error rc = CFHD_DecodeSample(decoder, (void *)sample.bytes.data(),
                                          sample.bytes.size(), image.mem.Ptr(), pitch);
        if (rc != CFHD_ERROR_OKAY) {
            fprintf(stderr, "  decode: CFHD_DecodeSample failed rc=%d %dx%d pitch=%d\n",
                    rc, sample.width, sample.height, pitch);
            return false;
        }
        return true;
    }

    void Close() {
        if (metadata != NULL) {
            CFHD_CloseMetadata(metadata);
            metadata = NULL;
        }
        if (decoder != NULL) {
            CFHD_CloseDecoder(decoder);
            decoder = NULL;
        }
        width = height = pitch = 0;
    }
};

// Fresh handle per decode (used for the independent cap=1 reference and for
// the frames matrix / first-frame / close-reopen checks).
static bool DecodeFresh(const Sample &sample, unsigned cpuCap, Image &image)
{
    DecoderSession session;
    if (!session.Open(sample, cpuCap)) {
        return false;
    }
    return session.Decode(sample, image);
}

// ---------------------------------------------------------------------------
// Pixel comparison over valid image area only (row padding excluded)
// ---------------------------------------------------------------------------

struct PixelStats {
    unsigned mismatches = 0;
    unsigned long maxDiff = 0;
    int planeBad[3] = {0, 0, 0};
    int firstY = -1;
    int firstX = -1;
    int firstC = -1;
    uint16_t firstGot = 0;
    uint16_t firstRef = 0;
};

static PixelStats CompareValidPixels(const Image &got, const Image &ref, int width, int height)
{
    PixelStats st;
    for (int y = 0; y < height; ++y) {
        const uint16_t *grow = (const uint16_t *)(got.mem.Bytes() + (size_t)y * got.pitch);
        const uint16_t *rrow = (const uint16_t *)(ref.mem.Bytes() + (size_t)y * ref.pitch);
        for (int x = 0; x < width; ++x) {
            for (int c = 0; c < 3; ++c) {
                size_t k = (size_t)x * 3 + c;
                uint16_t a = grow[k];
                uint16_t b = rrow[k];
                unsigned d = (unsigned)(a > b ? a - b : b - a);
                if (d != 0) {
                    ++st.mismatches;
                    ++st.planeBad[c];
                    if (d > st.maxDiff) {
                        st.maxDiff = d;
                    }
                    if (st.firstY < 0) {
                        st.firstY = y;
                        st.firstX = x;
                        st.firstC = c;
                        st.firstGot = a;
                        st.firstRef = b;
                    }
                }
            }
        }
    }
    return st;
}

static void ReportComparison(const std::string &tag, const PixelStats &st)
{
    printf("  PIXCMP %-28s mism=%u maxdiff=%lu planeBad R=%d G=%d B=%d",
           tag.c_str(), st.mismatches, st.maxDiff, st.planeBad[0], st.planeBad[1], st.planeBad[2]);
    if (st.firstY >= 0) {
        printf(" first@(%d,%d,c%d) got=%u ref=%u",
               st.firstY, st.firstX, st.firstC, (unsigned)st.firstGot, (unsigned)st.firstRef);
    }
    printf("\n");
}

// Decode a sample at cap=1 with a fully independent fresh handle.
static bool ReferenceDecode(const Sample &sample, Image &ref)
{
    return DecodeFresh(sample, 1, ref);
}

// ---------------------------------------------------------------------------
// Read-only phase record + bounded condition-variable scenario runner
// ---------------------------------------------------------------------------

struct PhaseRecorder {
    std::mutex mutex;
    unsigned sequence = 0;
    std::vector<std::string> phases;

    void Record(const std::string &phase) {
        std::lock_guard<std::mutex> lock(mutex);
        char prefix[32];
        snprintf(prefix, sizeof(prefix), "%u:", sequence++);
        phases.push_back(std::string(prefix) + phase);
    }

    std::vector<std::string> Snapshot() {
        std::lock_guard<std::mutex> lock(mutex);
        return phases;
    }
};

static bool PhaseSequenceContainsOrdered(const std::vector<std::string> &phases,
                                         const std::vector<std::string> &wanted)
{
    size_t j = 0;
    for (size_t i = 0; i < phases.size() && j < wanted.size(); ++i) {
        // Entries are stored as "<seq>:<name>"; match the name suffix.
        const std::string &p = phases[i];
        size_t colon = p.find(':');
        std::string name = (colon == std::string::npos) ? p : p.substr(colon + 1);
        if (name == wanted[j]) {
            ++j;
        }
    }
    return j == wanted.size();
}

static const char *OkFailTag(bool ok)
{
    return ok ? "ok" : "FAIL";
}

struct BoundedScenario {
    std::mutex mutex;
    std::condition_variable cv;
    bool finished = false;
    std::thread thread;

    template <class F>
    void Start(F &&fn) {
        thread = std::thread([this, fn]() {
            fn();
            {
                std::lock_guard<std::mutex> lock(mutex);
                finished = true;
            }
            cv.notify_all();
        });
    }

    // Returns true if the scenario reached its end within the bound.
    bool WaitForSeconds(int seconds) {
        std::unique_lock<std::mutex> lock(mutex);
        return cv.wait_for(lock, std::chrono::seconds(seconds), [this]() { return finished; });
    }

    void Join() {
        if (thread.joinable()) {
            thread.join();
        }
    }

    void Detach() {
        if (thread.joinable()) {
            thread.detach();
        }
    }
};

struct StepResult {
    std::string name;
    bool pixelOk;
    unsigned mismatches;
    unsigned long maxDiff;
};

struct ScenarioOutcome {
    std::vector<StepResult> steps;
    PhaseRecorder phases;
    bool completed = false;
};

static void ScenarioDecodeStep(ScenarioOutcome &out, const char *name,
                               const Sample &sample, const Image &reference,
                               DecoderSession *session)
{
    Image image;
    bool decoded = session != NULL ? session->Decode(sample, image)
                                   : DecodeFresh(sample, 4, image);
    PixelStats stats;
    bool ok = false;
    if (decoded) {
        stats = CompareValidPixels(image, reference, sample.width, sample.height);
        ok = (stats.mismatches == 0);
        if (!ok) {
            ReportComparison(name, stats);
        }
    } else {
        fprintf(stderr, "  scenario step %s did not decode\n", name);
    }
    out.steps.push_back(StepResult{std::string(name), ok, stats.mismatches, stats.maxDiff});
    out.phases.Record(std::string("step_returned:") + name + (ok ? ":pixel-ok" : ":pixel-BAD"));
}

// Run a scripted interleaving inside a bounded worker thread and assert the
// collected pixel results and phase ordering on the test thread.
static int RunBoundedScenario(ScenarioOutcome &out, BoundedScenario &runner,
                              int timeoutSeconds)
{
    bool finished = runner.WaitForSeconds(timeoutSeconds);
    if (!finished) {
        // A handoff or shutdown deadlock: release the stuck scenario thread so
        // the driver can exit and report the failure.
        runner.Detach();
        fprintf(stderr, "  scenario did not finish within %d seconds (handoff/shutdown hang)\n",
                timeoutSeconds);
        TASK_CHECK(finished);
        return 1;
    }
    runner.Join();

    TASK_CHECK(out.completed);
    for (size_t i = 0; i < out.steps.size(); ++i) {
        const StepResult &step = out.steps[i];
        if (!step.pixelOk) {
            fprintf(stderr, "  scenario step %s failed: mism=%u max=%lu\n",
                    step.name.c_str(), step.mismatches, step.maxDiff);
        }
        TASK_CHECK(step.pixelOk);
    }
    return 0;
}

} // namespace tasktest

// ---------------------------------------------------------------------------
// Test cases
// ---------------------------------------------------------------------------

using namespace tasktest;

// Group "frames": size/content matrix, cap 2 and 4 against independent cap=1.
static int case_frames_cap_matrix(void)
{
    const FrameSpec specs[] = {
        {128, 64,  101, 0, 1},  // the witness sample geometry
        {64,  64,  102, 0, 1},
        {144, 80,  103, 1, 1},  // 16-aligned encoder-legal geometry
        {256, 128, 104, 2, 1},
        {48,  32,  105, 0, 1},  // small pyramid
        {192, 96,  106, 1, 1},
        {96,  48,  107, 2, 1},
        {320, 160, 108, 0, 1},
    };
    const unsigned caps[] = {2, 4};

    for (size_t si = 0; si < sizeof(specs) / sizeof(specs[0]); ++si) {
        const FrameSpec &spec = specs[si];
        std::vector<Sample> samples;
        TASK_CHECK(EncodeFrames(spec, samples));
        TASK_CHECK(samples.size() == 1);

        Image reference;
        TASK_CHECK(ReferenceDecode(samples[0], reference));
        TASK_CHECK(reference.width == spec.width && reference.height == spec.height);
        TASK_CHECK(reference.pitch >= spec.width * 6 && (reference.pitch & 15) == 0);

        printf("FRAMEMATRIX %dx%d style=%d seed=%u pitch=%d refBytes=%zu\n",
               spec.width, spec.height, spec.style, spec.seed, reference.pitch,
               reference.mem.size);

        for (size_t ci = 0; ci < sizeof(caps) / sizeof(caps[0]); ++ci) {
            Image parallel;
            TASK_CHECK(DecodeFresh(samples[0], caps[ci], parallel));
            TASK_CHECK(parallel.pitch == reference.pitch);
            PixelStats st = CompareValidPixels(parallel, reference, spec.width, spec.height);
            ReportComparison("matrix-cap" + std::to_string(caps[ci]) +
                             "-" + std::to_string(spec.width) + "x" + std::to_string(spec.height), st);
            TASK_CHECK(st.mismatches == 0);
        }
    }
    return 0;
}

// Group "frames": several distinct content patterns at fixed and varied sizes.
static int case_frames_content_variety(void)
{
    const FrameSpec specs[] = {
        {128, 64,  2001, 0, 1},  // gradient family
        {128, 64,  2002, 1, 1},  // checker + moving marker
        {128, 64,  2003, 2, 1},  // high frequency stripes
        {208, 112, 2004, 1, 1},  // larger checker, 16-aligned geometry
        {80,  80,  2005, 2, 1},  // small square high-frequency content
    };

    for (size_t si = 0; si < sizeof(specs) / sizeof(specs[0]); ++si) {
        const FrameSpec &spec = specs[si];
        std::vector<Sample> samples;
        TASK_CHECK(EncodeFrames(spec, samples));

        Image reference;
        TASK_CHECK(ReferenceDecode(samples[0], reference));

        Image parallel;
        TASK_CHECK(DecodeFresh(samples[0], 4, parallel));
        PixelStats st = CompareValidPixels(parallel, reference, spec.width, spec.height);
        ReportComparison("content-style" + std::to_string(spec.style) +
                         "-" + std::to_string(spec.width) + "x" + std::to_string(spec.height), st);
        TASK_CHECK(st.mismatches == 0);
    }
    return 0;
}

// Group "lifecycle": the very first frame of a brand new cap=4 handle.
static int case_lifecycle_first_frame_new_handle(void)
{
    const FrameSpec specs[] = {
        {128, 64,  3001, 0, 1},
        {144, 80,  3002, 1, 1},
        {48,  32,  3003, 2, 1},
        {256, 128, 3004, 1, 1},
        {64,  96,  3005, 0, 1},
    };

    for (size_t si = 0; si < sizeof(specs) / sizeof(specs[0]); ++si) {
        const FrameSpec &spec = specs[si];
        std::vector<Sample> samples;
        TASK_CHECK(EncodeFrames(spec, samples));

        Image reference;
        TASK_CHECK(ReferenceDecode(samples[0], reference));

        // A brand new handle for every frame, cap=4, first decode is the only one.
        Image first;
        TASK_CHECK(DecodeFresh(samples[0], 4, first));
        PixelStats st = CompareValidPixels(first, reference, spec.width, spec.height);
        ReportComparison("first-new-handle-" + std::to_string(spec.width) + "x" +
                         std::to_string(spec.height), st);
        TASK_CHECK(st.mismatches == 0);
    }
    return 0;
}

// Group "lifecycle": one long-lived instance decoding several consecutive
// frames from one encoder stream; the cap override is installed once and the
// decoder's pooled workers are reused across frames.
static int case_lifecycle_consecutive_frames_same_handle(void)
{
    const FrameSpec spec = {128, 64, 4001, 0, 4};
    std::vector<Sample> frames;
    TASK_CHECK(EncodeFrames(spec, frames));
    TASK_CHECK(frames.size() == 4);

    std::vector<Image> references(frames.size());
    for (size_t f = 0; f < frames.size(); ++f) {
        TASK_CHECK(ReferenceDecode(frames[f], references[f]));
    }

    DecoderSession session;
    TASK_CHECK(session.Open(frames[0], 4));   // CPUM=4 applied once, pool created here

    std::vector<uint16_t> previousWords;
    for (size_t f = 0; f < frames.size(); ++f) {
        Image current;
        TASK_CHECK(session.Decode(frames[f], current));
        TASK_CHECK(current.pitch == session.pitch);

        PixelStats st = CompareValidPixels(current, references[f], spec.width, spec.height);
        ReportComparison("same-handle-frame" + std::to_string(f), st);
        TASK_CHECK(st.mismatches == 0);

        // Consecutive frames carry different content; the decoder must not
        // hand back the previous frame's planes.  Keep a plain copy of the
        // previous decoded rows (Image owns an aligned buffer and is not
        // copied/moved here).
        size_t wordCount = (size_t)spec.height * (size_t)current.pitch / sizeof(uint16_t);
        const uint16_t *currentWords = current.mem.Words();
        if (f > 0) {
            unsigned changed = 0;
            for (size_t k = 0; k < wordCount; ++k) {
                if (previousWords[k] != currentWords[k]) {
                    ++changed;
                }
            }
            printf("  FRAMECHANGE f=%zu changed_components=%u\n", f, changed);
            TASK_CHECK(changed > (unsigned)spec.width * spec.height);
        }
        previousWords.assign(currentWords, currentWords + wordCount);
    }

    session.Close();
    return 0;
}

// Group "lifecycle": repeated close and reopen cycles, each on a fresh handle.
static int case_lifecycle_close_reopen(void)
{
    const FrameSpec specs[] = {
        {64,  64,  5001, 0, 1},
        {144, 80,  5002, 1, 1},
        {96,  48,  5003, 2, 1},
        {128, 64,  5004, 1, 1},
        {176, 80,  5005, 0, 1},
        {208, 112, 5006, 2, 1},
    };

    for (size_t cycle = 0; cycle < sizeof(specs) / sizeof(specs[0]); ++cycle) {
        const FrameSpec &spec = specs[cycle];
        std::vector<Sample> samples;
        TASK_CHECK(EncodeFrames(spec, samples));

        Image reference;
        TASK_CHECK(ReferenceDecode(samples[0], reference));

        for (int reopen = 0; reopen < 2; ++reopen) {
            Image image;
            TASK_CHECK(DecodeFresh(samples[0], 4, image));
            PixelStats st = CompareValidPixels(image, reference, spec.width, spec.height);
            ReportComparison("close-reopen-cycle" + std::to_string(cycle) + "-open" +
                             std::to_string(reopen), st);
            TASK_CHECK(st.mismatches == 0);
        }
    }
    return 0;
}

// Group "schedule": two independent instances of different geometry interleaved
// on one control thread, with a bounded condvar handshake and phase record.
static int case_schedule_interleaved_instances(void)
{
    const FrameSpec specA = {128, 64, 6001, 0, 2};
    const FrameSpec specB = {144, 80, 6002, 1, 2};

    std::vector<Sample> a, b;
    TASK_CHECK(EncodeFrames(specA, a));
    TASK_CHECK(EncodeFrames(specB, b));
    TASK_CHECK(a.size() == 2 && b.size() == 2);

    // Independent cap=1 references, computed before any scenario thread runs.
    Image refA0, refA1, refB0, refB1;
    TASK_CHECK(ReferenceDecode(a[0], refA0));
    TASK_CHECK(ReferenceDecode(a[1], refA1));
    TASK_CHECK(ReferenceDecode(b[0], refB0));
    TASK_CHECK(ReferenceDecode(b[1], refB1));

    ScenarioOutcome outcome;
    BoundedScenario runner;

    runner.Start([&]() {
        outcome.phases.Record("scenario_begin");

        DecoderSession instA, instB;
        outcome.phases.Record("A_open_begin");
        bool aOpen = instA.Open(a[0], 4);
        outcome.phases.Record(std::string("A_open_end:") + (aOpen ? "ok" : "FAIL"));
        outcome.phases.Record("B_open_begin");
        bool bOpen = instB.Open(b[0], 4);
        outcome.phases.Record(std::string("B_open_end:") + (bOpen ? "ok" : "FAIL"));
        if (!aOpen || !bOpen) {
            outcome.completed = true;
            return;
        }

        // Strictly serial control calls; the two handles are never shared
        // across threads.  Different geometries make any plane carry-over
        // from the other instance immediately visible.
        ScenarioDecodeStep(outcome, "A_f0", a[0], refA0, &instA);
        outcome.phases.Record("A_decode0_returned");
        ScenarioDecodeStep(outcome, "B_f0", b[0], refB0, &instB);
        outcome.phases.Record("B_decode0_returned");
        ScenarioDecodeStep(outcome, "A_f1", a[1], refA1, &instA);
        outcome.phases.Record("A_decode1_returned");
        ScenarioDecodeStep(outcome, "B_f1", b[1], refB1, &instB);
        outcome.phases.Record("B_decode1_returned");

        // Close A while B is still open: A's pool shutdown (STOP + join) must
        // not disturb B's independent pool or state.
        instA.Close();
        outcome.phases.Record("A_closed");

        ScenarioDecodeStep(outcome, "B_f1_after_A_close", b[1], refB1, &instB);
        outcome.phases.Record("B_decode_after_A_close_returned");

        // Reopen A after close and decode again (close/reopen handoff).
        DecoderSession instA2;
        bool a2Open = instA2.Open(a[0], 4);
        outcome.phases.Record(std::string("A_reopen_end:") + (a2Open ? "ok" : "FAIL"));
        if (a2Open) {
            ScenarioDecodeStep(outcome, "A_reopen_f0", a[0], refA0, &instA2);
            outcome.phases.Record("A_reopen_decode_returned");
        }

        instB.Close();
        outcome.phases.Record("B_closed");
        instA2.Close();
        outcome.phases.Record("A2_closed");

        outcome.phases.Record("scenario_end");
        outcome.completed = true;
    });

    if (RunBoundedScenario(outcome, runner, 120) != 0) {
        return 1;
    }

    // Read-only phase record assertions: every decode returns before its
    // session is closed and the interleaving order is the scripted one.
    std::vector<std::string> phases = outcome.phases.Snapshot();
    const std::vector<std::string> requiredOrder = {
        "A_open_end:ok", "B_open_end:ok",
        "step_returned:A_f0:pixel-ok", "A_decode0_returned",
        "step_returned:B_f0:pixel-ok", "B_decode0_returned",
        "step_returned:A_f1:pixel-ok",
        "step_returned:B_f1:pixel-ok",
        "A_closed",
        "step_returned:B_f1_after_A_close:pixel-ok",
        "B_decode_after_A_close_returned",
        "A_reopen_end:ok",
        "step_returned:A_reopen_f0:pixel-ok",
        "B_closed", "A2_closed", "scenario_end",
    };
    bool orderOk = PhaseSequenceContainsOrdered(phases, requiredOrder);
    if (!orderOk) {
        fprintf(stderr, "  phase ordering mismatch; recorded phases:\n");
        for (size_t i = 0; i < phases.size(); ++i) {
            fprintf(stderr, "    %s\n", phases[i].c_str());
        }
    }
    TASK_CHECK(orderOk);
    return 0;
}

// Group "schedule": deterministic bounded close/reopen handoff cycles with two
// independent instances alternating; each frame is pixel checked.  This is a
// fixed scripted sequence (not a probabilistic stress loop) and the condvar
// bound turns any pool shutdown/handoff hang into a failure.
static int case_schedule_shutdown_handoff_cycles(void)
{
    const FrameSpec specsA[] = {
        {128, 64,  7001, 0, 1},
        {96,  48,  7002, 2, 1},
        {160, 80,  7003, 1, 1},
    };
    const FrameSpec specsB[] = {
        {144, 80,  7101, 1, 1},
        {64,  64,  7102, 0, 1},
        {208, 112, 7103, 2, 1},
    };
    const int cycles = 4;

    struct CycleData {
        std::vector<Sample> a, b;
        Image refA, refB;
    };
    std::vector<CycleData> data(cycles);
    for (int c = 0; c < cycles; ++c) {
        const FrameSpec &sa = specsA[c % 3];
        const FrameSpec &sb = specsB[c % 3];
        FrameSpec fa = sa; fa.seed += (unsigned)c * 17u;
        FrameSpec fb = sb; fb.seed += (unsigned)c * 19u;
        TASK_CHECK(EncodeFrames(fa, data[c].a));
        TASK_CHECK(EncodeFrames(fb, data[c].b));
        TASK_CHECK(ReferenceDecode(data[c].a[0], data[c].refA));
        TASK_CHECK(ReferenceDecode(data[c].b[0], data[c].refB));
    }

    ScenarioOutcome outcome;
    BoundedScenario runner;

    runner.Start([&]() {
        outcome.phases.Record("cycles_begin");
        for (int c = 0; c < cycles; ++c) {
            DecoderSession instA, instB;
            bool aOpen = instA.Open(data[c].a[0], 4);
            outcome.phases.Record(std::string("cycle") + std::to_string(c) + "_A_open:" +
                                 (aOpen ? "ok" : "FAIL"));
            if (aOpen) {
                ScenarioDecodeStep(outcome, ("cycle" + std::to_string(c) + "_A").c_str(),
                                   data[c].a[0], data[c].refA, &instA);
            }
            instA.Close();
            outcome.phases.Record(std::string("cycle") + std::to_string(c) + "_A_closed");

            bool bOpen = instB.Open(data[c].b[0], 4);
            outcome.phases.Record(std::string("cycle") + std::to_string(c) +
                                  "_B_open:" + OkFailTag(bOpen));
            if (bOpen) {
                ScenarioDecodeStep(outcome, ("cycle" + std::to_string(c) + "_B").c_str(),
                                   data[c].b[0], data[c].refB, &instB);
            }
            instB.Close();
            outcome.phases.Record(std::string("cycle") + std::to_string(c) + "_B_closed");
        }
        outcome.phases.Record("cycles_end");
        outcome.completed = true;
    });

    if (RunBoundedScenario(outcome, runner, 180) != 0) {
        return 1;
    }

    std::vector<std::string> phases = outcome.phases.Snapshot();
    // Every cycle must have the full open -> decode -> close handoff for both
    // instances, in order.
    for (int c = 0; c < cycles; ++c) {
        const std::vector<std::string> required = {
            "cycle" + std::to_string(c) + "_A_open:ok",
            "step_returned:cycle" + std::to_string(c) + "_A:pixel-ok",
            "cycle" + std::to_string(c) + "_A_closed",
            "cycle" + std::to_string(c) + "_B_open:ok",
            "step_returned:cycle" + std::to_string(c) + "_B:pixel-ok",
            "cycle" + std::to_string(c) + "_B_closed",
        };
        TASK_CHECK(PhaseSequenceContainsOrdered(phases, required));
    }
    TASK_CHECK(PhaseSequenceContainsOrdered(phases, {"cycles_begin", "cycles_end"}));
    return 0;
}

// ---------------------------------------------------------------------------
// Registry consumed by task_support/driver.c
// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
    {"frames",     "cap_matrix_sizes_and_caps",       case_frames_cap_matrix},
    {"frames",     "distinct_content_patterns",        case_frames_content_variety},
    {"lifecycle",  "first_frame_new_handle",          case_lifecycle_first_frame_new_handle},
    {"lifecycle",  "consecutive_frames_same_handle",  case_lifecycle_consecutive_frames_same_handle},
    {"lifecycle",  "close_reopen_cycles",             case_lifecycle_close_reopen},
    {"schedule",   "two_instances_interleaved",       case_schedule_interleaved_instances},
    {"schedule",   "shutdown_handoff_cycles",         case_schedule_shutdown_handoff_cycles},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
