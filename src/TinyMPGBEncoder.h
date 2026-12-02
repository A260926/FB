#pragma once
#include "encoder/mpg_b_interval_encoder.h"
#include "StdAllocator.h"
#ifdef ESP32
#include "PSRAMAllocatorESP32.h"
#endif

/*
 * TinyMPGBEncoder: a minimal MPEG-1 (ISO/IEC 11172-2) *inter-frame*
 * encoder for microcontrollers - fixed I,B,B intervals (an I anchor every
 * third display picture, the two pictures between anchors coded as
 * B-pictures predicted from both reconstructed anchors). This complements
 * TinyMPGEncoder (TinyMPGEncoder.h), which stays intra-only; the two are
 * independent and the original's API/output are unchanged.
 *
 * Usage (display-order input, coding-order output):
 *   using namespace tinympg;
 *   TinyMPGBEncoder<> enc;
 *   enc.setSize(176, 144);   // 16..352 x 16..288, each a multiple of 16
 *   enc.setFrameRate(25);
 *
 *   for each display picture i, for each call:
 *     if (enc.submitFrame(y, u, v, qp) != BIntervalStatus::kOk) {
 *       // e.g. kRejectedBusy: drain first
 *     }
 *     drain();  // repeatedly: enc.takePicture(...) until kNoOutput
 *
 *   enc.finish();  // promote the trailing picture(s) to a legal ending
 *   drain();
 *
 * A successful submitFrame() takes its own copy of the pixels and the QP
 * in effect for that picture - the caller may overwrite the source
 * immediately afterward. Each successful submission gets the next
 * display number (0, 1, 2, ...). Output is delivered in *coding* order,
 * one whole picture per takePicture() call, with each picture's
 * temporal_reference set to its display number % 1024 (never its output
 * position). Submitting displays 0,1,2,3 yields I0, I3, B1, B2; then
 * 4,5,6 yields I6, B4, B5.
 *
 * The Allocator template parameter (default StdAllocator<uint8_t>, see
 * StdAllocator.h) backs a fixed six-picture pixel pool, four bounded
 * compressed-output stores, and a fixed per-macroblock plan workspace -
 * never the whole video or the whole compressed stream. It should follow
 * the same "return nullptr, don't throw" contract StdAllocator/
 * PSRAMAllocatorESP32 do (see StdAllocator.h) so an out-of-memory
 * condition surfaces as BIntervalStatus::kAllocationError instead of
 * crashing. Plain YUV submission itself is copied into the pre-allocated
 * pool and performs no per-picture allocation on the hot path.
 */
namespace tinympg {

/**
 * Public-facing inter-frame encoder API. Thin wrapper over the internal
 * BIntervalEncoder (encoder/mpg_b_interval_encoder.h); see that file's
 * comment for the full ordering, buffering, and skip-semantics design.
 *
 * Result codes (BIntervalStatus), documented on each method below:
 *   kOk              submit accepted / a picture was copied out
 *   kNoOutput        take: nothing ready yet (call again after more input / finish)
 *   kBufferTooSmall  take: dst too small; *bytesWritten = 0, nothing consumed -
 *                    retry with more room yields identical bytes/metadata
 *   kRejectedBusy    submit: undrained output pending; input NOT accepted
 *   kRejectedClosed  submit: finish() already called; input NOT accepted
 *   kRejectedInvalid submit: size/QP/plan invalid; input NOT accepted
 *   kAllocationError submit: workspace allocation failed; input NOT accepted
 */
template <typename Allocator = StdAllocator<uint8_t>>
class TinyMPGBEncoder {
 public:
  /// Sets the sequence dimensions. Both must be 16..352 and 16..288 (the
  /// upstream MPG_MAX_WIDTH/MPG_MAX_HEIGHT defaults) and multiples of 16;
  /// anything else is rejected and no input is accepted afterwards until a
  /// valid call. Dimensions are fixed for a sequence - changing them after
  /// a successful submitFrame() fails.
  bool setSize(int width, int height) {
    if (engine_.started()) return width == engine_.width() && height == engine_.height();
    return engine_.configure(width, height, frameRate_);
  }
  int width() const { return engine_.width(); }
  int height() const { return engine_.height(); }

  /// Sets the sequence frame rate (24/25/30/50/60 map to their own code,
  /// anything else to 25). Fixed for a sequence - ignored once the first
  /// picture has been submitted. Cosmetic for this encoder.
  void setFrameRate(int fps) {
    if (engine_.started()) return;
    frameRate_ = fps;
    engine_.setFrameRate(fps);
  }

