////////////////////////////////////////////////////////////////////////////////
///
/// BoundedPipeline.h : pre-allocated, back-pressure aware processing mode for
/// SoundTouch.
///
/// Unlike the legacy putSamples/receiveSamples/flush interface, the bounded
/// pipeline never grows its work area with the length of the input stream and
/// never allocates, frees or locks while a stream is being processed. Every
/// internal FIFO is sized at prepareBounded() time (at most
/// BOUNDED_MAX_FIFO_FRAMES frames each) and processBounded() drives the real
/// WSOLA (TDStretch), cubic rate transposition, anti-alias FIR and FIFO
/// production paths directly, honouring the caller's output capacity as
/// back-pressure.
///
////////////////////////////////////////////////////////////////////////////////

#ifndef BOUNDED_PIPELINE_H
#define BOUNDED_PIPELINE_H

#include <cstddef>
#include <cstdint>
#include "SoundTouch.h"

namespace soundtouch
{

/// Hard upper bound, in frames, of every production FIFO used by the bounded
/// pipeline, including the intermediate queues between processing stages.
constexpr uint BOUNDED_MAX_FIFO_FRAMES = 65536u;

/// Internal bounded-mode bookkeeping. Defined in BoundedPipeline.cpp so that
/// SoundTouch can hold the object by pointer without exposing the processing
/// internals in the public header.
class BoundedState;

/// Validate the SoundTouch configuration for bounded mode. Returns true when
/// the current setup is supported (floating point samples, 48 kHz, 1/2/6
/// channels, rate and tempo inside [0.5, 2], unit pitch, cubic interpolation
/// and a 64 tap anti-alias filter). Does not throw.
bool boundedConfigSupported(const SoundTouch &st);

/// Allocate and initialise the bounded work area. Throws std::invalid_argument
/// when the configuration is unsupported (the SoundTouch object is left
/// untouched) and std::logic_error when audio has already been delivered.
BoundedState *boundedCreate(SoundTouch &st);

/// Destroy the bounded work area, releasing every buffer it owns.
void boundedDestroy(BoundedState *state);

/// Reset stream state for a new segment while keeping the configuration and
/// every pre-allocated buffer.
void boundedClear(BoundedState &state);

/// Drive one bounded processing step; see SoundTouch::processBounded.
BoundedResult boundedProcess(BoundedState &state,
                             const SAMPLETYPE *input,
                             uint inputFrames,
                             SAMPLETYPE *output,
                             uint outputCapacity,
                             bool final);

/// Test/inspection view of the pre-allocated bounded work area.
struct BoundedDebugInfo
{
    bool active;                       ///< prepareBounded() has been called
    bool finished;                     ///< the current segment has completed
    uint inputRingCapacityFrames;      ///< caller input ring capacity
    uint outputRingCapacityFrames;     ///< caller output ring capacity
    uint stageFifoCapacityFrames;      ///< each production stage FIFO capacity
    uint maxFifoCapacityFrames;        ///< largest FIFO capacity in the pipeline
    uint inputRingUsedFrames;          ///< frames currently held in input ring
    uint outputRingUsedFrames;         ///< frames currently held in output ring
};

/// Read the bounded work area status. Returns an inactive record when bounded
/// mode has not been prepared. Never allocates.
BoundedDebugInfo boundedGetDebugInfo(const SoundTouch &st);

} // namespace soundtouch

#endif // BOUNDED_PIPELINE_H
