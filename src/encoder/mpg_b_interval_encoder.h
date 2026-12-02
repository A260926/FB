#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "mpg_bitwriter.h"
#include "mpg_headers_write.h"
#include "mpg_macroblock_encode.h"
#include "../decoder/mpg_idct.h"
#include "../decoder/mpg_motion.h"
#include "../common/mpg_frame.h"
#include "../common/mpg_tables.h"
#include "../common/mpg_vlc_tables.h"
#include "../mpg_config.h"
#include "../StdAllocator.h"

/*
 * Header-only. Inter-frame ("B interval") MPEG-1 encoder: an I anchor
 * every third *display* picture, with the two pictures between consecutive
 * anchors coded as B-pictures using both reconstructed anchors for
 * bidirectional prediction (ISO/IEC 11172-2 clause 7.6.5). This is the
 * engine behind the public TinyMPGBEncoder<Allocator> facade (see
 * TinyMPGBEncoder.h); most callers should use that instead of this class.
 *
 * Unlike encoder/mpg_encoder.h's intra-only Encoder, this one *must* keep
 * reconstructed anchors around: a B-picture's prediction is computed from
 * the decoded (dequantized) anchor pictures, not the original source
 * samples - using the source here would make every B-picture disagree with
 * what a real decoder reconstructs from the same bitstream. So each I
 * anchor is quantized, written, *and* immediately reconstructed in place
 * (the same dequantize+IDCT path decoder/mpg_macroblock.h uses) before it
 * can serve as a reference.
 *
 * ## Picture ordering
 *
 * Input is submitted in display order; output is delivered in *coding*
 * order (the order pictures appear in the bitstream), which for an
 * I,B,B,I pattern is anchor-then-B, not display order - e.g. submitting
 * displays 0,1,2,3 yields output pictures I0, I3, B1, B2 (I0 and I3 both
 * precede the B-pictures that display between them, clause 2.4.3.6's note
 * on temporal_reference). Each picture's temporal_reference is written as
 * its *display* number modulo 1024, never its output position.
 *
 * ## Buffering / memory
 *
 * Exactly three live pictures can be outstanding as *input* at any time
 * (the current leading anchor plus up to two held B-pictures), and at most
 * two reconstructed anchors plus those held inputs are ever resident at
 * once; the pixel pool below is therefore a fixed six-picture workspace
 * (see kFrameSlots), never growing with sequence length. Compressed output
 * is likewise bounded to at most four pictures' worth (the largest single
 * burst is I_prev, I_cur, B, B when an anchor arrives), so neither the
 * whole video nor the whole compressed stream is ever accumulated. A fixed
 * per-macroblock plan workspace (four held-B plans at MPG_MAX_MBS entries)
 * backs the optional caller-supplied motion field.
 *
 * ## Legal tail
 *
 * Two pictures between anchors means a sequence can end 1 or 2 displays
 * past its last anchor. At finish() the *last* still-held input is promoted
 * to an I anchor (it has no future anchor to predict its B partners from
 * otherwise), and the remaining held picture, if any, is coded as a B
 * between the previous anchor and that promoted one - e.g. finishing after
 * display 8 with I6 already out emits I8 then B7; finishing after display 7
 * emits I7.
 *
 * ## Skip semantics
 *
 * Slice rows are written one per macroblock row, with the first and last
 * macroblock of every row always explicitly coded (a trailing skip run
 * would be swallowed by the decoder's end-of-slice guard, and a leading
 * one would be read as the slice's start column rather than a skipped
 * macroblock). A middle macroblock whose quantized residual is entirely
 * zero is written as a skipped macroblock *only* when a skip would inherit
 * exactly its prediction mode and final motion vector(s) from the previous
 * real macroblock (clause 7.6.6) - a P-picture's unconditional
 * forward/zero-vector skip rule does not apply to B-pictures.
 */

namespace tinympg {

/// Prediction mode a caller-supplied per-macroblock B-picture plan requests.
enum class BIntervalMode : uint8_t {
  kBidirectional,  ///< average of forward and backward predictions (the default)
  kForward,        ///< forward (temporally past) anchor only
  kBackward,       ///< backward (temporally future) anchor only
  kIntra,          ///< code this macroblock intra (no prediction)
};

/// One motion vector, in half-pel units, each component in [-16, 15].
struct BIntervalVector {
  int8_t x;
  int8_t y;
};

/**
 * Optional per-macroblock plan for one B-picture, for an offline editor
 * that has already computed its own motion field. Plans are stored with the
 * submitted display picture and are ignored on I anchors (and on the
 * promoted final I). Indexed row-major: mbY * macroblockColumns + mbX.
 * The default plan (mode kBidirectional, both vectors zero) is used for
 * every macroblock when a submission carries no plan - this encoder does no
 * motion search.
 */
struct BIntervalMacroblockPlan {
  BIntervalMode mode = BIntervalMode::kBidirectional;
  BIntervalVector forward = {0, 0};
  BIntervalVector backward = {0, 0};
};

/// Outcome of a submit()/takePicture()/finish() call.
enum class BIntervalStatus {
  kOk,              ///< submit: input accepted and held; take: a picture was copied out
  kNoOutput,        ///< take: no picture is currently ready (nothing written)
  kBufferTooSmall,  ///< take: dstCapacity too small; *bytesWritten set to 0, nothing consumed
  kRejectedBusy,    ///< submit: undelivered output is pending; the input was NOT accepted
  kRejectedClosed,  ///< submit: finish() already called; the input was NOT accepted
  kRejectedInvalid, ///< submit: size/QP/plan invalid; the input was NOT accepted
  kAllocationError, ///< submit: workspace allocation failed; the input was NOT accepted
};

/// Metadata for one picture returned by takePicture().
struct BIntervalPictureInfo {
  int displayNumber = 0;      ///< display-order index (0,1,2,...; not output order)
  int codingType = 0;         ///< 1 = I, 3 = B
  uint16_t temporalReference = 0;  ///< displayNumber % 1024, as written to the bitstream
};

/**
 * Inter-frame MPEG-1 encoder engine: fixed I,B,B GOP structure, B-pictures
 * bidirectionally predicted from the two reconstructed surrounding anchors.
 * See this file's top comment for ordering, memory, and tail-promotion
 * rules. `Allocator` (default StdAllocator<uint8_t>) backs the fixed pixel
 * pool, compressed-output stores, and plan workspace; it should follow the
 * "return nullptr, don't throw" contract StdAllocator/PSRAMAllocatorESP32
 * do so an out-of-memory condition surfaces as kAllocationError instead of
 * crashing.
 */
template <typename Allocator = StdAllocator<uint8_t>>
class BIntervalEncoder {
 public:
  // --- configuration -------------------------------------------------------