  /// Number of macroblocks per row / total - index a per-macroblock plan as
  /// mbY * macroblockColumns() + mbX.
  int macroblockColumns() const { return engine_.macroblockColumns(); }
  int macroblockRows() const { return engine_.macroblockRows(); }
  int macroblockCount() const { return engine_.macroblockCount(); }

  /**
   * Submits one display-order YUV 4:2:0 picture. On kOk the encoder has
   * copied the pixels and this picture's QP; the caller may then overwrite
   * the source. Produces no output immediately - drain takePicture() after
   * each submit (and after finish()).
   *
   * `plan`/`planCount` is the optional per-macroblock B plan (see
   * BIntervalMacroblockPlan: four modes, half-pel vectors in [-16,15]);
   * pass plan = nullptr for the default all-zero bidirectional plan. A
   * supplied plan must have planCount == macroblockCount() and every entry
   * in range, or the submission is rejected (nothing accepted). Plans are
   * ignored on I anchors. Plans are stored with the submitted display
   * picture.
   */
  BIntervalStatus submitFrame(const uint8_t* srcY, const uint8_t* srcU, const uint8_t* srcV,
                              int qp, const BIntervalMacroblockPlan* plan = nullptr,
                              size_t planCount = 0) {
    return lastStatus_ = engine_.submit(srcY, width(), srcU, srcV, width() / 2, qp, plan, planCount);
  }

  /// Explicit-stride counterpart of submitFrame(), for padded source planes.
  BIntervalStatus submitFrameExplicit(const uint8_t* srcY, int srcStrideY, const uint8_t* srcU,
                                      const uint8_t* srcV, int srcStrideC, int qp,
                                      const BIntervalMacroblockPlan* plan = nullptr,
                                      size_t planCount = 0) {
    return lastStatus_ =
               engine_.submit(srcY, srcStrideY, srcU, srcV, srcStrideC, qp, plan, planCount);
  }

  /// True if a picture is ready for takePicture() right now.
  bool hasOutput() const { return engine_.hasPendingOutput(); }
  /// Number of pictures currently waiting in the output queue.
  int pendingPictures() const { return engine_.pendingPictures(); }

  /**
   * Copies out the next ready picture in coding order. On kOk, `dst` holds
   * one complete picture's bytes (picture_header + slices; the first
   * picture of a sequence also carries the sequence and GOP headers),
   * *bytesWritten is the byte count, and *info (if non-null) gives the
   * picture's display number, coding type (1=I, 3=B), and
   * temporal_reference. Each call delivers exactly one whole picture.
   *
   * kNoOutput if nothing is ready. kBufferTooSmall if `dstCapacity` is too
   * small: *bytesWritten = 0, and nothing is consumed - a retry with enough
   * room returns exactly the same bytes and metadata as a run with no
   * failed take would.
   */
  BIntervalStatus takePicture(uint8_t* dst, size_t dstCapacity, size_t* bytesWritten,
                              BIntervalPictureInfo* info = nullptr) {
    return lastStatus_ = engine_.takePicture(dst, dstCapacity, bytesWritten, info);
  }

  /**
   * Ends the sequence: promotes the last still-held input to an I anchor and
   * queues any remaining held picture as a B before it (e.g. stopping after
   * display 8 with I6 already out -> I8, B7; stopping after display 7 ->
   * I7). Output is then drained with takePicture() as usual. Idempotent -
   * repeated finish() calls, or finish() with nothing buffered, emit
   * nothing further. After finish(), submitFrame() returns
   * kRejectedClosed.
   */
  BIntervalStatus finish() { return lastStatus_ = engine_.finish(); }

  /// The status of the most recent submit/take/finish call.
  BIntervalStatus lastStatus() const { return lastStatus_; }

  /**
   * Discards any un-drained output and any held inputs, and restarts display
   * numbering at 0 (a fresh sequence on the next submitFrame()). Workspace
   * allocations are retained for reuse. A subsequent finish()/takePicture()
   * with nothing queued produces nothing.
   */
  void reset() {
    engine_.reset();
    lastStatus_ = BIntervalStatus::kOk;
  }

 private:
  BIntervalEncoder<Allocator> engine_;
  BIntervalStatus lastStatus_ = BIntervalStatus::kOk;
  int frameRate_ = 25;
};

}  // namespace tinympg
