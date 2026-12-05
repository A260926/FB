/*
 * Copyright 2021 Google Inc. All rights reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef FLATBUFFERS_VERIFIER_H_
#define FLATBUFFERS_VERIFIER_H_

#include <unordered_map>
#include <unordered_set>

#include "flatbuffers/base.h"
#include "flatbuffers/vector.h"

namespace flatbuffers {

// Kinds of verification failures reported when table verification proofs are
// reused. See VerifierTemplate::GetVerificationReport().
enum class VerificationError : uint8_t {
  // The whole root buffer verified successfully.
  none,
  // A table was reached through a path deeper than Options::max_depth.
  depth_limit,
  // More distinct tables were expanded than Options::max_tables allows.
  table_limit,
  // Any structural or bounds check failed.
  invalid_buffer,
};

// Result of a single root verification. Only populated when the verifier was
// constructed with Options::reuse_tables enabled.
//
// Compatibility notes:
//  * Options::reuse_tables defaults to false, so existing verifier callers,
//    default budgets and the wire format are unchanged.
//  * Generated headers produced before proof support keep working: their
//    Verify() entries drive VerifyTableStart()/EndTable() directly and never
//    produce or consume proofs, even when mixed with newer headers.
//  * Proofs live only inside one root verification transaction (including any
//    nested verifications). They are discarded when the root call returns,
//    are never shared between Verifier instances or root calls, and the input
//    buffer is never modified.
//  * A proof is keyed by the byte domain (buffer origin and length), the
//    schema table type and the table offset. Tables with identical layouts
//    but different schema types, and tables inside different nested byte
//    domains, never share a proof.
struct VerificationReport {
  VerificationError error = VerificationError::none;
  // Number of tables whose whole reachable subgraph was actually expanded.
  uoffset_t committed_tables = 0;
  // Number of times a completed table proof was reused instead of expanding.
  uoffset_t cache_hits = 0;
  // Offset of the failing byte domain's start relative to the outermost
  // buffer. Zero for the ordinary root domain.
  size_t domain_offset = 0;
  // Offset of the failing table (or checked location) inside its domain.
  size_t offset = 0;
};

// Helper class to verify the integrity of a FlatBuffer
template <bool TrackVerifierBufferSize>
class VerifierTemplate FLATBUFFERS_FINAL_CLASS {
 public:
  struct Options {
    // The maximum nesting of tables and vectors before we call it invalid.
    uoffset_t max_depth = 64;
    // The maximum number of tables we will verify before we call it invalid.
    uoffset_t max_tables = 1000000;
    // If true, verify all data is aligned.
    bool check_alignment = true;
    // If true, run verifier on nested flatbuffers
    bool check_nested_flatbuffers = true;
    // The maximum size of a buffer.
    size_t max_size = FLATBUFFERS_MAX_BUFFER_SIZE;
    // Use assertions to check for errors.
    bool assert = false;
    // If true, generated Verify() entries participate in table verification
    // proofs: a completed proof (reachable subgraph height plus checked byte
    // coverage) is stored per buffer domain, schema table type and table
    // offset, and shared references reuse it instead of re-expanding.
    bool reuse_tables = false;
  };

  explicit VerifierTemplate(const uint8_t* const buf, const size_t buf_len,
                            const Options& opts)
      : buf_(buf), size_(buf_len), opts_(opts) {
    FLATBUFFERS_ASSERT(size_ < opts.max_size);
    if (opts_.reuse_tables) OpenProofState(0);
  }

  // Deprecated API, please construct with VerifierTemplate::Options.
  VerifierTemplate(const uint8_t* const buf, const size_t buf_len,
                   const uoffset_t max_depth = 64,
                   const uoffset_t max_tables = 1000000,
                   const bool check_alignment = true)
      : VerifierTemplate(buf, buf_len, [&] {
          Options opts;
          opts.max_depth = max_depth;
          opts.max_tables = max_tables;
          opts.check_alignment = check_alignment;
          return opts;
        }()) {}

  // Central location where any verification failures register.
  bool Check(const bool ok) const {
    // clang-format off
    #ifdef FLATBUFFERS_DEBUG_VERIFICATION_FAILURE
      if (opts_.assert) { FLATBUFFERS_ASSERT(ok); }
    #endif
    // clang-format on
    if (TrackVerifierBufferSize) {
      if (!ok) {
        upper_bound_ = 0;
      }
    }
    return ok;
  }

  // Verify any range within the buffer.
  bool Verify(const size_t elem, const size_t elem_len) const {
    if (TrackVerifierBufferSize) {
      auto upper_bound = elem + elem_len;
      if (upper_bound_ < upper_bound) {
        upper_bound_ = upper_bound;
      }
    }
    const bool ok = elem_len < size_ && elem <= size_ - elem_len;
    if (!ok) {
      RecordError(VerificationError::invalid_buffer, elem);
    } else if (opts_.reuse_tables) {
      AddCoverage(elem, elem_len);
    }
    return Check(ok);
  }

  bool VerifyAlignment(const size_t elem, const size_t align) const {
    const bool ok = (elem & (align - 1)) == 0 || !opts_.check_alignment;
    if (!ok) RecordError(VerificationError::invalid_buffer, elem);
    return Check(ok);
  }

  // Verify a range indicated by sizeof(T).
  template <typename T>
  bool Verify(const size_t elem) const {
    return VerifyAlignment(elem, sizeof(T)) && Verify(elem, sizeof(T));
  }

  bool VerifyFromPointer(const uint8_t* const p, const size_t len) {
    return Verify(static_cast<size_t>(p - buf_), len);
  }

  // Verify relative to a known-good base pointer.
  bool VerifyFieldStruct(const uint8_t* const base, const voffset_t elem_off,
                         const size_t elem_len, const size_t align) const {
    const auto f = static_cast<size_t>(base - buf_) + elem_off;
    return VerifyAlignment(f, align) && Verify(f, elem_len);
  }

  template <typename T>
  bool VerifyField(const uint8_t* const base, const voffset_t elem_off,
                   const size_t align) const {
    const auto f = static_cast<size_t>(base - buf_) + elem_off;
    return VerifyAlignment(f, align) && Verify(f, sizeof(T));
  }

  // Verify a pointer (may be NULL) of a table type.
  template <typename T>
  bool VerifyTable(const T* const table) {
    return !table || table->Verify(*this);
  }

  // Verify a pointer (may be NULL) of any vector type.
  template <int&..., typename T, typename LenT>
  bool VerifyVector(const Vector<T, LenT>* const vec) const {
    return !vec || VerifyVectorOrString<LenT>(
                       reinterpret_cast<const uint8_t*>(vec), sizeof(T));
  }

  // Verify a pointer (may be NULL) of a vector to struct.
  template <int&..., typename T, typename LenT>
  bool VerifyVector(const Vector<const T*, LenT>* const vec) const {
    return VerifyVector(reinterpret_cast<const Vector<T, LenT>*>(vec));
  }

  // Verify a pointer (may be NULL) to string.
  bool VerifyString(const String* const str) const {
    size_t end;
    if (!str) return true;
    if (!VerifyVectorOrString<uoffset_t>(
            reinterpret_cast<const uint8_t*>(str), 1, &end))
      return false;
    if (!Verify(end, 1)) return false;  // Must have terminator
    if (!Check(buf_[end] == '\0')) {    // Terminating byte must be 0.
      RecordError(VerificationError::invalid_buffer, end);
      return false;
    }
    return true;
  }

  // Common code between vectors and strings.
  template <typename LenT = uoffset_t>
  bool VerifyVectorOrString(const uint8_t* const vec, const size_t elem_size,
                            size_t* const end = nullptr) const {
    const auto vec_offset = static_cast<size_t>(vec - buf_);
    // Check we can read the size field.
    if (!Verify<LenT>(vec_offset)) return false;
    // Check the whole array. If this is a string, the byte past the array must
    // be 0.
    const LenT size = ReadScalar<LenT>(vec);
    const auto max_elems = opts_.max_size / elem_size;
    if (!Check(size < max_elems)) {
      RecordError(VerificationError::invalid_buffer, vec_offset);
      return false;  // Protect against byte_size overflowing.
    }
    const auto byte_size = sizeof(LenT) + elem_size * size;
    if (end) *end = vec_offset + byte_size;
    return Verify(vec_offset, byte_size);
  }

  // Special case for string contents, after the above has been called.
  bool VerifyVectorOfStrings(const Vector<Offset<String>>* const vec) const {
    if (vec) {
      for (uoffset_t i = 0; i < vec->size(); i++) {
        if (!VerifyString(vec->Get(i))) return false;
      }
    }
    return true;
  }

  // Special case for table contents, after the above has been called.
  template <typename T>
  bool VerifyVectorOfTables(const Vector<Offset<T>>* const vec) {
    if (vec) {
      for (uoffset_t i = 0; i < vec->size(); i++) {
        if (!vec->Get(i)->Verify(*this)) return false;
      }
    }
    return true;
  }

  FLATBUFFERS_SUPPRESS_UBSAN("unsigned-integer-overflow")
  bool VerifyTableStart(const uint8_t* const table) {
    // Check the vtable offset.
    const auto tableo = static_cast<size_t>(table - buf_);
    if (!Verify<soffset_t>(tableo)) return false;
    // This offset may be signed, but doing the subtraction unsigned always
    // gives the result we want.
    const auto vtableo =
        tableo - static_cast<size_t>(ReadScalar<soffset_t>(table));
    // Check the vtable size field, then check vtable fits in its entirety.
    if (!(VerifyComplexity(tableo) && Verify<voffset_t>(vtableo) &&
          VerifyAlignment(ReadScalar<voffset_t>(buf_ + vtableo),
                          sizeof(voffset_t))))
      return false;
    const auto vsize = ReadScalar<voffset_t>(buf_ + vtableo);
    if (!Check((vsize & 1) == 0)) {
      RecordError(VerificationError::invalid_buffer, vtableo);
      return false;
    }
    // Generated headers produced before proof support drive verification
    // through this entry directly; keep a sentinel frame so EndTable() never
    // pops a proof frame belonging to a newer table.
    if (opts_.reuse_tables && state_) {
      stack_.push_back(
          Frame(ProofKey(buf_, size_, tableo, nullptr), 0, false, true));
    }
    return Verify(vtableo, vsize);
  }

  // Generated table Verify() entries call this instead of VerifyTableStart()
  // so that a completed proof can be started, reused or committed. T is the
  // schema table type; structurally identical tables of different types keep
  // distinct proofs through T::ProofTypeId().
  template <typename T>
  bool BeginTable(const void* const table_ptr) {
    const uint8_t* const table =
        reinterpret_cast<const uint8_t*>(table_ptr);
    if (!opts_.reuse_tables) {
      return VerifyTableStart(table);
    }

    const auto tableo = static_cast<size_t>(table - buf_);
    const ProofKey key(buf_, size_, tableo, T::ProofTypeId());

    // Completed proof: reuse it, but every referencing path still has to obey
    // max_depth. A hit never consumes a max_tables slot.
    const auto completed = state_->completed.find(key);
    if (completed != state_->completed.end()) {
      if (static_cast<size_t>(depth_) + 1 > opts_.max_depth) {
        RecordError(VerificationError::depth_limit, tableo);
        return false;
      }
      ++state_->cache_hits;
      ++depth_;
      stack_.push_back(Frame(key, completed->second.height, true));
      MergeCoverage(completed->second.coverage);
      return true;
    }

    // A table still being expanded on the active stack is a reference cycle;
    // builder-produced buffers can never form one.
    if (state_->in_progress.count(key) != 0) {
      RecordError(VerificationError::invalid_buffer, tableo);
      return false;
    }

    // First visit: reserve depth and a table slot, then check the vtable.
    if (static_cast<size_t>(depth_) + 1 > opts_.max_depth) {
      RecordError(VerificationError::depth_limit, tableo);
      return false;
    }
    if (table_counter() + 1 > opts_.max_tables) {
      RecordError(VerificationError::table_limit, tableo);
      return false;
    }
    if (!VerifyTableStructure(table))
      return false;

    ++depth_;
    ++table_counter();
    state_->in_progress.insert(key);
    stack_.push_back(Frame(key, 1, false));
    return true;
  }

  // Called at the end of a table to pop the depth count and, when proofs are
  // enabled, commit the table's full reachable-subgraph proof.
  bool EndTable() {
    if (!opts_.reuse_tables || stack_.empty()) {
      // Generated headers produced before proof support have no
      // BeginTable()/frame pair, so they only balance the depth count.
      depth_--;
      return true;
    }

    Frame frame = std::move(stack_.back());
    stack_.pop_back();
    --depth_;

    if (!frame.legacy && !frame.cached) {
      state_->in_progress.erase(frame.key);
      state_->completed.emplace(
          frame.key, Proof(frame.height, std::move(frame.coverage)));
      ++state_->committed_tables;
    }

    if (!stack_.empty()) {
      Frame& parent = stack_.back();
      if (frame.height + 1 > parent.height) {
        parent.height = frame.height + 1;
      }
      MergeFrameCoverage(parent, frame.coverage);
    }
    return true;
  }

  template <typename T>
  bool VerifyBufferFromStart(const char* const identifier, const size_t start) {
    const bool owns = BeginRoot();
    const bool ok = VerifyBufferImpl<T>(identifier, start);
    return FinishRoot(owns, ok);
  }

  template <typename T, int&..., typename SizeT>
  bool VerifyNestedFlatBuffer(const Vector<uint8_t, SizeT>* const buf,
                              const char* const identifier) {
    // Caller opted out of this.
    if (!opts_.check_nested_flatbuffers) return true;

    // An empty buffer is OK as it indicates not present.
    if (!buf) return true;

    // If there is a nested buffer, it must be greater than the min size.
    if (!Check(buf->size() >= FLATBUFFERS_MIN_BUFFER_SIZE)) {
      RecordError(VerificationError::invalid_buffer,
                  static_cast<size_t>(buf->data() - buf_));
      return false;
    }

    if (!opts_.reuse_tables) {
      VerifierTemplate<TrackVerifierBufferSize> nested_verifier(
          buf->data(), buf->size(), opts_);
      return nested_verifier.VerifyBuffer<T>(identifier);
    }

    // The nested domain shares this root's budget and transaction, but keeps
    // its own bounds and identity: its domain starts where the byte vector's
    // data lives inside the enclosing domain.
    const auto nested_domain_abs =
        domain_abs_ + static_cast<size_t>(buf->data() - buf_);
    VerifierTemplate<TrackVerifierBufferSize> nested_verifier(
        buf->data(), buf->size(), opts_, state_, nested_domain_abs, depth_);
    return nested_verifier.VerifyBuffer<T>(identifier);
  }

  // Verify this whole buffer, starting with root type T.
  template <typename T>
  bool VerifyBuffer() {
    return VerifyBuffer<T>(nullptr);
  }

  template <typename T>
  bool VerifyBuffer(const char* const identifier) {
    return VerifyBufferFromStart<T>(identifier, 0);
  }

  template <typename T, typename SizeT = uoffset_t>
  bool VerifySizePrefixedBuffer(const char* const identifier) {
    const bool owns = BeginRoot();
    bool ok = Verify<SizeT>(0U) &&
              // Ensure the prefixed size is within the bounds of the provided
              // length.
              Check(ReadScalar<SizeT>(buf_) + sizeof(SizeT) <= size_);
    if (!ok) {
      RecordError(VerificationError::invalid_buffer, 0);
      return FinishRoot(owns, false);
    }
    ok = VerifyBufferImpl<T>(identifier, sizeof(SizeT));
    return FinishRoot(owns, ok);
  }

  template <typename OffsetT = uoffset_t, typename SOffsetT = soffset_t>
  size_t VerifyOffset(const size_t start) const {
    if (!Verify<OffsetT>(start)) return 0;
    const auto o = ReadScalar<OffsetT>(buf_ + start);
    // May not point to itself.
    if (!Check(o != 0)) {
      RecordError(VerificationError::invalid_buffer, start);
      return 0;
    }
    // Can't wrap around larger than the max size.
    if (!Check(static_cast<SOffsetT>(o) >= 0)) {
      RecordError(VerificationError::invalid_buffer, start);
      return 0;
    }
    // Must be inside the buffer to create a pointer from it (pointer outside
    // buffer is UB).
    if (!Verify(start + o, 1)) return 0;
    return o;
  }

  template <typename OffsetT = uoffset_t>
  size_t VerifyOffset(const uint8_t* const base, const voffset_t start) const {
    return VerifyOffset<OffsetT>(static_cast<size_t>(base - buf_) + start);
  }

  // Called at the start of a table to increase counters measuring data
  // structure depth and amount, and possibly bails out with false if limits set
  // by the constructor have been hit. Needs to be balanced with EndTable().
  bool VerifyComplexity(const size_t tableo = 0) {
    depth_++;
    table_counter()++;
    if (depth_ > opts_.max_depth) {
      RecordError(VerificationError::depth_limit, tableo);
      depth_--;
      table_counter()--;
      return false;
    }
    if (table_counter() > opts_.max_tables) {
      RecordError(VerificationError::table_limit, tableo);
      depth_--;
      table_counter()--;
      return false;
    }
    return Check(true);
  }

  // Returns the message size in bytes.
  //
  // This should only be called after first calling VerifyBuffer or
  // VerifySizePrefixedBuffer.
  //
  // This method should only be called for VerifierTemplate instances
  // where the TrackVerifierBufferSize template parameter is true,
  // i.e. for SizeVerifier.  For instances where TrackVerifierBufferSize
  // is false, this fails at runtime or returns zero.
  size_t GetComputedSize() const {
    if (TrackVerifierBufferSize) {
      uintptr_t size = upper_bound_;
      // Align the size to uoffset_t
      size = (size - 1 + sizeof(uoffset_t)) & ~(sizeof(uoffset_t) - 1);
      return (size > size_) ? 0 : size;
    }
    // Must use SizeVerifier, or (deprecated) turn on
    // FLATBUFFERS_TRACK_VERIFIER_BUFFER_SIZE, for this to work.
    (void)upper_bound_;
    FLATBUFFERS_ASSERT(false);
    return 0;
  }

  // Report for the most recent root verification. Defaulted while proofs are
  // disabled or before any root call has happened.
  VerificationReport GetVerificationReport() const { return report_; }

  std::vector<uint8_t>* GetFlexReuseTracker() { return flex_reuse_tracker_; }

  void SetFlexReuseTracker(std::vector<uint8_t>* const rt) {
    flex_reuse_tracker_ = rt;
  }

 private:
  struct Interval {
    size_t begin;
    size_t end;
  };

  // Identity of a table proof: the byte domain (origin pointer and length),
  // the schema table type tag and the table offset inside that domain.
  struct ProofKey {
    const uint8_t* domain_base;
    size_t domain_size;
    size_t table_offset;
    const void* type_tag;

    ProofKey(const uint8_t* base, size_t len, size_t off, const void* tag)
        : domain_base(base),
          domain_size(len),
          table_offset(off),
          type_tag(tag) {}

    bool operator==(const ProofKey& other) const {
      return domain_base == other.domain_base &&
             domain_size == other.domain_size &&
             table_offset == other.table_offset &&
             type_tag == other.type_tag;
    }
  };

  struct ProofKeyHash {
    size_t operator()(const ProofKey& key) const {
      size_t h = std::hash<const uint8_t*>()(key.domain_base);
      h ^= std::hash<size_t>()(key.domain_size) + 0x9e3779b9 + (h << 6) +
           (h >> 2);
      h ^= std::hash<size_t>()(key.table_offset) + 0x9e3779b9 + (h << 6) +
           (h >> 2);
      h ^= std::hash<const void*>()(key.type_tag) + 0x9e3779b9 + (h << 6) +
           (h >> 2);
      return h;
    }
  };

  struct Proof {
    // Max table height of the reachable subgraph (leaf == 1).
    uoffset_t height;
    // Checked byte ranges, domain-relative, kept as a disjoint union.
    std::vector<Interval> coverage;

    Proof(uoffset_t h, std::vector<Interval> cov)
        : height(h), coverage(std::move(cov)) {}
  };

  struct Frame {
    ProofKey key;
    uoffset_t height;
    bool cached;
    // Tables from pre-proof generated headers do not produce proofs.
    bool legacy;
    std::vector<Interval> coverage;

    Frame(const ProofKey& k, uoffset_t h, bool is_cached,
          bool is_legacy = false)
        : key(k), height(h), cached(is_cached), legacy(is_legacy) {}
  };

  struct ProofState {
    std::unordered_map<ProofKey, Proof, ProofKeyHash> completed;
    std::unordered_set<ProofKey, ProofKeyHash> in_progress;
    uoffset_t num_tables = 0;
    uoffset_t committed_tables = 0;
    uoffset_t cache_hits = 0;
    VerificationError first_error = VerificationError::none;
    size_t error_domain = 0;
    size_t error_offset = 0;
  };

  // Nested-domain constructor: shares the root transaction and budgets.
  VerifierTemplate(const uint8_t* const buf, const size_t buf_len,
                   const Options& opts,
                   const std::shared_ptr<ProofState>& state,
                   const size_t domain_abs, const uoffset_t parent_depth)
      : buf_(buf),
        size_(buf_len),
        opts_(opts),
        depth_(parent_depth),
        state_(state),
        domain_abs_(domain_abs),
        nested_(true) {}

  void OpenProofState(const size_t domain_abs) {
    state_ = std::make_shared<ProofState>();
    domain_abs_ = domain_abs;
    depth_ = 0;
    num_tables_ = 0;
    upper_bound_ = 0;
    stack_.clear();
  }

  // Opens a root transaction. Every root call starts from a fresh one, so no
  // active stack, counters or coverage survive from a previous (failed) call.
  // Nested verifiers do not own the transaction.
  bool BeginRoot() {
    if (nested_) return false;
    if (!opts_.reuse_tables) {
      depth_ = 0;
      num_tables_ = 0;
      upper_bound_ = 0;
      report_ = VerificationReport();
      return true;
    }
    OpenProofState(0);
    return true;
  }

  // Publishes the report only on the outermost root call and drops every
  // proof: proofs never persist across roots.
  bool FinishRoot(const bool owns, const bool ok) {
    if (!owns) return ok;
    if (!opts_.reuse_tables) return ok;

    if (ok) {
      report_.error = VerificationError::none;
      report_.committed_tables = state_->committed_tables;
      report_.cache_hits = state_->cache_hits;
      report_.domain_offset = 0;
      report_.offset = 0;
    } else {
      report_.error = state_->first_error == VerificationError::none
                          ? VerificationError::invalid_buffer
                          : state_->first_error;
      report_.committed_tables = 0;
      report_.cache_hits = 0;
      report_.domain_offset = state_->error_domain;
      report_.offset = state_->error_offset;
    }
    // Discard the whole transaction; nothing is reusable afterwards.
    state_.reset();
    stack_.clear();
    depth_ = 0;
    num_tables_ = 0;
    // upper_bound_ is intentionally retained for SizeVerifier callers that
    // read GetComputedSize() after the root call; BeginRoot() resets it.
    return ok;
  }

  template <typename T>
  bool VerifyBufferImpl(const char* const identifier, const size_t start) {
    // Buffers have to be of some size to be valid. The reason it is a runtime
    // check instead of static_assert, is that nested flatbuffers go through
    // this call and their size is determined at runtime.
    if (!Check(size_ >= FLATBUFFERS_MIN_BUFFER_SIZE)) {
      RecordError(VerificationError::invalid_buffer, start);
      return false;
    }

    // If an identifier is provided, check that we have a buffer
    if (identifier && !Check((size_ >= 2 * sizeof(flatbuffers::uoffset_t) &&
                              BufferHasIdentifier(buf_ + start, identifier)))) {
      RecordError(VerificationError::invalid_buffer, start);
      return false;
    }

    // Call T::Verify, which must be in the generated code for this type.
    const auto o = VerifyOffset<uoffset_t>(start);
    if (!Check(o != 0)) {
      RecordError(VerificationError::invalid_buffer, start);
      return false;
    }
    if (!(reinterpret_cast<const T*>(buf_ + start + o)->Verify(*this)))
      return false;
    if (TrackVerifierBufferSize) {
      if (GetComputedSize() == 0) return false;
    }
    return true;
  }

  void RecordError(const VerificationError error,
                   const size_t domain_relative_offset) const {
    if (!state_ ||
        state_->first_error != VerificationError::none) {
      return;
    }
    state_->first_error = error;
    state_->error_domain = domain_abs_;
    state_->error_offset = domain_relative_offset;
  }

  // Structural vtable checks without the complexity accounting, which the
  // proof machinery handles itself in BeginTable().
  FLATBUFFERS_SUPPRESS_UBSAN("unsigned-integer-overflow")
  bool VerifyTableStructure(const uint8_t* const table) const {
    const auto tableo = static_cast<size_t>(table - buf_);
    if (!Verify<soffset_t>(tableo)) return false;
    const auto vtableo =
        tableo - static_cast<size_t>(ReadScalar<soffset_t>(table));
    if (!(Verify<voffset_t>(vtableo) &&
          VerifyAlignment(ReadScalar<voffset_t>(buf_ + vtableo),
                          sizeof(voffset_t))))
      return false;
    const auto vsize = ReadScalar<voffset_t>(buf_ + vtableo);
    if (!Check((vsize & 1) == 0)) {
      RecordError(VerificationError::invalid_buffer, vtableo);
      return false;
    }
    return Verify(vtableo, vsize);
  }

  static void MergeIntervalInto(std::vector<Interval>& ranges,
                                const Interval& iv) {
    if (iv.begin == iv.end) return;
    for (auto& existing : ranges) {
      if (iv.begin <= existing.end && existing.begin <= iv.end) {
        // Overlapping or adjacent: extend in place.
        if (iv.begin < existing.begin) existing.begin = iv.begin;
        if (iv.end > existing.end) existing.end = iv.end;
        return;
      }
    }
    ranges.push_back(iv);
  }

  void AddCoverage(const size_t elem, const size_t elem_len) const {
    if (!state_ || stack_.empty()) return;
    MergeIntervalInto(stack_.back().coverage,
                      Interval{elem, elem + elem_len});
  }

  void MergeCoverage(const std::vector<Interval>& ranges) {
    for (const auto& iv : ranges) {
      MergeIntervalInto(stack_.back().coverage, iv);
      if (TrackVerifierBufferSize && iv.end > upper_bound_) {
        upper_bound_ = iv.end;
      }
    }
  }

  static void MergeFrameCoverage(Frame& parent,
                                 const std::vector<Interval>& ranges) {
    for (const auto& iv : ranges) MergeIntervalInto(parent.coverage, iv);
  }

  uoffset_t& table_counter() {
    return state_ ? state_->num_tables : num_tables_;
  }

  const uint8_t* buf_;
  const size_t size_;
  const Options opts_;

  mutable size_t upper_bound_ = 0;

  uoffset_t depth_ = 0;
  uoffset_t num_tables_ = 0;
  std::vector<uint8_t>* flex_reuse_tracker_ = nullptr;

  // Proof support; null whenever reuse_tables is off or the root finished.
  mutable std::shared_ptr<ProofState> state_;
  // Frames of tables currently open on this verifier instance. Nested
  // verifiers keep their own stack because coverage is domain-relative.
  mutable std::vector<Frame> stack_;
  // Start of this verifier's domain relative to the outermost buffer.
  size_t domain_abs_ = 0;
  // Nested verifiers share the transaction instead of owning it.
  bool nested_ = false;
  VerificationReport report_;
};

// Specialization for 64-bit offsets.
template <>
template <>
inline size_t VerifierTemplate<false>::VerifyOffset<uoffset64_t>(
    const size_t start) const {
  return VerifyOffset<uoffset64_t, soffset64_t>(start);
}
template <>
template <>
inline size_t VerifierTemplate<true>::VerifyOffset<uoffset64_t>(
    const size_t start) const {
  return VerifyOffset<uoffset64_t, soffset64_t>(start);
}

// Instance of VerifierTemplate that supports GetComputedSize().
using SizeVerifier = VerifierTemplate</*TrackVerifierBufferSize = */ true>;

// The FLATBUFFERS_TRACK_VERIFIER_BUFFER_SIZE build configuration macro is
// deprecated, and should not be defined, since it is easy to misuse in ways
// that result in ODR violations. Rather than using Verifier and defining
// FLATBUFFERS_TRACK_VERIFIER_BUFFER_SIZE, please use SizeVerifier instead.
#ifdef FLATBUFFERS_TRACK_VERIFIER_BUFFER_SIZE  // Deprecated, see above.
using Verifier = SizeVerifier;
#else
// Instance of VerifierTemplate that is slightly faster, but does not
// support GetComputedSize().
using Verifier = VerifierTemplate</*TrackVerifierBufferSize = */ false>;
#endif

}  // namespace flatbuffers

#endif  // FLATBUFFERS_VERIFIER_H_