  /**
   * Sets the sequence dimensions (multiples of 16, 16..MPG_MAX_WIDTH x
   * 16..MPG_MAX_HEIGHT) and frame rate. Must be called before the first
   * submit(); calling it again with different dimensions after a successful
   * submit() is rejected (dimensions and frame rate are fixed for a
   * sequence). Returns false on an invalid size or a mid-sequence change.
   */
  bool configure(int width, int height, int fps = 25) {
    if (width < 16 || height < 16) return false;
    if ((width % 16) != 0 || (height % 16) != 0) return false;
    if (width > MPG_MAX_WIDTH || height > MPG_MAX_HEIGHT) return false;
    if (submittedCount_ > 0 && (width != width_ || height != height_)) return false;
    width_ = width;
    height_ = height;
    mbWidth_ = width / 16;
    mbHeight_ = height / 16;
    mbCount_ = mbWidth_ * mbHeight_;
    configured_ = true;
    setFrameRate(fps);
    return true;
  }
  int width() const { return width_; }
  int height() const { return height_; }
  bool started() const { return submittedCount_ > 0; }
  int macroblockColumns() const { return mbWidth_; }
  int macroblockRows() const { return mbHeight_; }
  int macroblockCount() const { return mbCount_; }
  /// Upper bound on the bytes one encoded picture can occupy (the internal
  /// compressed-output store is sized to this).
  size_t maxPictureBytes() const {
    // Worst case per macroblock is all six blocks escape-coded at QP 1 (~1.4KB
    // plus header/motion bits); 1600 leaves headroom. This bounds each
    // compressed-output store so the whole stream is never accumulated.
    return (size_t)mbCount_ * 1600u + 8192u;
  }
  void setFrameRate(int fps) {
    switch (fps) {
      case 24: frameRateCode_ = 2; break;
      case 25: frameRateCode_ = 3; break;
      case 30: frameRateCode_ = 5; break;
      case 50: frameRateCode_ = 6; break;
      case 60: frameRateCode_ = 8; break;
      default: frameRateCode_ = 3; break;
    }
  }

  // --- input ---------------------------------------------------------------

  /**
   * Submits one picture in display order. On kOk this encoder has taken its
   * own copy of the pixels and the QP in effect for this picture - the
   * caller may immediately overwrite (or free) the source planes. A
   * successful submit is assigned the next display number (0,1,2,...) and
   * produces no output immediately; call takePicture() to drain whatever
   * becomes ready as later pictures arrive.
   *
   * `plan`/`planCount`: optional per-macroblock B plan (see
   * BIntervalMacroblockPlan). Pass `plan == nullptr` (planCount ignored) for
   * the default all-zero bidirectional plan. If supplied, planCount must
   * equal macroblockCount() and every mode/vector must be in range, else the
   * whole submission is rejected as kRejectedInvalid and nothing is
   * retained. Plans are ignored for anchor (I) pictures.
   *
   * Returns kRejectedBusy (input NOT accepted) while previously produced
   * output has not been drained via takePicture(), kRejectedClosed after
   * finish(), kRejectedInvalid for an invalid size/QP/plan, and
   * kAllocationError if the fixed workspace could not be allocated. On
   * every non-kOk result this encoder's state (including the display
   * counter) is left exactly as it was - no input is half-accepted.
   */
  BIntervalStatus submit(const uint8_t* srcY, int srcStrideY, const uint8_t* srcU,
                         const uint8_t* srcV, int srcStrideC, int qp,
                         const BIntervalMacroblockPlan* plan = nullptr,
                         size_t planCount = 0) {
    if (closed_) return BIntervalStatus::kRejectedClosed;
    if (!configured_) return BIntervalStatus::kRejectedInvalid;
    if (outCount_ != 0) return BIntervalStatus::kRejectedBusy;
    if (qp < 1 || qp > 31) return BIntervalStatus::kRejectedInvalid;
    if (plan != nullptr) {
      if (planCount != (size_t)mbCount_) return BIntervalStatus::kRejectedInvalid;
      for (size_t i = 0; i < planCount; i++) {
        if (!planValid(plan[i])) return BIntervalStatus::kRejectedInvalid;
      }
    }
    if (!ensurePool()) return BIntervalStatus::kAllocationError;

    int display = submittedCount_;
    bool isAnchor = (display % 3) == 0;

    if (display == 0) {
      int slot = allocSlot();
      if (slot < 0) return BIntervalStatus::kAllocationError;
      copyInto(slot, srcY, srcStrideY, srcU, srcV, srcStrideC);
      prevAnchorSlot_ = slot;
      prevAnchorDisplay_ = 0;
      prevAnchorQp_ = qp;
      prevAnchorEmitted_ = false;
    } else if (isAnchor) {
      int newSlot = allocSlot();
      if (newSlot < 0) return BIntervalStatus::kAllocationError;
      copyInto(newSlot, srcY, srcStrideY, srcU, srcV, srcStrideC);
      if (!flushOnAnchor(newSlot, display, qp)) {
        freeSlot(newSlot);
        return BIntervalStatus::kAllocationError;
      }
    } else {
      if (heldCount_ >= 2) return BIntervalStatus::kRejectedBusy;
      int slot = allocSlot();
      if (slot < 0) return BIntervalStatus::kAllocationError;
      copyInto(slot, srcY, srcStrideY, srcU, srcV, srcStrideC);
      Held& h = held_[heldCount_];
      h.slot = slot;
      h.display = display;
      h.qp = qp;
      h.hasPlan = (plan != nullptr);
      if (plan != nullptr) {
        for (int i = 0; i < mbCount_; i++) heldPlans_[heldCount_][i] = plan[i];
      }
      heldCount_++;
    }
    submittedCount_ = display + 1;
    return BIntervalStatus::kOk;
  }

