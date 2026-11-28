////////////////////////////////////////////////////////////////////////////////
///
/// BoundedPipeline.cpp : pre-allocated bounded processing mode for SoundTouch.
///
/// The bounded mode drives the *real* production algorithms of the library
/// directly instead of wrapping the legacy putSamples/flush interface:
///   - TDStretch (WSOLA-like time stretching) for tempo,
///   - TransposerBase cubic interpolation for playback rate,
///   - AAFilter/FIRFilter (64 tap low pass) for anti-aliasing,
///   - the FIFOSampleBuffer FIFO pipes owned by the processing stages.
///
/// SoundTouch::putSamples() itself pushes whole batches into self-growing
/// FIFOs. Bounded mode instead:
///   - accepts caller frames into a fixed-capacity ring FIFO (back-pressure),
///   - feeds the processing stages in small bounded chunks through their real
///     putSamples()/moveSamples() production paths,
///   - drains the final stage after every chunk into another fixed ring,
///   - delivers only what the caller's output capacity accepts.
///
/// Every FIFO and scratch buffer is allocated once in prepareBounded();
/// processBounded()/clearBounded() neither allocate nor free nor lock.
/// End-of-stream compensation uses the same zero-frame production path as the
/// legacy flush() but respects output back-pressure and stops at the exact
/// ideal output duration.
///
////////////////////////////////////////////////////////////////////////////////

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <new>
#include <stdexcept>
#include <vector>

#include "BoundedPipeline.h"

#include "AAFilter.h"
#include "FIRFilter.h"
#include "FIFOSampleBuffer.h"
#include "InterpolateCubic.h"
#include "RateTransposer.h"
#include "SoundTouch.h"
#include "TDStretch.h"

namespace soundtouch
{

namespace
{

// Caller-facing ring FIFO capacity. Stays at or below the documented
// 65536 frame limit and always leaves room for a full WSOLA output burst.
constexpr uint RING_CAPACITY = 8192u;

// Every production stage FIFO (rate transposer input/mid/output and WSOLA
// input/output) is pre-warmed to this fixed capacity.
constexpr uint STAGE_FIFO_CAPACITY = 16384u;

// Real frames are handed to the production stages in chunks of this size.
constexpr uint CHUNK_FRAMES = 256u;

// The legacy flush() pushes zero frames in 64 frame pieces, at most 128 times.
constexpr uint ZERO_CHUNK = 64u;
constexpr uint MAX_FLUSH_ZEROS = 128u * ZERO_CHUNK;

// A chunk is only fed while the output ring has room for a worst-case WSOLA
// output burst (seekWindowLength <= 6000 frames at 48 kHz) plus the chunk.
constexpr uint FEED_GUARD = 6000u + CHUNK_FRAMES;

static_assert(RING_CAPACITY <= BOUNDED_MAX_FIFO_FRAMES,
              "bounded ring FIFO exceeds the documented frame limit");
static_assert(STAGE_FIFO_CAPACITY <= BOUNDED_MAX_FIFO_FRAMES,
              "bounded stage FIFO exceeds the documented frame limit");
static_assert(RING_CAPACITY >= FEED_GUARD,
              "output ring must hold at least one WSOLA burst");

/// Fixed capacity ring FIFO of interleaved multi-channel frames. Storage is
/// allocated exactly once by the constructor; push/pull never allocate.
class FrameFifo
{
public:
    FrameFifo(uint numChannels, uint capacityFrames)
        : store(static_cast<std::size_t>(numChannels) * capacityFrames),
          cap(capacityFrames),
          ch(numChannels),
          count(0),
          head(0)
    {
    }

    uint capacityFrames() const { return cap; }
    uint numFrames() const { return count; }
    uint freeFrames() const { return cap - count; }
    bool isEmpty() const { return count == 0; }

    void clear()
    {
        count = 0;
        head = 0;
    }

    /// Append up to maxFrames interleaved frames from src. Returns the number
    /// of frames actually accepted (limited by free capacity).
    uint push(const SAMPLETYPE *src, uint maxFrames)
    {
        uint n = std::min(maxFrames, freeFrames());
        uint tail = (head + count) % cap;
        uint first = std::min(n, cap - tail);
        std::memcpy(store.data() + static_cast<std::size_t>(tail) * ch, src,
                    static_cast<std::size_t>(first) * ch * sizeof(SAMPLETYPE));
        if (n > first)
        {
            std::memcpy(store.data(),
                        src + static_cast<std::size_t>(first) * ch,
                        static_cast<std::size_t>(n - first) * ch *
                            sizeof(SAMPLETYPE));
        }
        count += n;
        return n;
    }