  // --- output --------------------------------------------------------------

  /// True if takePicture() has a picture ready right now.
  bool hasPendingOutput() const { return outCount_ != 0; }
  /// Number of pictures currently waiting to be taken.
  int pendingPictures() const { return outCount_; }

  /**
   * Copies out the next ready picture (in coding order). If nothing is
   * ready, returns kNoOutput with *bytesWritten = 0. If dstCapacity is too
   * small, returns kBufferTooSmall with *bytesWritten = 0 and *consumes
   * nothing* - calling again with a large enough buffer returns exactly the
   * same bytes and metadata. On kOk, `dst` holds a complete picture's
   * elementary-stream bytes (picture_header + slices; the very first
   * picture of the sequence additionally carries sequence_header +
   * group_of_pictures_header), *bytesWritten is the byte count, and (if
   * non-null) *info describes its display number, coding type, and
   * temporal_reference. `dst` must not overlap any submitted source. Each
   * successful call delivers exactly one whole picture.
   */
  BIntervalStatus takePicture(uint8_t* dst, size_t dstCapacity, size_t* bytesWritten,
                              BIntervalPictureInfo* info = nullptr) {
    if (bytesWritten) *bytesWritten = 0;
    if (outCount_ == 0) return BIntervalStatus::kNoOutput;
    Out& o = out_[head_];
    if (dstCapacity < o.len) return BIntervalStatus::kBufferTooSmall;
    if (o.len != 0) memcpy(dst, outStore_[head_].ptr(), o.len);
    if (bytesWritten) *bytesWritten = o.len;
    if (info) {
      info->displayNumber = o.display;
      info->codingType = o.codingType;
      info->temporalReference = o.temporalReference;
    }
    head_ = (head_ + 1) % kOutSlots;
    outCount_--;
    return BIntervalStatus::kOk;
  }

  // --- end of sequence -----------------------------------------------------

  /**
   * Ends the current sequence: promotes the last still-held input to an I
   * anchor and queues the remaining held picture (if any) as a B between
   * the previous anchor and it. Idempotent - calling it again, or calling it
   * after everything has been drained, emits nothing further. Any output it
   * queues is retrieved with takePicture() exactly like normal output.
   */
  BIntervalStatus finish() {
    if (closed_) return BIntervalStatus::kOk;
    closed_ = true;
    if (!configured_ || submittedCount_ == 0) return BIntervalStatus::kOk;

    if (heldCount_ == 0) {
      if (!prevAnchorEmitted_ && prevAnchorSlot_ >= 0) {
        if (!pushIPicture(prevAnchorSlot_, prevAnchorQp_, prevAnchorDisplay_, !headersWritten_)) {
          return BIntervalStatus::kAllocationError;
        }
        prevAnchorEmitted_ = true;
      }
    } else if (heldCount_ == 1) {
      if (!prevAnchorEmitted_ && prevAnchorSlot_ >= 0) {
        if (!pushIPicture(prevAnchorSlot_, prevAnchorQp_, prevAnchorDisplay_, !headersWritten_)) {
          return BIntervalStatus::kAllocationError;
        }
        prevAnchorEmitted_ = true;
      }
      Held& a = held_[0];
      if (!pushIPicture(a.slot, a.qp, a.display, !headersWritten_)) {
        return BIntervalStatus::kAllocationError;
      }
      freeSlot(a.slot);
    } else {  // heldCount_ == 2
      if (!prevAnchorEmitted_ && prevAnchorSlot_ >= 0) {
        if (!pushIPicture(prevAnchorSlot_, prevAnchorQp_, prevAnchorDisplay_, !headersWritten_)) {
          return BIntervalStatus::kAllocationError;
        }
        prevAnchorEmitted_ = true;
      }
      Held& a = held_[0];
      Held& b = held_[1];
      // Promote the last held picture to an I anchor, then code the earlier
      // one as a B between the previous anchor and the promoted one.
      if (!pushIPicture(b.slot, b.qp, b.display, !headersWritten_)) {
        return BIntervalStatus::kAllocationError;
      }
      if (!pushBPicture(a.slot, a.qp, a.display, prevAnchorSlot_, b.slot, a.hasPlan,
                        heldPlans_[0])) {
        return BIntervalStatus::kAllocationError;
      }
      freeSlot(a.slot);
      freeSlot(b.slot);
    }
    if (prevAnchorSlot_ >= 0) freeSlot(prevAnchorSlot_);
    prevAnchorSlot_ = -1;
    heldCount_ = 0;
    return BIntervalStatus::kOk;
  }

  /**
   * Discards any un-taken output and any held inputs, and restarts display
   * numbering at 0 - the next submit() behaves exactly like the first one
   * on a fresh instance. Workspace allocations are kept for reuse. A
   * subsequent finish()/takePicture() with nothing queued produces nothing.
   */
  void reset() {
    for (int i = 0; i < kFrameSlots; i++) slotUsed_[i] = false;
    heldCount_ = 0;
    prevAnchorSlot_ = -1;
    prevAnchorEmitted_ = false;
    prevAnchorQp_ = 0;
    prevAnchorDisplay_ = 0;
    submittedCount_ = 0;
    outCount_ = 0;
    head_ = 0;
    closed_ = false;
    headersWritten_ = false;
  }

 private:
  static const int kFrameSlots = 6;  // enough for two anchors + three held inputs, with headroom
  static const int kOutSlots = 4;    // largest burst: I_prev, I_cur, B, B

  /// One owned YUV 4:2:0 picture in the fixed pixel pool (exact display size).
  struct PlaneFrame {
    Buffer<Allocator> dataY, dataU, dataV;
    int width = 0, height = 0;

    bool allocated() const { return !dataY.empty(); }
    bool allocate(int w, int h) {
      if (allocated()) return true;
      bool ok = dataY.allocate((size_t)w * h) &&
                dataU.allocate((size_t)(w / 2) * (h / 2)) &&
                dataV.allocate((size_t)(w / 2) * (h / 2));
      if (!ok) {
        release();
        return false;
      }
      width = w;
      height = h;
      return true;
    }
    void release() {
      dataY.release();
      dataU.release();
      dataV.release();
      width = height = 0;
    }
    uint8_t* y() { return dataY.data(); }
    uint8_t* u() { return dataU.data(); }
    uint8_t* v() { return dataV.data(); }
    const uint8_t* y() const { return dataY.data(); }
    const uint8_t* u() const { return dataU.data(); }
    const uint8_t* v() const { return dataV.data(); }
  };

  /// Reusable fixed-capacity compressed-output buffer.
  struct ByteStore {
    Buffer<Allocator> data;
    size_t cap = 0;
    bool ensure(size_t n) {
      if (cap >= n && !data.empty()) return true;
      data.release();
      cap = 0;
      if (!data.allocate(n)) return false;
      cap = n;
      return true;
    }
    uint8_t* ptr() { return data.data(); }
  };

  struct Out {
    int display = 0;
    int codingType = 0;
    uint16_t temporalReference = 0;
    size_t len = 0;
  };

  struct Held {
    int slot = -1;
    int display = 0;
    int qp = 0;
    bool hasPlan = false;
  };

  // --- pool / plan helpers -------------------------------------------------

  bool ensurePool() {
    if (poolReady_) return true;
    // If an earlier allocation attempt (for a different size, from a
    // configure() that has since been superseded) left frames sized wrong,
    // start those over rather than reuse mismatched buffers.
    if (pool_[0].allocated() && (pool_[0].width != width_ || pool_[0].height != height_)) {
      for (int i = 0; i < kFrameSlots; i++) pool_[i].release();
    }
    size_t picBytes = maxPictureBytes();
    for (int i = 0; i < kFrameSlots; i++) {
      if (!pool_[i].allocate(width_, height_)) return false;
    }
    for (int i = 0; i < kOutSlots; i++) {
      if (!outStore_[i].ensure(picBytes)) return false;
    }
    poolReady_ = true;
    return true;
  }

  int allocSlot() {
    for (int i = 0; i < kFrameSlots; i++) {
      if (!slotUsed_[i]) {
        slotUsed_[i] = true;
        return i;
      }
    }
    return -1;
  }
  void freeSlot(int i) {
    if (i >= 0 && i < kFrameSlots) slotUsed_[i] = false;
  }

  void copyInto(int slot, const uint8_t* srcY, int srcStrideY, const uint8_t* srcU,
                const uint8_t* srcV, int srcStrideC) {
    PlaneFrame& f = pool_[slot];
    for (int r = 0; r < height_; r++) {
      memcpy(f.y() + (size_t)r * width_, srcY + (size_t)r * srcStrideY, width_);
    }
    int cw = width_ / 2, ch = height_ / 2;
    for (int r = 0; r < ch; r++) {
      memcpy(f.u() + (size_t)r * cw, srcU + (size_t)r * srcStrideC, cw);
      memcpy(f.v() + (size_t)r * cw, srcV + (size_t)r * srcStrideC, cw);
    }
  }

  static bool planValid(const BIntervalMacroblockPlan& p) {
    if (p.mode != BIntervalMode::kBidirectional && p.mode != BIntervalMode::kForward &&
        p.mode != BIntervalMode::kBackward && p.mode != BIntervalMode::kIntra) {
      return false;
    }
    if (p.forward.x < -16 || p.forward.x > 15 || p.forward.y < -16 || p.forward.y > 15) {
      return false;
    }
    if (p.backward.x < -16 || p.backward.x > 15 || p.backward.y < -16 || p.backward.y > 15) {
      return false;
    }
    return true;
  }

  // --- output queue --------------------------------------------------------

  int reserveOut() {
    if (outCount_ >= kOutSlots) return -1;
    return (head_ + outCount_) % kOutSlots;
  }
  void commitOut(int idx, int display, int codingType, size_t len) {
    Out& o = out_[idx];
    o.display = display;
    o.codingType = codingType;
    o.temporalReference = (uint16_t)(display & 0x3FF);
    o.len = len;
    outCount_++;
  }

  // --- quantization helpers ------------------------------------------------

  static int32_t dequantInterMagnitude(int32_t mag, int qscale, int32_t matrixVal) {
    int32_t dq = ((mag * 2 + 1) * qscale * matrixVal) >> 4;  // same shift as decodeInterBlock()
    return (dq - 1) | 1;
  }