    /// Copy up to maxFrames frames out into dest, removing them from the ring.
    uint pull(SAMPLETYPE *dest, uint maxFrames)
    {
        uint n = std::min(maxFrames, count);
        uint first = std::min(n, cap - head);
        std::memcpy(dest,
                    store.data() + static_cast<std::size_t>(head) * ch,
                    static_cast<std::size_t>(first) * ch * sizeof(SAMPLETYPE));
        if (n > first)
        {
            std::memcpy(dest + static_cast<std::size_t>(first) * ch,
                        store.data(),
                        static_cast<std::size_t>(n - first) * ch *
                            sizeof(SAMPLETYPE));
        }
        head = (head + n) % cap;
        count -= n;
        return n;
    }

private:
    std::vector<SAMPLETYPE> store;
    uint cap;
    uint ch;
    uint count;
    uint head;
};

/// Pre-warm a legacy FIFOSampleBuffer to a fixed capacity so that the
/// production paths never trip its self-growing allocator afterwards.
void preWarm(FIFOSampleBuffer &buffer, uint frames)
{
    buffer.ptrEnd(frames);   // ensureCapacity() to the requested size
    buffer.putSamples(frames);
    buffer.clear();          // keep the storage, drop the bookkeeping count
}

/// Ideal output duration for N input frames: floor(N/(rate*tempo) + 0.5).
uint idealOutputFrames(uint inputFrames, float rateValue, float tempoValue)
{
    double value = static_cast<double>(inputFrames) /
                   (static_cast<double>(rateValue) *
                    static_cast<double>(tempoValue));
    return static_cast<uint>(std::floor(value + 0.5));
}

} // namespace

class BoundedState
{
public:
    SoundTouch *owner;
    uint channels;
    float rate;
    float tempo;
    bool rateDown;              // rate <= 1: rate stage precedes WSOLA
    bool useAA;

    // Caller-facing bounded rings (real frames, compensation zeros, output).
    FrameFifo inRing;
    FrameFifo outRing;

    // Pre-allocated scratch storage; never reallocated on the hot path.
    std::vector<SAMPLETYPE> chunkScratch;
    std::vector<SAMPLETYPE> zeroBlock;

    // Stream bookkeeping.
    uint totalAccepted;         // real caller frames accepted since reset
    uint totalDelivered;        // frames handed to the caller since reset
    uint targetFrames;          // exact ideal output duration of the segment
    uint zeroFed;               // compensation zero frames pushed into inRing
    bool finalLocked;
    bool zeroing;
    bool finished;

    BoundedState(SoundTouch &st, uint ch, float rateValue, float tempoValue,
                 bool aaEnabled)
        : owner(&st),
          channels(ch),
          rate(rateValue),
          tempo(tempoValue),
          rateDown(rateValue <= 1.0f),
          useAA(aaEnabled),
          inRing(ch, RING_CAPACITY),
          outRing(ch, RING_CAPACITY),
          chunkScratch(static_cast<std::size_t>(CHUNK_FRAMES) * ch),
          zeroBlock(static_cast<std::size_t>(ZERO_CHUNK) * ch,
                    static_cast<SAMPLETYPE>(0)),
          totalAccepted(0),
          totalDelivered(0),
          targetFrames(0),
          zeroFed(0),
          finalLocked(false),
          zeroing(false),
          finished(false)
    {
        RateTransposer *rt = st.pRateTransposer;
        TDStretch *td = st.pTDStretch;

        // Lock every production FIFO to a fixed capacity.
        preWarm(rt->inputBuffer, STAGE_FIFO_CAPACITY);
        preWarm(rt->midBuffer, STAGE_FIFO_CAPACITY);
        preWarm(rt->outputBuffer, STAGE_FIFO_CAPACITY);
        preWarm(td->inputBuffer, STAGE_FIFO_CAPACITY);
        preWarm(td->outputBuffer, STAGE_FIFO_CAPACITY);

        resetStream();
    }

    /// Restore the stream state of a freshly configured instance while keeping
    /// every allocation intact.
    void resetStream()
    {
        inRing.clear();
        outRing.clear();
        totalAccepted = 0;
        totalDelivered = 0;
        targetFrames = 0;
        zeroFed = 0;
        finalLocked = false;
        zeroing = false;
        finished = false;

        RateTransposer *rt = owner->pRateTransposer;
        TDStretch *td = owner->pTDStretch;
        rt->clear();
        td->clear();
        // RateTransposer::clear() leaves the interpolator phase untouched and
        // TDStretch::clear() leaves skipFract untouched; reset them explicitly
        // so a cleared pipeline is bit-identical to a new instance.
        rt->pTransposer->resetRegisters();
        td->skipFract = 0.0f;
    }