  /// Forward-quantizes one non-intra coefficient by simulating the decoder's
  /// dequantization (mirror of quantizeAc()'s approach, but for the inter
  /// formula `((2*level+1)*qscale*matrix)>>4` oddified).
  static int32_t quantizeInterAc(int32_t coef, int qscale, int32_t matrixVal) {
    if (qscale <= 0) qscale = 1;
    if (matrixVal <= 0) matrixVal = 1;
    float t = (float)std::abs(coef) * 16.0f / ((float)qscale * (float)matrixVal);
    int32_t est = (int32_t)std::lround((t - 1.0f) * 0.5f);
    if (est < 0) est = 0;
    if (est > kMaxAcEscapeMagnitude) est = kMaxAcEscapeMagnitude;

    int32_t bestL = 0;
    int32_t bestErr = std::abs(coef);  // level 0 reconstructs to zero
    for (int32_t l = est - 3; l <= est + 3; l++) {
      if (l <= 0 || l > kMaxAcEscapeMagnitude) continue;
      int32_t dq = dequantInterMagnitude(l, qscale, matrixVal);
      int32_t err = std::abs(std::abs(coef) - dq);
      if (err < bestErr || (err == bestErr && l < bestL)) {
        bestErr = err;
        bestL = l;
      }
    }
    return coef < 0 ? -bestL : bestL;
  }

  void quantizeIntraBlock(const int32_t pixels[64], int qscale, const uint16_t* matrix,
                          int32_t levels[64]) {
    int32_t coef[64];
    fdct8x8(pixels, coef);
    levels[0] = quantizeDc(coef[0], (int32_t)matrix[0]);
    for (int zz = 1; zz < 64; zz++) {
      int j = kZigzag[zz];
      levels[j] = quantizeAc(coef[j], qscale, (int32_t)matrix[j]);
    }
  }

  void quantizeInterBlock(const int32_t diff[64], int qscale, const uint16_t* matrix,
                          int32_t levels[64], bool* any) {
    int32_t coef[64];
    fdct8x8(diff, coef);
    bool coded = false;
    for (int j = 0; j < 64; j++) {
      levels[j] = quantizeInterAc(coef[j], qscale, (int32_t)matrix[j]);
      if (levels[j] != 0) coded = true;
    }
    *any = coded;
  }

  /// Reconstructs one intra block exactly as decodeIntraBlock() + idct8x8()
  /// would, writing clipped pixels (the anchor reconstruction path).
  void reconstructIntraBlock(const int32_t levels[64], int qscale, const uint16_t* matrix,
                             int32_t outPixels[64]) {
    int32_t coef[64];
    coef[0] = levels[0] * (int32_t)matrix[0];
    for (int zz = 1; zz < 64; zz++) {
      int j = kZigzag[zz];
      int32_t lvl = levels[j];
      if (lvl == 0) {
        coef[j] = 0;
        continue;
      }
      int32_t mag = lvl < 0 ? -lvl : lvl;
      int32_t dq = dequantAcMagnitude(mag, qscale, (int32_t)matrix[j]);
      coef[j] = lvl < 0 ? -dq : dq;
    }
    idct8x8(coef, outPixels);
  }

  // --- block writers -------------------------------------------------------

  /// Writes one intra block's DC differential + AC run/level + EOB from
  /// already-quantized levels.
  void writeIntraLevels(BitWriter& bw, int blockIndex, int32_t lastDc[3],
                        const int32_t levels[64]) {
    int component = blockIndex < 4 ? 0 : blockIndex - 3;
    const uint16_t* dcCode = component == 0 ? kDcLumCode : kDcChromaCode;
    const uint8_t* dcBits = component == 0 ? kDcLumBits : kDcChromaBits;

    int32_t dcLevel = levels[0];
    int32_t diff = dcLevel - lastDc[component];
    lastDc[component] = dcLevel;
    int size = dcDiffSize(diff);
    bw.writeVlc(dcCode[size], dcBits[size]);
    writeDcDifferential(bw, diff, size);

    int lastCoded = 0;  // DC occupies zigzag position 0
    for (int zz = 1; zz < 64; zz++) {
      int j = kZigzag[zz];
      int32_t level = levels[j];
      if (level == 0) continue;
      writeAcCoefficient(bw, zz - lastCoded - 1, level);
      lastCoded = zz;
    }
    bw.writeVlc(kAcCode[kAcEobIndex], kAcBits[kAcEobIndex]);
  }

  /// Writes one non-intra block's run/level + EOB from quantized levels,
  /// including the special leading '1'+sign first-coefficient shortcut that
  /// decodeInterBlock() peeks for (run=0, |level|=1 at the very first coded
  /// position). The shortcut must be used there, not just preferred: the
  /// normal table code for (0,1) itself begins with a '1' bit, so writing it
  /// normally would be misread as the shortcut.
  void writeInterLevels(BitWriter& bw, const int32_t levels[64]) {
    int lastCoded = -1;
    bool first = true;
    for (int zz = 0; zz < 64; zz++) {
      int j = kZigzag[zz];
      int32_t level = levels[j];
      if (level == 0) continue;
      if (first && zz == 0 && (level == 1 || level == -1)) {
        bw.flag(true);
        bw.flag(level < 0);
        lastCoded = 0;
        first = false;
        continue;
      }
      writeAcCoefficient(bw, zz - lastCoded - 1, level);
      lastCoded = zz;
      first = false;
    }
    bw.writeVlc(kAcCode[kAcEobIndex], kAcBits[kAcEobIndex]);
  }

  // --- raw-plane sampling (mirrors decoder/mpg_motion.h exactly) -----------

  static int samplePlane(const uint8_t* plane, int stride, int pw, int ph, int x, int y, int mvX,
                         int mvY) {
    int baseX = x + (mvX >> 1);
    int baseY = y + (mvY >> 1);
    int fracX = mvX & 1;
    int fracY = mvY & 1;
    return predictedSample(plane, stride, pw, ph, baseX, baseY, fracX, fracY);
  }

  /// Fills one 16x16 luma (or 8x8 chroma) prediction block into `out`
  /// (row-major, stride 16 for luma / 8 for chroma) for the given mode.
  static void predictPlaneBlock(const uint8_t* pastPlane, const uint8_t* futurePlane, int stride,
                                int pw, int ph, int dstX, int dstY, int blockW, int blockH,
                                bool useFwd, bool useBwd, int fwdX, int fwdY, int bwdX, int bwdY,
                                int outStride, int32_t* out) {
    for (int y = 0; y < blockH; y++) {
      for (int x = 0; x < blockW; x++) {
        int sx = dstX + x, sy = dstY + y;
        int val;
        if (useFwd && useBwd) {
          int f = samplePlane(pastPlane, stride, pw, ph, sx, sy, fwdX, fwdY);
          int b = samplePlane(futurePlane, stride, pw, ph, sx, sy, bwdX, bwdY);
          val = (f + b + 1) >> 1;  // two-step: put forward, then avg backward on top
        } else if (useFwd) {
          val = samplePlane(pastPlane, stride, pw, ph, sx, sy, fwdX, fwdY);
        } else {  // useBwd
          val = samplePlane(futurePlane, stride, pw, ph, sx, sy, bwdX, bwdY);
        }
        out[y * outStride + x] = val;
      }
    }
  }

  // --- macroblock quantization --------------------------------------------

  struct MbWork {
    int32_t predY[256];
    int32_t predU[64];
    int32_t predV[64];
    int32_t levels[6][64];
    bool coded[6];
    bool any = false;
    int cbp = 0;
  };

  /// Gathers an 8x8 block from a plane into raster-order int32 samples.
  static void gatherBlock(const uint8_t* plane, int stride, int baseX, int baseY,
                          int32_t out[64]) {
    for (int y = 0; y < 8; y++) {
      const uint8_t* row = plane + (size_t)(baseY + y) * stride + baseX;
      for (int x = 0; x < 8; x++) out[y * 8 + x] = row[x];
    }
  }

  /// Fills `work` with the quantized residual (or intra levels) for one B
  /// macroblock at (mbX, mbY), given the plan-derived mode/vectors.
  void computeBMbWork(const PlaneFrame& src, const PlaneFrame& past, const PlaneFrame& future,
                      int mbX, int mbY, const BIntervalMacroblockPlan& plan, int qscale,
                      MbWork* work) {
    bool intra = (plan.mode == BIntervalMode::kIntra);
    bool useFwd = !intra && (plan.mode == BIntervalMode::kBidirectional ||
                             plan.mode == BIntervalMode::kForward);
    bool useBwd = !intra && (plan.mode == BIntervalMode::kBidirectional ||
                             plan.mode == BIntervalMode::kBackward);
    int fwdX = plan.forward.x, fwdY = plan.forward.y;
    int bwdX = plan.backward.x, bwdY = plan.backward.y;

    if (!intra) {
      predictPlaneBlock(past.y(), future.y(), width_, width_, height_, mbX * 16, mbY * 16, 16, 16,
                        useFwd, useBwd, fwdX, fwdY, bwdX, bwdY, 16, work->predY);
      int cmvFwdX = fwdX / 2, cmvFwdY = fwdY / 2;   // C truncation, as decoder does
      int cmvBwdX = bwdX / 2, cmvBwdY = bwdY / 2;
      predictPlaneBlock(past.u(), future.u(), width_ / 2, width_ / 2, height_ / 2, mbX * 8,
                        mbY * 8, 8, 8, useFwd, useBwd, cmvFwdX, cmvFwdY, cmvBwdX, cmvBwdY, 8,
                        work->predU);
      predictPlaneBlock(past.v(), future.v(), width_ / 2, width_ / 2, height_ / 2, mbX * 8,
                        mbY * 8, 8, 8, useFwd, useBwd, cmvFwdX, cmvFwdY, cmvBwdX, cmvBwdY, 8,
                        work->predV);
    }

    work->any = false;
    work->cbp = 0;
    for (int b = 0; b < 6; b++) {
      int32_t samples[64];
      if (b < 4) {
        int baseX = mbX * 16 + kEncBlockOffX[b];
        int baseY = mbY * 16 + kEncBlockOffY[b];
        gatherBlock(src.y(), width_, baseX, baseY, samples);
        if (!intra) {
          // The 16x16 luma prediction is in predY; this block occupies the
          // (offX, offY) 8x8 quadrant of it, not always the top-left one.
          int offX = kEncBlockOffX[b], offY = kEncBlockOffY[b];
          for (int y = 0; y < 8; y++) {
            for (int x = 0; x < 8; x++) {
              samples[y * 8 + x] -= work->predY[(offY + y) * 16 + (offX + x)];
            }
          }
        }
      } else {
        const uint8_t* plane = (b == 4) ? src.u() : src.v();
        int baseX = mbX * 8, baseY = mbY * 8;
        gatherBlock(plane, width_ / 2, baseX, baseY, samples);
        if (!intra) {
          const int32_t* pred = (b == 4) ? work->predU : work->predV;
          for (int i = 0; i < 64; i++) samples[i] -= pred[i];
        }
      }
      if (intra) {
        quantizeIntraBlock(samples, qscale, kDefaultIntraMatrix, work->levels[b]);
        work->coded[b] = true;
        work->any = true;
      } else {
        bool coded = false;
        quantizeInterBlock(samples, qscale, kDefaultNonIntraMatrix, work->levels[b], &coded);
        work->coded[b] = coded;
        if (coded) {
          work->any = true;
          work->cbp |= (1 << (5 - b));
        }
      }
    }
  }

  // --- I picture -----------------------------------------------------------