    /// The FIFO the caller ultimately drains from.
    FIFOSamplePipe *finalPipe() const
    {
        return rateDown
                   ? static_cast<FIFOSamplePipe *>(
                         owner->pTDStretch->getOutput())
                   : static_cast<FIFOSamplePipe *>(
                         owner->pRateTransposer->getOutput());
    }

    /// Move one bounded chunk through the real production stages. This mirrors
    /// SoundTouch::putSamples(), including the stage ordering selected by rate.
    void feedChunk()
    {
        uint n = inRing.pull(chunkScratch.data(), CHUNK_FRAMES);
        if (n == 0u) return;

        if (rateDown)
        {
            // rate <= 1: cubic rate stage (with AA) first, then WSOLA tempo.
            owner->pRateTransposer->putSamples(chunkScratch.data(), n);
            owner->pTDStretch->moveSamples(*owner->pRateTransposer);
        }
        else
        {
            // rate > 1: WSOLA tempo first, then the AA filter and cubic rate
            // stage.
            owner->pTDStretch->putSamples(chunkScratch.data(), n);
            owner->pRateTransposer->moveSamples(*owner->pTDStretch);
        }
    }

    /// Move whatever the final production stage holds into the bounded output
    /// ring, limited by its free capacity. No frame is ever dropped.
    void drainFinalStage()
    {
        FIFOSamplePipe *pipe = finalPipe();
        uint n = std::min(pipe->numSamples(), outRing.freeFrames());
        if (n == 0u) return;
        outRing.push(pipe->ptrBegin(), n);
        pipe->receiveSamples(n);
    }
};

bool boundedConfigSupported(const SoundTouch &st)
{
#ifdef SOUNDTOUCH_FLOAT_SAMPLES
    if (st.bSrateSet != TRUE) return false;
    if (st.channels != 1u && st.channels != 2u && st.channels != 6u)
    {
        return false;
    }

    int sampleRate = 0;
    st.pTDStretch->getParameters(&sampleRate, nullptr, nullptr, nullptr);
    if (sampleRate != 48000) return false;

    if (!(st.rate >= 0.5f && st.rate <= 2.0f)) return false;
    if (!(st.tempo >= 0.5f && st.tempo <= 2.0f)) return false;
    if (st.virtualPitch != 1.0f) return false;

    // The anti-alias filter may be disabled, but when enabled it must be the
    // supported 64 tap design.
    if (st.pRateTransposer->isAAFilterEnabled() == TRUE &&
        st.pRateTransposer->getAAFilter()->getLength() != 64)
    {
        return false;
    }

    return true;
#else
    return false;
#endif
}

BoundedState *boundedCreate(SoundTouch &st)
{
    // Validate before touching anything so an unsupported configuration
    // leaves the SoundTouch instance unchanged.
    if (!boundedConfigSupported(st))
    {
        throw std::invalid_argument(
            "SoundTouch::prepareBounded: unsupported configuration");
    }
    if (st.bAudioDelivered == TRUE)
    {
        throw std::logic_error(
            "SoundTouch::prepareBounded: audio has already been supplied");
    }

    return new BoundedState(st, st.channels, st.rate, st.tempo,
                            st.pRateTransposer->isAAFilterEnabled() == TRUE);
}

void boundedDestroy(BoundedState *state)
{
    delete state;
}

void boundedClear(BoundedState &state)
{
    state.resetStream();
}

BoundedResult boundedProcess(BoundedState &s,
                             const SAMPLETYPE *input,
                             uint inputFrames,
                             SAMPLETYPE *output,
                             uint outputCapacity,
                             bool final)
{
    BoundedResult result{0, 0, false};

    // ---- Argument validation: an illegal call must not advance anything. ----
    if (inputFrames > 0u && input == nullptr)
    {
        throw std::invalid_argument(
            "processBounded: null input pointer with non-zero inputFrames");
    }
    if (outputCapacity > 0u && output == nullptr)
    {
        throw std::invalid_argument(
            "processBounded: null output pointer with non-zero capacity");
    }
    if (s.finished)
    {
        if (inputFrames != 0u)
        {
            throw std::logic_error(
                "processBounded: stream has already finished");
        }
        result.finished = true;
        return result;
    }
    if (s.finalLocked && inputFrames != 0u)
    {
        throw std::logic_error(
            "processBounded: final is locked, only zero-input drain calls "
            "are allowed");
    }
    if (inputFrames > 0u && outputCapacity > 0u)
    {
        const SAMPLETYPE *inFirst = input;
        const SAMPLETYPE *inLast =
            input + static_cast<std::size_t>(inputFrames) * s.channels;
        const SAMPLETYPE *outFirst = output;
        const SAMPLETYPE *outLast =
            output + static_cast<std::size_t>(outputCapacity) * s.channels;
        // std::less gives a defined total order even for unrelated pointers.
        std::less<const SAMPLETYPE *> before;
        if (before(inFirst, outLast) && before(outFirst, inLast))
        {
            throw std::invalid_argument(
                "processBounded: input and output buffers must not overlap");
        }
    }

    // ---- Accept caller frames under back-pressure. -------------------------
    if (inputFrames > 0u)
    {
        uint accepted = s.inRing.push(input, inputFrames);
        s.totalAccepted += accepted;
        result.consumed = accepted;

        // final locks only once every frame offered in this call has been
        // received. A partially accepted final chunk is simply re-offered.
        if (final && accepted == inputFrames)
        {
            s.finalLocked = true;
            s.zeroing = true;
            s.targetFrames =
                idealOutputFrames(s.totalAccepted, s.rate, s.tempo);
        }
    }
    else if (final && !s.finalLocked)
    {
        // Zero-input final: all real frames were accepted by earlier calls.
        s.finalLocked = true;
        s.zeroing = true;
        s.targetFrames =
            idealOutputFrames(s.totalAccepted, s.rate, s.tempo);
    }

    const uint ch = s.channels;

    // ---- Production loop with real back-pressure. --------------------------
    //
    // Every iteration feeds one bounded chunk, drains the final stage, hands
    // frames to the caller and, when needed, stages compensation zeros. The
    // loop exits as soon as no component can make progress.
    for (;;)
    {
        bool progressed = false;

        // 1. Feed one chunk into the real processing stages when the output
        //    ring has room for a full worst-case WSOLA burst.
        if (!s.inRing.isEmpty() &&
            s.outRing.freeFrames() >= FEED_GUARD)
        {
            uint before = s.inRing.numFrames();
            s.feedChunk();
            if (s.inRing.numFrames() != before) progressed = true;
        }

        // 2. Move ready frames from the final stage into the output ring.
        uint pipeBefore = s.finalPipe()->numSamples();
        s.drainFinalStage();
        if (s.finalPipe()->numSamples() != pipeBefore) progressed = true;

        // 3. Deliver as many frames as the caller accepts. After final is
        //    locked, never hand over more than the ideal segment duration.
        if (!s.outRing.isEmpty() && result.produced < outputCapacity)
        {
            uint take = std::min(s.outRing.numFrames(),
                                 outputCapacity - result.produced);
            if (s.finalLocked)
            {
                uint producedTotal = s.totalDelivered + result.produced;
                uint remaining =
                    s.targetFrames > producedTotal
                        ? s.targetFrames - producedTotal
                        : 0u;
                take = std::min(take, remaining);
            }
            if (take > 0u)
            {
                s.outRing.pull(
                    output +
                        static_cast<std::size_t>(result.produced) * ch,
                    take);
                result.produced += take;
                progressed = true;
            }
        }

        // 4. Stage end-of-stream zeros through the identical production path,
        //    only while more output is still needed. A repeated final flag
        //    never restarts this feed and the budget is fixed independently
        //    of the stream length.
        if (s.zeroing && s.zeroFed < MAX_FLUSH_ZEROS)
        {
            uint inFlight = s.outRing.numFrames() +
                            s.finalPipe()->numSamples();
            uint producedTotal = s.totalDelivered + result.produced;
            bool needMore = producedTotal + inFlight < s.targetFrames;
            if (needMore && s.inRing.freeFrames() >= ZERO_CHUNK)
            {
                uint z = s.inRing.push(s.zeroBlock.data(), ZERO_CHUNK);
                s.zeroFed += z;
                progressed = true;
            }
        }

        // 5. Completion: the exact ideal duration has been delivered.
        if (s.finalLocked &&
            s.totalDelivered + result.produced >= s.targetFrames)
        {
            s.totalDelivered += result.produced;
            s.finished = true;
            result.finished = true;
            return result;
        }

        // Output buffer full: apply back-pressure, the caller re-invokes.
        if (result.produced >= outputCapacity) break;

        // Nothing could move: internal FIFOs are saturated or the pipeline is
        // idle waiting for more input/output room.
        if (!progressed) break;
    }

    s.totalDelivered += result.produced;
    result.finished = s.finished;
    return result;
}

BoundedDebugInfo boundedGetDebugInfo(const SoundTouch &st)
{
    BoundedDebugInfo info{false, false, RING_CAPACITY, RING_CAPACITY,
                          STAGE_FIFO_CAPACITY,
                          std::max(RING_CAPACITY, STAGE_FIFO_CAPACITY), 0u, 0u};
    if (st.boundedState != nullptr)
    {
        const BoundedState &s = *st.boundedState;
        info.active = true;
        info.finished = s.finished;
        info.inputRingUsedFrames = s.inRing.numFrames();
        info.outputRingUsedFrames = s.outRing.numFrames();
    }
    return info;
}

} // namespace soundtouch