  /// Encodes one I picture from `slot`'s (source) planes, reconstructing the
  /// quantized result back into the same planes so it can serve as a
  /// reference, and queues the compressed bytes. `includeHeaders` writes the
  /// sequence and GOP headers too (first picture of the sequence only).
  bool pushIPicture(int slot, int qp, int display, bool includeHeaders) {
    int idx = reserveOut();
    if (idx < 0) return false;
    ByteStore& store = outStore_[idx];
    if (!store.ensure(maxPictureBytes())) return false;
    BitWriter bw(store.ptr(), store.cap);

    if (includeHeaders) {
      writeSequenceHeader(bw, width_, height_, aspectRatioCode_, frameRateCode_);
      writeGroupOfPicturesHeader(bw);
    }
    writePictureHeaderTyped(bw, (uint16_t)(display & 0x3FF), 1, false, 1, false, 1);

    PlaneFrame& f = pool_[slot];
    for (int mbY = 0; mbY < mbHeight_; mbY++) {
      bw.startCode((uint8_t)(1 + mbY));
      bw.u((uint32_t)qp, 5);
      bw.flag(false);
      int32_t lastDc[3] = {128, 128, 128};
      for (int mbX = 0; mbX < mbWidth_; mbX++) {
        bw.writeVlc(kMbAddrIncCode[0], kMbAddrIncBits[0]);
        bw.flag(true);  // intra, no quant change
        encodeIntraMacroblockRecon(bw, f, mbX, mbY, lastDc, kDefaultIntraMatrix, qp);
      }
    }
    bw.byteAlign();
    if (bw.error()) return false;
    commitOut(idx, display, 1, bw.bytesWritten());
    headersWritten_ = true;
    return true;
  }

  /// Encodes and reconstructs all six intra blocks of one macroblock in place.
  void encodeIntraMacroblockRecon(BitWriter& bw, PlaneFrame& f, int mbX, int mbY,
                                  int32_t lastDc[3], const uint16_t* matrix, int qscale) {
    int32_t samples[64];
    int32_t levels[64];
    int32_t recon[64];
    for (int b = 0; b < 6; b++) {
      uint8_t* plane;
      int stride, baseX, baseY;
      if (b < 4) {
        plane = f.y();
        stride = width_;
        baseX = mbX * 16 + kEncBlockOffX[b];
        baseY = mbY * 16 + kEncBlockOffY[b];
      } else {
        plane = (b == 4) ? f.u() : f.v();
        stride = width_ / 2;
        baseX = mbX * 8;
        baseY = mbY * 8;
      }
      gatherBlock(plane, stride, baseX, baseY, samples);
      quantizeIntraBlock(samples, qscale, matrix, levels);
      writeIntraLevels(bw, b, lastDc, levels);
      reconstructIntraBlock(levels, qscale, matrix, recon);
      for (int y = 0; y < 8; y++) {
        uint8_t* row = plane + (size_t)(baseY + y) * stride + baseX;
        for (int x = 0; x < 8; x++) row[x] = clip255(recon[y * 8 + x]);
      }
    }
  }

  // --- B picture -----------------------------------------------------------

  static void writeMotionComponent(BitWriter& bw, int target, int32_t* predictor) {
    // f_code == 1: shift 0, so a component is delta + predictor, sign-extended
    // to 5 bits. Pick the representative of (target - predictor) mod 32 in
    // [-16, 15] and emit it as motion_code magnitude + sign (clause 7.6.3.1).
    int32_t delta = signExtend(target - *predictor, 5);
    int32_t mag = delta < 0 ? -delta : delta;
    if (mag == 0) {
      bw.writeVlc(kMotionCode[0], kMotionCodeBits[0]);  // "same as predictor"
    } else {
      bw.writeVlc(kMotionCode[mag], kMotionCodeBits[mag]);
      bw.flag(delta < 0);
    }
    *predictor = target;
  }

  static void writeMbTypeB(BitWriter& bw, bool intra, bool hasFwd, bool hasBwd, bool hasCbp) {
    int row;
    if (intra) {
      row = 0;  // intra, no quant change (qscale is fixed for the whole picture)
    } else if (hasFwd && hasBwd) {
      row = hasCbp ? 6 : 5;
    } else if (hasFwd) {
      row = hasCbp ? 4 : 3;
    } else {
      row = hasCbp ? 2 : 1;
    }
    bw.writeVlc(kMbTypeBCode[row], kMbTypeBBits[row]);
  }

  /// Encodes one B picture reading source from `slot`, predicting from
  /// `pastSlot` (forward) and `futureSlot` (backward) reconstructed anchors,
  /// and queues the compressed bytes.
  bool pushBPicture(int slot, int qp, int display, int pastSlot, int futureSlot, bool hasPlan,
                    const BIntervalMacroblockPlan* plan) {
    int idx = reserveOut();
    if (idx < 0) return false;
    ByteStore& store = outStore_[idx];
    if (!store.ensure(maxPictureBytes())) return false;
    BitWriter bw(store.ptr(), store.cap);

    writePictureHeaderTyped(bw, (uint16_t)(display & 0x3FF), 3, false, 1, false, 1);

    const PlaneFrame& src = pool_[slot];
    const PlaneFrame& past = pool_[pastSlot];
    const PlaneFrame& future = pool_[futureSlot];

    BIntervalMacroblockPlan defaultPlan;  // mode bidir, zero vectors
    MbWork work;

    for (int mbY = 0; mbY < mbHeight_; mbY++) {
      bw.startCode((uint8_t)(1 + mbY));
      bw.u((uint32_t)qp, 5);
      bw.flag(false);

      int32_t lastDc[3] = {128, 128, 128};
      int32_t predF[2] = {0, 0};  // differential motion vector predictors, reset per slice
      int32_t predB[2] = {0, 0};
      bool curHasF = false, curHasB = false;  // skip-inheritance state (picture-persistent in spec)
      int32_t curF[2] = {0, 0}, curB[2] = {0, 0};
      bool prevIntra = true;  // nothing to inherit at the very start of a row

      int skipRun = 0;
      for (int mbX = 0; mbX < mbWidth_; mbX++) {
        const BIntervalMacroblockPlan& p =
            (hasPlan && plan != nullptr) ? plan[mbY * mbWidth_ + mbX] : defaultPlan;
        bool intra = (p.mode == BIntervalMode::kIntra);
        bool useFwd = !intra && (p.mode == BIntervalMode::kBidirectional ||
                                 p.mode == BIntervalMode::kForward);
        bool useBwd = !intra && (p.mode == BIntervalMode::kBidirectional ||
                                 p.mode == BIntervalMode::kBackward);

        computeBMbWork(src, past, future, mbX, mbY, p, qp, &work);

        bool canSkip = false;
        if (!intra && !work.any && !prevIntra && mbX > 0 && mbX < mbWidth_ - 1) {
          // A skip inherits the previous real macroblock's mode and vectors.
          if (curHasF == useFwd && curHasB == useBwd) {
            bool ok = true;
            if (useFwd && (p.forward.x != curF[0] || p.forward.y != curF[1])) ok = false;
            if (useBwd && (p.backward.x != curB[0] || p.backward.y != curB[1])) ok = false;
            canSkip = ok;
          }
        }
        if (canSkip) {
          skipRun++;
          continue;
        }

        // Flush any pending skip run, then write this macroblock explicitly.
        bw.writeVlc(kMbAddrIncCode[skipRun], kMbAddrIncBits[skipRun]);
        skipRun = 0;

        bool hasCbp = !intra && work.any;
        writeMbTypeB(bw, intra, useFwd, useBwd, hasCbp);
        if (intra) {
          for (int b = 0; b < 6; b++) writeIntraLevels(bw, b, lastDc, work.levels[b]);
          predF[0] = predF[1] = 0;  // decoder resets MV predictors on an intra macroblock
          predB[0] = predB[1] = 0;
          prevIntra = true;
          // curHas/curF/curB are left untouched, exactly as decodeBMacroblock does.
        } else {
          if (useFwd) {
            writeMotionComponent(bw, p.forward.x, &predF[0]);
            writeMotionComponent(bw, p.forward.y, &predF[1]);
            curF[0] = p.forward.x;
            curF[1] = p.forward.y;
          }
          if (useBwd) {
            writeMotionComponent(bw, p.backward.x, &predB[0]);
            writeMotionComponent(bw, p.backward.y, &predB[1]);
            curB[0] = p.backward.x;
            curB[1] = p.backward.y;
          }
          curHasF = useFwd;
          curHasB = useBwd;
          lastDc[0] = lastDc[1] = lastDc[2] = 128;
          prevIntra = false;
          if (hasCbp) {
            bw.writeVlc(kCbpCode[work.cbp], kCbpBits[work.cbp]);
            for (int b = 0; b < 6; b++) {
              if (work.coded[b]) writeInterLevels(bw, work.levels[b]);
            }
          }
        }
      }
      bw.byteAlign();
    }
    if (bw.error()) return false;
    commitOut(idx, display, 3, bw.bytesWritten());
    headersWritten_ = true;
    return true;
  }

  /// Encodes the burst of pictures released when `newSlot` (a new I anchor at
  /// `display`) arrives: the previous anchor (if not yet emitted), this
  /// anchor, then the held B-pictures in display order.
  bool flushOnAnchor(int newSlot, int display, int qp) {
    if (!prevAnchorEmitted_ && prevAnchorSlot_ >= 0) {
      if (!pushIPicture(prevAnchorSlot_, prevAnchorQp_, prevAnchorDisplay_, !headersWritten_)) {
        return false;
      }
      prevAnchorEmitted_ = true;
    }
    if (!pushIPicture(newSlot, qp, display, !headersWritten_)) return false;
    for (int i = 0; i < heldCount_; i++) {
      Held& h = held_[i];
      if (!pushBPicture(h.slot, h.qp, h.display, prevAnchorSlot_, newSlot, h.hasPlan,
                        heldPlans_[i])) {
        return false;
      }
    }
    for (int i = 0; i < heldCount_; i++) freeSlot(held_[i].slot);
    if (prevAnchorSlot_ >= 0) freeSlot(prevAnchorSlot_);
    prevAnchorSlot_ = newSlot;
    prevAnchorDisplay_ = display;
    prevAnchorQp_ = qp;
    prevAnchorEmitted_ = true;
    heldCount_ = 0;
    return true;
  }

  // --- state ---------------------------------------------------------------

  bool configured_ = false;
  int width_ = 0, height_ = 0;
  int mbWidth_ = 0, mbHeight_ = 0, mbCount_ = 0;
  uint8_t aspectRatioCode_ = 1;
  uint8_t frameRateCode_ = 3;

  PlaneFrame pool_[kFrameSlots];
  bool slotUsed_[kFrameSlots] = {false};
  bool poolReady_ = false;

  ByteStore outStore_[kOutSlots];
  Out out_[kOutSlots];
  int head_ = 0;
  int outCount_ = 0;

  Held held_[2];
  BIntervalMacroblockPlan heldPlans_[2][MPG_MAX_MBS];
  int heldCount_ = 0;

  int prevAnchorSlot_ = -1;
  int prevAnchorDisplay_ = 0;
  int prevAnchorQp_ = 0;
  bool prevAnchorEmitted_ = false;

  int submittedCount_ = 0;
  bool closed_ = false;
  bool headersWritten_ = false;
};

}  // namespace tinympg
