// Copyright 2016 The Draco Authors.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//
#include "draco/compression/mesh/mesh_decode_session.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include "draco/attributes/attribute_quantization_transform.h"
#include "draco/attributes/attribute_transform_data.h"
#include "draco/compression/attributes/mesh_attribute_indices_encoding_data.h"
#include "draco/compression/bit_coders/rans_bit_decoder.h"
#include "draco/compression/config/compression_shared.h"
#include "draco/compression/entropy/ans.h"
#include "draco/compression/entropy/rans_symbol_coding.h"
#include "draco/compression/mesh/mesh_edgebreaker_shared.h"
#include "draco/core/bit_utils.h"
#include "draco/core/decoder_buffer.h"
#include "draco/core/math_utils.h"
#include "draco/core/quantization_utils.h"
#include "draco/core/varint_decoding.h"
#include "draco/mesh/corner_table.h"
#include "draco/mesh/corner_table_iterators.h"
#include "draco/mesh/mesh_attribute_corner_table.h"

namespace draco {
namespace {

// ---------------------------------------------------------------------------
// Uniform read-only view over the two corner table flavours used by the
// decoder (base CornerTable and MeshAttributeCornerTable).
// ---------------------------------------------------------------------------
class MeshConn {
 public:
  virtual ~MeshConn() = default;
  virtual CornerIndex Next(CornerIndex c) const = 0;
  virtual CornerIndex Previous(CornerIndex c) const = 0;
  virtual CornerIndex Opposite(CornerIndex c) const = 0;
  virtual VertexIndex Vertex(CornerIndex c) const = 0;
  virtual CornerIndex LeftMostCorner(VertexIndex v) const = 0;
  virtual CornerIndex SwingRight(CornerIndex c) const = 0;
  virtual CornerIndex SwingLeft(CornerIndex c) const = 0;
  virtual CornerIndex GetRightCorner(CornerIndex c) const = 0;
  virtual CornerIndex GetLeftCorner(CornerIndex c) const = 0;
  virtual bool IsOnBoundary(VertexIndex v) const = 0;
  virtual int num_faces() const = 0;
  virtual int num_vertices() const = 0;
};

class BaseConn : public MeshConn {
 public:
  explicit BaseConn(const CornerTable* t) : t_(t) {}
  CornerIndex Next(CornerIndex c) const override { return t_->Next(c); }
  CornerIndex Previous(CornerIndex c) const override { return t_->Previous(c); }
  CornerIndex Opposite(CornerIndex c) const override { return t_->Opposite(c); }
  VertexIndex Vertex(CornerIndex c) const override { return t_->Vertex(c); }
  CornerIndex LeftMostCorner(VertexIndex v) const override {
    return t_->LeftMostCorner(v);
  }
  CornerIndex SwingRight(CornerIndex c) const override {
    return t_->SwingRight(c);
  }
  CornerIndex SwingLeft(CornerIndex c) const override { return t_->SwingLeft(c); }
  CornerIndex GetRightCorner(CornerIndex c) const override {
    return t_->GetRightCorner(c);
  }
  CornerIndex GetLeftCorner(CornerIndex c) const override {
    return t_->GetLeftCorner(c);
  }
  bool IsOnBoundary(VertexIndex v) const override {
    return t_->IsOnBoundary(v);
  }
  int num_faces() const override { return t_->num_faces(); }
  int num_vertices() const override { return t_->num_vertices(); }

 private:
  const CornerTable* t_;
};

class AttConn : public MeshConn {
 public:
  explicit AttConn(const MeshAttributeCornerTable* t) : t_(t) {}
  CornerIndex Next(CornerIndex c) const override { return t_->Next(c); }
  CornerIndex Previous(CornerIndex c) const override { return t_->Previous(c); }
  CornerIndex Opposite(CornerIndex c) const override { return t_->Opposite(c); }
  VertexIndex Vertex(CornerIndex c) const override { return t_->Vertex(c); }
  CornerIndex LeftMostCorner(VertexIndex v) const override {
    return t_->LeftMostCorner(v);
  }
  CornerIndex SwingRight(CornerIndex c) const override {
    return t_->SwingRight(c);
  }
  CornerIndex SwingLeft(CornerIndex c) const override { return t_->SwingLeft(c); }
  CornerIndex GetRightCorner(CornerIndex c) const override {
    return t_->GetRightCorner(c);
  }
  CornerIndex GetLeftCorner(CornerIndex c) const override {
    return t_->GetLeftCorner(c);
  }
  bool IsOnBoundary(VertexIndex v) const override {
    return t_->IsOnBoundary(v);
  }
  int num_faces() const override { return t_->num_faces(); }
  int num_vertices() const override { return t_->num_vertices(); }

 private:
  const MeshAttributeCornerTable* t_;
};

// ---------------------------------------------------------------------------
// Incremental rANS symbol decoder mirroring RAnsSymbolDecoder<>::Create().
// The probability table is parsed over multiple TableStep() calls; each call
// processes at most one table entry / run item.
// ---------------------------------------------------------------------------
class ISymDecoder {
 public:
  virtual ~ISymDecoder() = default;
  virtual bool ReadHeader(DecoderBuffer* buffer) = 0;
  // Processes at most |budget| table items. Returns the number processed and
  // sets |done| / |err|.
  virtual size_t TableStep(size_t budget, DecoderBuffer* buffer, bool* done,
                           bool* err) = 0;
  virtual bool Start(DecoderBuffer* buffer) = 0;
  virtual uint32_t Decode() = 0;
  virtual void End() = 0;
};

template <int N>
class SymDecoder : public ISymDecoder {
 public:
  SymDecoder() : num_symbols_(0), pos_(0), in_run_(false), run_end_(0) {}

  bool ReadHeader(DecoderBuffer* buffer) override {
    if (buffer->bitstream_version() == 0) return false;
    if (!DecodeVarint<uint32_t>(&num_symbols_, buffer)) return false;
    if (num_symbols_ / 64 > buffer->remaining_size()) return false;
    table_.assign(num_symbols_, 0);
    return true;
  }

  size_t TableStep(size_t budget, DecoderBuffer* buffer, bool* done,
                   bool* err) override {
    *done = false;
    *err = false;
    if (num_symbols_ == 0) {
      *done = true;
      return 0;
    }
    size_t used = 0;
    while (used < budget && pos_ < num_symbols_) {
      if (in_run_) {
        table_[pos_++] = 0;
        ++used;
        if (pos_ >= run_end_) in_run_ = false;
        continue;
      }
      uint8_t prob_data = 0;
      if (!buffer->Decode(&prob_data)) {
        *err = true;
        return used;
      }
      const int token = prob_data & 3;
      if (token == 3) {
        const uint32_t offset = prob_data >> 2;
        if (pos_ + offset >= num_symbols_) {
          *err = true;
          return used;
        }
        run_end_ = pos_ + offset + 1;
        in_run_ = true;
        continue;
      }
      const int extra_bytes = token;
      uint32_t prob = prob_data >> 2;
      for (int b = 0; b < extra_bytes; ++b) {
        uint8_t eb = 0;
        if (!buffer->Decode(&eb)) {
          *err = true;
          return used;
        }
        prob |= static_cast<uint32_t>(eb) << (8 * (b + 1) - 2);
      }
      table_[pos_++] = prob;
      ++used;
    }
    if (pos_ >= num_symbols_) {
      if (!ans_.rans_build_look_up_table(table_.data(), num_symbols_)) {
        *err = true;
        return used;
      }
      *done = true;
    }
    return used;
  }

  bool Start(DecoderBuffer* buffer) override {
    uint64_t bytes_encoded = 0;
    if (!DecodeVarint<uint64_t>(&bytes_encoded, buffer)) return false;
    if (bytes_encoded > static_cast<uint64_t>(buffer->remaining_size())) {
      return false;
    }
    const uint8_t* const data_head =
        reinterpret_cast<const uint8_t*>(buffer->data_head());
    buffer->Advance(static_cast<int64_t>(bytes_encoded));
    if (ans_.read_init(data_head, static_cast<int>(bytes_encoded)) != 0) {
      return false;
    }
    return true;
  }
  uint32_t Decode() override { return ans_.rans_read(); }
  void End() override { ans_.read_end(); }

 private:
  static constexpr int kPrecisionBits =
      ComputeRAnsPrecisionFromUniqueSymbolsBitLength(N);
  std::vector<uint32_t> table_;
  uint32_t num_symbols_;
  uint32_t pos_;
  bool in_run_;
  uint32_t run_end_;
  RAnsDecoder<kPrecisionBits> ans_;
};

std::unique_ptr<ISymDecoder> CreateRawSymDecoder(int max_bit_length) {
  switch (max_bit_length) {
    case 1: return std::unique_ptr<ISymDecoder>(new SymDecoder<1>());
    case 2: return std::unique_ptr<ISymDecoder>(new SymDecoder<2>());
    case 3: return std::unique_ptr<ISymDecoder>(new SymDecoder<3>());
    case 4: return std::unique_ptr<ISymDecoder>(new SymDecoder<4>());
    case 5: return std::unique_ptr<ISymDecoder>(new SymDecoder<5>());
    case 6: return std::unique_ptr<ISymDecoder>(new SymDecoder<6>());
    case 7: return std::unique_ptr<ISymDecoder>(new SymDecoder<7>());
    case 8: return std::unique_ptr<ISymDecoder>(new SymDecoder<8>());
    case 9: return std::unique_ptr<ISymDecoder>(new SymDecoder<9>());
    case 10: return std::unique_ptr<ISymDecoder>(new SymDecoder<10>());
    case 11: return std::unique_ptr<ISymDecoder>(new SymDecoder<11>());
    case 12: return std::unique_ptr<ISymDecoder>(new SymDecoder<12>());
    case 13: return std::unique_ptr<ISymDecoder>(new SymDecoder<13>());
    case 14: return std::unique_ptr<ISymDecoder>(new SymDecoder<14>());
    case 15: return std::unique_ptr<ISymDecoder>(new SymDecoder<15>());
    case 16: return std::unique_ptr<ISymDecoder>(new SymDecoder<16>());
    case 17: return std::unique_ptr<ISymDecoder>(new SymDecoder<17>());
    case 18: return std::unique_ptr<ISymDecoder>(new SymDecoder<18>());
    default: return nullptr;
  }
}

// Wrap-transform decoding shared by all supported prediction schemes.
struct WrapTransform {
  int32_t min_value = 0;
  int32_t max_value = 0;
  int32_t max_dif = 0;
  bool set = false;

  bool SetBounds(int32_t mn, int32_t mx) {
    if (mn > mx) return false;
    const int64_t dif = static_cast<int64_t>(mx) - static_cast<int64_t>(mn);
    if (dif < 0 || dif >= std::numeric_limits<int32_t>::max()) return false;
    min_value = mn;
    max_value = mx;
    max_dif = 1 + static_cast<int32_t>(dif);
    set = true;
    return true;
  }

  void Apply(const int32_t* predicted, const int32_t* corr, int32_t* out,
             int num_components) const {
    for (int i = 0; i < num_components; ++i) {
      int32_t p = predicted[i];
      if (p > max_value) {
        p = max_value;
      } else if (p < min_value) {
        p = min_value;
      }
      int64_t value = static_cast<int64_t>(p) + static_cast<int64_t>(corr[i]);
      if (value > max_value) {
        value -= max_dif;
      } else if (value < min_value) {
        value += max_dif;
      }
      out[i] = static_cast<int32_t>(value);
    }
  }
};

}  // namespace

// ---------------------------------------------------------------------------
// Session implementation.
// ---------------------------------------------------------------------------
class MeshDecodeSession::Impl {
 public:
  explicit Impl(MeshDecodeSession* owner) : owner_(owner) {}
  ~Impl() = default;

  using State = MeshDecodeSession::State;
  using Stage = MeshDecodeSession::Stage;
  using BeginResult = MeshDecodeSession::BeginResult;
  using StepResult = MeshDecodeSession::StepResult;
  using Progress = MeshDecodeSession::Progress;

  void SetSkip(GeometryAttribute::Type type) { skip_[type] = true; }
  State state() const { return state_; }
  const Status& error_status() const { return error_; }
  const Mesh* result() const {
    return state_ == State::kDone ? mesh_.get() : nullptr;
  }

  Progress progress() const {
    Progress p;
    p.stage = StageForPhase();
    p.total_work = total_work_;
    p.topology_symbols = c_topology_symbols_;
    p.seam_bits = c_seam_bits_;
    p.traversed_corners = c_traversed_;
    p.entropy_residual_components = c_entropy_residuals_;
    p.predicted_values = c_predicted_;
    p.inverse_transformed_values = c_inverse_;
    return p;
  }

  BeginResult Begin(const void* data, size_t size) {
    StaticAssertHeaderSize();
    if (state_ == State::kWorking) return BeginResult::kBusy;
    if (!ValidFixedHeader(data, size)) return BeginResult::kInvalidHeader;
    ResetDecodeStorage();
    buffer_.assign(static_cast<const uint8_t*>(data),
                   static_cast<const uint8_t*>(data) + size);
    state_ = State::kWorking;
    phase_ = Phase::kBodyCounts;
    counts_state_ = 0;
    split_state_ = 0;
    setup_state_ = 0;
    symbol_id_ = 0;
    sym_sub_state_ = 0;
    num_faces_decoded_ = 0;
    repair_state_ = 0;
    seam_state_ = 0;
    attr_conn_state_ = 0;
    attr_conn_index_ = 0;
    point_map_state_ = 0;
    attribute_decoder_state_ = 0;
    descriptor_state_ = 0;
    descriptor_group_ = 0;
    group_decode_state_ = 0;
    group_index_ = 0;
    return BeginResult::kOk;
  }

  StepResult Step(size_t budget) {
    if (state_ != State::kWorking) return {0, state_};
    size_t work = 0;
    while (work < budget && state_ == State::kWorking) {
      const size_t used = StepOnce(budget - work);
      work += used;
      if (state_ != State::kWorking) break;
      if (used == 0) {
        ++zero_progress_;
        if (zero_progress_ > 1000000 + 1000 * buffer_.size()) {
          Fail(Status::DRACO_ERROR, "Decoder made no progress.");
        }
      } else {
        zero_progress_ = 0;
      }
    }
    total_work_ += work;
    return {work, state_};
  }

  void Cancel() {
    ResetDecodeStorage();
    state_ = State::kCancelled;
  }
  void Reset() {
    ResetDecodeStorage();
    state_ = State::kInitial;
  }

  Status DecodeToCompletion(const DecoderOptions& options,
                            Mesh* out_mesh) {
    skip_[GeometryAttribute::POSITION] = options.GetAttributeBool(
        GeometryAttribute::POSITION, "skip_attribute_transform", false);
    skip_[GeometryAttribute::TEX_COORD] = options.GetAttributeBool(
        GeometryAttribute::TEX_COORD, "skip_attribute_transform", false);
    if (state_ != State::kWorking) {
      return Status(Status::DRACO_ERROR, "Decode session is not running.");
    }
    while (state_ == State::kWorking) {
      Step(0x7fffffffffffffffULL);
    }
    if (state_ == State::kError) {
      Status status = error_;
      ResetDecodeStorage();
      state_ = State::kInitial;
      return status;
    }
    if (state_ != State::kDone || mesh_ == nullptr) {
      return Status(Status::DRACO_ERROR, "Decode session produced no mesh.");
    }
    // Transfer the decoded faces and attributes into the caller's mesh.
    out_mesh->SetNumFaces(mesh_->num_faces());
    for (FaceIndex f(0); f < mesh_->num_faces(); ++f) {
      out_mesh->SetFace(f, mesh_->face(f));
    }
    out_mesh->set_num_points(mesh_->num_points());
    for (int i = 0; i < mesh_->num_attributes(); ++i) {
      std::unique_ptr<PointAttribute> attribute(new PointAttribute());
      attribute->CopyFrom(*mesh_->attribute(i));
      out_mesh->AddAttribute(std::move(attribute));
    }
    ResetDecodeStorage();
    state_ = State::kInitial;
    return OkStatus();
  }

 private:
  static constexpr size_t kHeaderSize = 11;
  static void StaticAssertHeaderSize() {
    static_assert(sizeof(DracoHeader) >= 11, "unexpected header size");
  }

  enum class Phase {
    kBodyCounts,
    kSplitEvents,
    kTraversalSetup,
    kSymbols,
    kStartFaces,
    kConnectivityRepair,
    kAttrSeams,
    kAttrConnectivity,
    kPointMapping,
    kAttrDecodersHeader,
    kAttrDescriptors,
    kGroupDecode,
    kFinished,
  };

  struct AttrSeamData {
    int decoder_id = -1;
    bool is_connectivity_used = true;
    MeshAttributeCornerTable connectivity;
    MeshAttributeIndicesEncodingData encoding;
    std::vector<int32_t> seam_corners;
    MeshAttributeCornerTable::IdentityRecomputeState recompute_state;
  };

  struct AttrGroup {
    int att_data_id = -1;
    uint8_t decoder_type = 0;
    uint8_t traversal_method = 0;
    std::vector<int> attr_indices;
  };

  struct Predictor {
    int method = -1;  // PredictionSchemeMethod; -1 == none
    int num_components = 0;
    WrapTransform transform;
    const PointAttribute* pos_portable = nullptr;
    int32_t num_orientations = 0;
    std::vector<uint8_t> orientations;
    int32_t orient_next = 0;
    bool orient_done = false;
    bool last_orientation = true;
    RAnsBitDecoder orient_decoder;
    MeshConn* conn = nullptr;
    const MeshAttributeIndicesEncodingData* enc = nullptr;
    const std::vector<PointIndex>* entry_to_point = nullptr;
    int sub = 0;
  };

  struct AttrDecode {
    int point_att_id = -1;
    GeometryAttribute::Type type = GeometryAttribute::INVALID;
    uint8_t num_components = 0;
    DataType data_type = DT_INVALID;
    uint32_t unique_id = 0;
    bool normalized = false;
    uint8_t seq_decoder_type = 0;

    bool quantized = false;
    std::unique_ptr<PointAttribute> portable;
    const PointAttribute* portable_pos_ = nullptr;
    int32_t* pdata = nullptr;
    uint32_t entries = 0;
    uint32_t num_values = 0;
    int state = 0;
    int32_t stream_value = 0;
    // Parent mapping copy (portable UV predictor).
    const PointAttribute* map_src = nullptr;
    uint32_t map_next = 0;
    uint32_t map_size = 0;
    bool map_initialized = false;
    // Entropy.
    bool entropy_raw = false;
    uint8_t raw_num_bytes = 0;
    std::unique_ptr<ISymDecoder> sym;
    int scheme = 0;  // 1 tagged, 2 raw
    uint32_t value_id = 0;
    uint32_t pending_components = 0;
    uint32_t pending_bits = 0;
    bool bits_active = false;
    Predictor pred;
    // Quantization parameters.
    AttributeQuantizationTransform quant;
    bool has_quant = false;
    // Raw float attribute copy.
    uint32_t copy_next = 0;
    // Skip-transform copy.
    bool copying_skip = false;
    std::vector<AttributeValueIndex> skip_map;
    uint32_t mapping_next = 0;
    // Final transform.
    uint32_t dequant_next = 0;
    bool pending_float = false;
    float pending_values[3] = {0.f, 0.f, 0.f};
    bool aux_done = false;
  };

  enum GroupPhase {
    kGroupBegin = 0,
    kGroupSeqRun,
    kGroupMap,
    kGroupPortable,
    kGroupData,
    kGroupTransform,
    kGroupDone,
  };

  struct SeqRunner {
    int kind = 0;  // 0 = DFS, 1 = prediction degree
    const MeshConn* conn = nullptr;
    MeshAttributeIndicesEncodingData* enc = nullptr;
    std::vector<PointIndex> out;
    std::vector<uint8_t> face_visited;
    std::vector<uint8_t> vert_visited;
    std::vector<CornerIndex> stack;
    int num_faces = 0;
    int outer = 0;
    int state = 0;
    CornerIndex corner = kInvalidCornerIndex;
    FaceIndex face = kInvalidFaceIndex;
    std::vector<int> pred_degree;
    std::vector<CornerIndex> pd_stack[3];
    int pd_best = 0;
    bool done = false;
    uint64_t* traversed = nullptr;

    bool IsFaceVisited(FaceIndex f) const {
      if (f == kInvalidFaceIndex) return true;
      return face_visited[f.value()] != 0;
    }
    bool IsVertVisited(VertexIndex v) const {
      return vert_visited[v.value()] != 0;
    }
    void NewVertex(Mesh* mesh, VertexIndex v, CornerIndex c) {
      const PointIndex point_id =
          mesh->face(FaceIndex(c.value() / 3))[c.value() % 3];
      out.push_back(point_id);
      ++*traversed;
      enc->encoded_attribute_value_index_to_corner_map.push_back(c);
      enc->vertex_to_encoded_attribute_value_index_map[v.value()] =
          enc->num_values;
      ++enc->num_values;
    }
  };

  struct GroupState {
    int group_index = -1;
    const MeshConn* conn = nullptr;
    MeshAttributeIndicesEncodingData* enc = nullptr;
    int phase = kGroupBegin;
    int local = 0;
    SeqRunner seq;
    uint32_t map_next_face = 0;
    int map_local = 0;
  };

  struct DedupState {
    int vertex = 0;
    CornerIndex c = kInvalidCornerIndex;
    CornerIndex dedup_first = kInvalidCornerIndex;
    int phase = 0;
    int attr_index = 0;
    bool searching = false;
    CornerIndex act_c = kInvalidCornerIndex;
    CornerIndex prev_c = kInvalidCornerIndex;
  };

  // ---------------------------------------------------------------- helpers

  bool ValidFixedHeader(const void* data, size_t size) const {
    if (data == nullptr || size < kHeaderSize) return false;
    const uint8_t* d = static_cast<const uint8_t*>(data);
    if (std::memcmp(d, "DRACO", 5) != 0) return false;
    const uint8_t major = d[5];
    const uint8_t minor = d[6];
    const uint8_t type = d[7];
    const uint8_t method = d[8];
    uint16_t flags = 0;
    std::memcpy(&flags, d + 9, 2);
    if (major != 2 || minor != 2) return false;
    if (type != TRIANGULAR_MESH) return false;
    if (method != MESH_EDGEBREAKER_ENCODING) return false;
    if (flags & METADATA_FLAG_MASK) return false;
    return true;
  }

  void ResetDecodeStorage() {
    buffer_.clear();
    buffer_.shrink_to_fit();
    mesh_.reset();
    corner_table_.reset();
    base_conn_ = std::unique_ptr<BaseConn>();
    att_conns_.clear();
    seam_data_.clear();
    groups_.clear();
    attrs_.clear();
    active_corner_stack_.clear();
    topology_split_active_corners_.clear();
    topology_split_data_.clear();
    hole_event_data_.clear();
    invalid_vertices_.clear();
    point_to_corner_map_.clear();
    corner_to_point_map_.clear();
    group_point_ids_.clear();
    is_vert_hole_.clear();
    main_buf_ = DecoderBuffer();
    symbol_buf_ = DecoderBuffer();
    start_face_decoder_ = RAnsBitDecoder();
    seam_decoders_.clear();
    pos_encoding_data_ = MeshAttributeIndicesEncodingData();
    total_work_ = 0;
    c_topology_symbols_ = 0;
    c_seam_bits_ = 0;
    c_traversed_ = 0;
    c_entropy_residuals_ = 0;
    c_predicted_ = 0;
    c_inverse_ = 0;
    c_direction_bits_ = 0;
    zero_progress_ = 0;
  }

  void Fail(Status::Code code, const char* msg) {
    error_ = Status(code, msg);
    state_ = State::kError;
  }

  Stage StageForPhase() const {
    switch (phase_) {
      case Phase::kBodyCounts:
      case Phase::kSplitEvents:
      case Phase::kTraversalSetup:
      case Phase::kSymbols:
      case Phase::kStartFaces:
      case Phase::kConnectivityRepair:
        return Stage::kConnectivity;
      case Phase::kAttrSeams:
        return Stage::kAttributeSeams;
      case Phase::kAttrConnectivity:
        return Stage::kAttributeConnectivity;
      case Phase::kPointMapping:
        return Stage::kPointMapping;
      case Phase::kAttrDecodersHeader:
      case Phase::kAttrDescriptors:
        return Stage::kAttributeSequence;
      case Phase::kGroupDecode:
        if (group_state_.phase <= kGroupMap) return Stage::kAttributeSequence;
        if (group_state_.phase == kGroupData) return Stage::kAttributeEntropy;
        return Stage::kAttributeTransform;
      case Phase::kFinished:
        return Stage::kFinished;
    }
    return Stage::kIdle;
  }

  // ------------------------------------------------------------- step driver

  // Advances the state machine by at most |max_units| discrete operations and
  // returns the number of operations performed. Free state transitions return
  // zero.
  size_t StepOnce(size_t max_units) {
    switch (phase_) {
      case Phase::kBodyCounts: return StepBodyCounts(max_units);
      case Phase::kSplitEvents: return StepSplitEvents(max_units);
      case Phase::kTraversalSetup: return StepTraversalSetup(max_units);
      case Phase::kSymbols: return StepSymbols(max_units);
      case Phase::kStartFaces: return StepStartFaces(max_units);
      case Phase::kConnectivityRepair: return StepConnectivityRepair(max_units);
      case Phase::kAttrSeams: return StepAttrSeams(max_units);
      case Phase::kAttrConnectivity: return StepAttrConnectivity(max_units);
      case Phase::kPointMapping: return StepPointMapping(max_units);
      case Phase::kAttrDecodersHeader: return StepAttrDecodersHeader(max_units);
      case Phase::kAttrDescriptors: return StepAttrDescriptors(max_units);
      case Phase::kGroupDecode: return StepGroupDecode(max_units);
      case Phase::kFinished:
        state_ = State::kDone;
        return 0;
    }
    return 0;
  }

  // --------------------------------------------------------------- body

  size_t StepBodyCounts(size_t /*max_units*/) {
    if (counts_state_ == 0) {
      main_buf_.Init(reinterpret_cast<const char*>(buffer_.data()),
                     buffer_.size(), DRACO_BITSTREAM_VERSION(2, 2));
      main_buf_.Advance(kHeaderSize);
      mesh_.reset(new Mesh());
      counts_state_ = 1;
      return 0;
    }
    // counts_state_ == 1: fixed-size header parsing, not charged.
    // The traversal decoder type precedes the connectivity counts.
    if (!main_buf_.Decode(&traversal_decoder_type_)) {
      Fail(Status::DRACO_ERROR, "Failed to decode traversal type.");
      return 0;
    }
    if (traversal_decoder_type_ != MESH_EDGEBREAKER_STANDARD_ENCODING) {
      Fail(Status::UNSUPPORTED_FEATURE,
           "Only standard Edgebreaker traversal is supported.");
      return 0;
    }
    if (!DecodeVarint<uint32_t>(&num_encoded_vertices_, &main_buf_)) {
      Fail(Status::DRACO_ERROR, "Failed to decode vertex count.");
      return 0;
    }
    if (!DecodeVarint<uint32_t>(&num_faces_, &main_buf_)) {
      Fail(Status::DRACO_ERROR, "Failed to decode face count.");
      return 0;
    }
    if (num_faces_ > std::numeric_limits<CornerIndex::ValueType>::max() / 3) {
      Fail(Status::DRACO_ERROR, "Too many faces.");
      return 0;
    }
    if (num_encoded_vertices_ > num_faces_ * 3) {
      Fail(Status::DRACO_ERROR, "Too many vertices.");
      return 0;
    }
    const uint32_t min_num_face_edges = 3 * num_faces_ / 2;
    const uint64_t v64 = num_encoded_vertices_;
    const uint64_t max_num_vertex_edges = v64 * (v64 - 1) / 2;
    if (max_num_vertex_edges < min_num_face_edges) {
      Fail(Status::DRACO_ERROR, "Impossible mesh properties.");
      return 0;
    }
    uint8_t num_attribute_data = 0;
    if (!main_buf_.Decode(&num_attribute_data)) {
      Fail(Status::DRACO_ERROR, "Failed to decode attribute data count.");
      return 0;
    }
    if (num_attribute_data > 1) {
      Fail(Status::UNSUPPORTED_FEATURE,
           "Only one non-position attribute is supported.");
      return 0;
    }
    num_attribute_data_ = num_attribute_data;
    if (!DecodeVarint<uint32_t>(&num_encoded_symbols_, &main_buf_)) {
      Fail(Status::DRACO_ERROR, "Failed to decode symbol count.");
      return 0;
    }
    if (num_faces_ < num_encoded_symbols_) {
      Fail(Status::DRACO_ERROR, "Invalid symbol count.");
      return 0;
    }
    const uint32_t max_encoded_faces =
        num_encoded_symbols_ + (num_encoded_symbols_ / 3);
    if (num_faces_ > max_encoded_faces) {
      Fail(Status::DRACO_ERROR, "Invalid face count.");
      return 0;
    }
    if (!DecodeVarint<uint32_t>(&num_encoded_split_symbols_, &main_buf_)) {
      Fail(Status::DRACO_ERROR, "Failed to decode split symbol count.");
      return 0;
    }
    if (num_encoded_split_symbols_ > num_encoded_symbols_) {
      Fail(Status::DRACO_ERROR, "Invalid split symbol count.");
      return 0;
    }
    corner_table_.reset(new CornerTable());
    base_conn_.reset(new BaseConn(corner_table_.get()));
    if (!corner_table_->Reset(
            static_cast<int>(num_faces_),
            static_cast<int>(num_encoded_vertices_ +
                             num_encoded_split_symbols_))) {
      Fail(Status::DRACO_ERROR, "Failed to reset corner table.");
      return 0;
    }
    max_num_vertices_ = static_cast<int>(
        num_encoded_vertices_ + num_encoded_split_symbols_);
    is_vert_hole_.assign(num_encoded_vertices_ + num_encoded_split_symbols_,
                         true);
    seam_data_.clear();
    seam_data_.resize(num_attribute_data);
    phase_ = Phase::kSplitEvents;
    split_state_ = 0;
    return 0;
  }

  // --------------------------------------------------------- split events

  size_t StepSplitEvents(size_t /*max_units*/) {
    if (split_state_ == 0) {
      if (!DecodeVarint<uint32_t>(&num_topology_splits_, &main_buf_)) {
        Fail(Status::DRACO_ERROR, "Failed to decode split event count.");
        return 0;
      }
      if (num_topology_splits_ >
          static_cast<uint32_t>(corner_table_->num_faces())) {
        Fail(Status::DRACO_ERROR, "Invalid split event count.");
        return 0;
      }
      split_index_ = 0;
      last_source_symbol_id_ = 0;
      split_state_ = 1;
      return 0;
    }
    if (split_state_ == 1) {
      if (split_index_ < num_topology_splits_) {
        TopologySplitEventData event_data;
        uint32_t delta = 0;
        if (!DecodeVarint<uint32_t>(&delta, &main_buf_)) {
          Fail(Status::DRACO_ERROR, "Failed to decode split event.");
          return 0;
        }
        event_data.source_symbol_id = delta + last_source_symbol_id_;
        if (!DecodeVarint<uint32_t>(&delta, &main_buf_)) {
          Fail(Status::DRACO_ERROR, "Failed to decode split event.");
          return 0;
        }
        if (delta > event_data.source_symbol_id) {
          Fail(Status::DRACO_ERROR, "Invalid split event.");
          return 0;
        }
        event_data.split_symbol_id =
            event_data.source_symbol_id - static_cast<int32_t>(delta);
        last_source_symbol_id_ = event_data.source_symbol_id;
        topology_split_data_.push_back(event_data);
        ++split_index_;
        return 1;
      }
      main_buf_.StartBitDecoding(false, nullptr);
      split_index_ = 0;
      split_state_ = 2;
      return 0;
    }
    // split_state_ == 2: direct bit stream (not separately charged; each event
    // was charged when its delta data was decoded).
    if (split_index_ < num_topology_splits_) {
      uint32_t edge_data = 0;
      main_buf_.DecodeLeastSignificantBits32(1, &edge_data);
      topology_split_data_[split_index_].source_edge = edge_data & 1;
      ++split_index_;
      return 0;
    }
    main_buf_.EndBitDecoding();
    split_state_ = 0;
    phase_ = Phase::kTraversalSetup;
    setup_state_ = 0;
    return 0;
  }

  // ------------------------------------------------------- traversal setup

  size_t StepTraversalSetup(size_t /*max_units*/) {
    if (setup_state_ == 0) {
      symbol_buf_ = main_buf_;
      uint64_t traversal_size = 0;
      if (!symbol_buf_.StartBitDecoding(true, &traversal_size)) {
        Fail(Status::DRACO_ERROR, "Failed to start symbol stream.");
        return 0;
      }
      main_buf_ = symbol_buf_;
      if (traversal_size > static_cast<uint64_t>(main_buf_.remaining_size())) {
        Fail(Status::DRACO_ERROR, "Invalid symbol stream size.");
        return 0;
      }
      main_buf_.Advance(static_cast<int64_t>(traversal_size));
      setup_state_ = 2;
      return 0;
    }
    if (setup_state_ == 2) {
      if (!start_face_decoder_.StartDecoding(&main_buf_)) {
        Fail(Status::DRACO_ERROR, "Failed to start start-face stream.");
        return 0;
      }
      seam_decoders_.clear();
      seam_decoders_.resize(num_attribute_data_);
      seam_index_ = 0;
      setup_state_ = 3;
      return 0;
    }
    if (setup_state_ == 3) {
      if (seam_index_ < num_attribute_data_) {
        if (!seam_decoders_[seam_index_].StartDecoding(&main_buf_)) {
          Fail(Status::DRACO_ERROR, "Failed to start seam stream.");
          return 0;
        }
        ++seam_index_;
        return 0;
      }
      setup_state_ = 0;
      symbol_id_ = 0;
      sym_sub_state_ = 0;
      num_faces_decoded_ = 0;
      phase_ = Phase::kSymbols;
      return 0;
    }
    return 0;
  }

  // -------------------------------------------------------------- symbols

  size_t StepSymbols(size_t max_units) {
    if (symbol_id_ >= static_cast<int>(num_encoded_symbols_)) {
      sym_sub_state_ = 0;
      check_topology_split_ = false;
      phase_ = Phase::kStartFaces;
      return 0;
    }
    if (sym_sub_state_ == 0) {
      // Decode the symbol bits (1 unit).
      current_face_ = FaceIndex(num_faces_decoded_++);
      uint32_t symbol = 0;
      symbol_buf_.DecodeLeastSignificantBits32(1, &symbol);
      if (symbol != TOPOLOGY_C) {
        uint32_t suffix = 0;
        symbol_buf_.DecodeLeastSignificantBits32(2, &suffix);
        symbol |= (suffix << 1);
      }
      current_symbol_ = symbol;
      check_topology_split_ = false;
      sym_sub_state_ = 1;
      ++c_topology_symbols_;
      return 1;
    }
    if (sym_sub_state_ == 1) {
      const size_t used = HandleSymbolBody();
      if (state_ != State::kWorking) return used;
      if (sym_sub_state_ == 1) sym_sub_state_ = 2;
      return used;
    }
    if (sym_sub_state_ == 3) {
      // Split-symbol ring scan: one corner per unit.
      if (ring_corner_ != kInvalidCornerIndex) {
        corner_table_->MapCornerToVertex(ring_corner_, ring_vertex_p_);
        ring_corner_ = corner_table_->SwingLeft(ring_corner_);
        ++c_traversed_;
        if (ring_corner_ == ring_first_) {
          Fail(Status::DRACO_ERROR, "Invalid split symbol ring.");
          return 0;
        }
        return 1;
      }
      corner_table_->MakeVertexIsolated(ring_vertex_n_);
      // Vertices are only collected for removal when the mesh has no
      // non-position attribute connectivity (matching the reference decoder).
      if (seam_data_.empty()) {
        invalid_vertices_.push_back(ring_vertex_n_);
      }
      sym_sub_state_ = 2;
      return 0;
    }
    if (sym_sub_state_ == 2) {
      if (check_topology_split_) {
        const int encoder_symbol_id =
            static_cast<int>(num_encoded_symbols_) - symbol_id_ - 1;
        EdgeFaceName split_edge;
        int encoder_split_symbol_id = 0;
        bool is_split = false;
        IsTopologySplit(encoder_symbol_id, &split_edge,
                        &encoder_split_symbol_id, &is_split);
        if (is_split) {
          if (encoder_split_symbol_id < 0) {
            Fail(Status::DRACO_ERROR, "Invalid split symbol id.");
            return 0;
          }
          const CornerIndex act_top_corner = active_corner_stack_.back();
          CornerIndex new_active_corner;
          if (split_edge == RIGHT_FACE_EDGE) {
            new_active_corner = corner_table_->Next(act_top_corner);
          } else {
            new_active_corner = corner_table_->Previous(act_top_corner);
          }
          const int decoder_split_symbol_id =
              static_cast<int>(num_encoded_symbols_) - encoder_split_symbol_id -
              1;
          topology_split_active_corners_[decoder_split_symbol_id] =
              new_active_corner;
          return 0;
        }
      }
      ++symbol_id_;
      sym_sub_state_ = 0;
      return 0;
    }
    return 0;
  }

  size_t HandleSymbolBody() {
    const uint32_t symbol = current_symbol_;
    const FaceIndex face = current_face_;
    if (symbol == TOPOLOGY_C) {
      if (active_corner_stack_.empty()) {
        Fail(Status::DRACO_ERROR, "Invalid C symbol.");
        return 0;
      }
      const CornerIndex corner_a = active_corner_stack_.back();
      const VertexIndex vertex_x =
          corner_table_->Vertex(corner_table_->Next(corner_a));
      const CornerIndex corner_b =
          corner_table_->Next(corner_table_->LeftMostCorner(vertex_x));
      if (corner_a == corner_b) {
        Fail(Status::DRACO_ERROR, "Invalid C symbol.");
        return 0;
      }
      if (corner_table_->Opposite(corner_a) != kInvalidCornerIndex ||
          corner_table_->Opposite(corner_b) != kInvalidCornerIndex) {
        Fail(Status::DRACO_ERROR, "Invalid C symbol.");
        return 0;
      }
      const CornerIndex corner(3 * face.value());
      SetOppositeCorners(corner_a, corner + 1);
      SetOppositeCorners(corner_b, corner + 2);
      const VertexIndex vert_a_prev =
          corner_table_->Vertex(corner_table_->Previous(corner_a));
      const VertexIndex vert_b_next =
          corner_table_->Vertex(corner_table_->Next(corner_b));
      if (vertex_x == vert_a_prev || vertex_x == vert_b_next) {
        Fail(Status::DRACO_ERROR, "Degenerate C symbol.");
        return 0;
      }
      corner_table_->MapCornerToVertex(corner, vertex_x);
      corner_table_->MapCornerToVertex(corner + 1, vert_b_next);
      corner_table_->MapCornerToVertex(corner + 2, vert_a_prev);
      corner_table_->SetLeftMostCorner(vert_a_prev, corner + 2);
      is_vert_hole_[vertex_x.value()] = false;
      active_corner_stack_.back() = corner;
      return 0;
    }
    if (symbol == TOPOLOGY_R || symbol == TOPOLOGY_L) {
      if (active_corner_stack_.empty()) {
        Fail(Status::DRACO_ERROR, "Invalid R/L symbol.");
        return 0;
      }
      const CornerIndex corner_a = active_corner_stack_.back();
      if (corner_table_->Opposite(corner_a) != kInvalidCornerIndex) {
        Fail(Status::DRACO_ERROR, "Invalid R/L symbol.");
        return 0;
      }
      const CornerIndex corner(3 * face.value());
      CornerIndex opp_corner, corner_l, corner_r;
      if (symbol == TOPOLOGY_R) {
        opp_corner = corner + 2;
        corner_l = corner + 1;
        corner_r = corner;
      } else {
        opp_corner = corner + 1;
        corner_l = corner;
        corner_r = corner + 2;
      }
      SetOppositeCorners(opp_corner, corner_a);
      const VertexIndex new_vert_index = corner_table_->AddNewVertex();
      if (corner_table_->num_vertices() > max_num_vertices_) {
        Fail(Status::DRACO_ERROR, "Too many decoded vertices.");
        return 0;
      }
      corner_table_->MapCornerToVertex(opp_corner, new_vert_index);
      corner_table_->SetLeftMostCorner(new_vert_index, opp_corner);
      const VertexIndex vertex_r =
          corner_table_->Vertex(corner_table_->Previous(corner_a));
      corner_table_->MapCornerToVertex(corner_r, vertex_r);
      corner_table_->SetLeftMostCorner(vertex_r, corner_r);
      corner_table_->MapCornerToVertex(
          corner_l, corner_table_->Vertex(corner_table_->Next(corner_a)));
      active_corner_stack_.back() = corner;
      check_topology_split_ = true;
      return 0;
    }
    if (symbol == TOPOLOGY_S) {
      if (active_corner_stack_.empty()) {
        Fail(Status::DRACO_ERROR, "Invalid S symbol.");
        return 0;
      }
      const CornerIndex corner_b = active_corner_stack_.back();
      active_corner_stack_.pop_back();
      const auto it = topology_split_active_corners_.find(symbol_id_);
      if (it != topology_split_active_corners_.end()) {
        active_corner_stack_.push_back(it->second);
      }
      if (active_corner_stack_.empty()) {
        Fail(Status::DRACO_ERROR, "Invalid S symbol.");
        return 0;
      }
      const CornerIndex corner_a = active_corner_stack_.back();
      if (corner_a == corner_b) {
        Fail(Status::DRACO_ERROR, "Invalid S symbol.");
        return 0;
      }
      if (corner_table_->Opposite(corner_a) != kInvalidCornerIndex ||
          corner_table_->Opposite(corner_b) != kInvalidCornerIndex) {
        Fail(Status::DRACO_ERROR, "Invalid S symbol.");
        return 0;
      }
      const CornerIndex corner(3 * face.value());
      SetOppositeCorners(corner_a, corner + 2);
      SetOppositeCorners(corner_b, corner + 1);
      const VertexIndex vertex_p =
          corner_table_->Vertex(corner_table_->Previous(corner_a));
      corner_table_->MapCornerToVertex(corner, vertex_p);
      corner_table_->MapCornerToVertex(
          corner + 1, corner_table_->Vertex(corner_table_->Next(corner_a)));
      const VertexIndex vert_b_prev =
          corner_table_->Vertex(corner_table_->Previous(corner_b));
      corner_table_->MapCornerToVertex(corner + 2, vert_b_prev);
      corner_table_->SetLeftMostCorner(vert_b_prev, corner + 2);
      CornerIndex corner_n = corner_table_->Next(corner_b);
      const VertexIndex vertex_n = corner_table_->Vertex(corner_n);
      corner_table_->SetLeftMostCorner(vertex_p,
                                       corner_table_->LeftMostCorner(vertex_n));
      ring_corner_ = corner_n;
      ring_first_ = corner_n;
      ring_vertex_p_ = vertex_p;
      ring_vertex_n_ = vertex_n;
      active_corner_stack_.back() = corner;
      sym_sub_state_ = 3;
      return 0;
    }
    if (symbol == TOPOLOGY_E) {
      const CornerIndex corner(3 * face.value());
      const VertexIndex first_vert_index = corner_table_->AddNewVertex();
      corner_table_->MapCornerToVertex(corner, first_vert_index);
      corner_table_->MapCornerToVertex(corner + 1,
                                       corner_table_->AddNewVertex());
      corner_table_->MapCornerToVertex(corner + 2,
                                       corner_table_->AddNewVertex());
      if (corner_table_->num_vertices() > max_num_vertices_) {
        Fail(Status::DRACO_ERROR, "Too many decoded vertices.");
        return 0;
      }
      corner_table_->SetLeftMostCorner(first_vert_index, corner);
      corner_table_->SetLeftMostCorner(first_vert_index + 1, corner + 1);
      corner_table_->SetLeftMostCorner(first_vert_index + 2, corner + 2);
      active_corner_stack_.push_back(corner);
      check_topology_split_ = true;
      return 0;
    }
    Fail(Status::DRACO_ERROR, "Unknown topology symbol.");
    return 0;
  }

  void IsTopologySplit(int encoder_symbol_id, EdgeFaceName* out_face_edge,
                       int* out_encoder_split_symbol_id,
                       bool* out_is_split) {
    *out_is_split = false;
    if (topology_split_data_.empty()) return;
    if (topology_split_data_.back().source_symbol_id >
        static_cast<uint32_t>(encoder_symbol_id)) {
      *out_encoder_split_symbol_id = -1;
      *out_is_split = true;
      return;
    }
    if (topology_split_data_.back().source_symbol_id != encoder_symbol_id) {
      return;
    }
    *out_face_edge =
        static_cast<EdgeFaceName>(topology_split_data_.back().source_edge);
    *out_encoder_split_symbol_id = topology_split_data_.back().split_symbol_id;
    topology_split_data_.pop_back();
    *out_is_split = true;
  }

  void SetOppositeCorners(CornerIndex a, CornerIndex b) {
    corner_table_->SetOppositeCorner(a, b);
    corner_table_->SetOppositeCorner(b, a);
  }

  // ----------------------------------------------------------- start faces

  size_t StepStartFaces(size_t /*max_units*/) {
    if (active_corner_stack_.empty()) {
      if (num_faces_decoded_ != corner_table_->num_faces()) {
        Fail(Status::DRACO_ERROR, "Unexpected number of decoded faces.");
        return 0;
      }
      repair_state_ = 0;
      phase_ = Phase::kConnectivityRepair;
      return 0;
    }
    const CornerIndex corner = active_corner_stack_.back();
    active_corner_stack_.pop_back();
    const bool interior = start_face_decoder_.DecodeNextBit();    if (interior) {
      if (num_faces_decoded_ >= corner_table_->num_faces()) {
        Fail(Status::DRACO_ERROR, "Too many decoded faces.");
        return 0;
      }
      const CornerIndex corner_a = corner;
      const VertexIndex vert_n =
          corner_table_->Vertex(corner_table_->Next(corner_a));
      const CornerIndex corner_b =
          corner_table_->Next(corner_table_->LeftMostCorner(vert_n));
      const VertexIndex vert_x =
          corner_table_->Vertex(corner_table_->Next(corner_b));
      const CornerIndex corner_c =
          corner_table_->Next(corner_table_->LeftMostCorner(vert_x));
      if (corner_a == corner_b || corner_a == corner_c ||
          corner_b == corner_c) {
        Fail(Status::DRACO_ERROR, "Invalid start face.");
        return 0;
      }
      if (corner_table_->Opposite(corner_a) != kInvalidCornerIndex ||
          corner_table_->Opposite(corner_b) != kInvalidCornerIndex ||
          corner_table_->Opposite(corner_c) != kInvalidCornerIndex) {
        Fail(Status::DRACO_ERROR, "Invalid start face.");
        return 0;
      }
      const VertexIndex vert_p =
          corner_table_->Vertex(corner_table_->Next(corner_c));
      const FaceIndex face(num_faces_decoded_++);
      const CornerIndex new_corner(3 * face.value());
      SetOppositeCorners(new_corner, corner_a);
      SetOppositeCorners(new_corner + 1, corner_b);
      SetOppositeCorners(new_corner + 2, corner_c);
      corner_table_->MapCornerToVertex(new_corner, vert_x);
      corner_table_->MapCornerToVertex(new_corner + 1, vert_p);
      corner_table_->MapCornerToVertex(new_corner + 2, vert_n);
      for (int ci = 0; ci < 3; ++ci) {
        is_vert_hole_[corner_table_->Vertex(new_corner + ci).value()] = false;
      }
      init_corners_.push_back(new_corner.value());
    } else {
      init_corners_.push_back(corner.value());
    }
    return 1;
  }

  // ------------------------------------------------------ connectivity repair

  size_t StepConnectivityRepair(size_t /*max_units*/) {
    if (repair_state_ == 0) {
      if (num_faces_decoded_ != corner_table_->num_faces()) {
        Fail(Status::DRACO_ERROR, "Unexpected number of decoded faces.");
        return 0;
      }
      repair_num_vertices_ = corner_table_->num_vertices();
      repair_index_ = 0;
      repair_state_ = 1;
      return 0;
    }
    if (repair_state_ == 1) {
      if (repair_index_ >= static_cast<int>(invalid_vertices_.size())) {
        num_connectivity_verts_ = repair_num_vertices_;
        repair_state_ = 0;
        seam_state_ = 0;
        phase_ = Phase::kAttrSeams;
        return 0;
      }
      const VertexIndex invalid_vert = invalid_vertices_[repair_index_];
      VertexIndex src_vert(repair_num_vertices_ - 1);
      while (corner_table_->LeftMostCorner(src_vert) == kInvalidCornerIndex) {
        src_vert = VertexIndex(--repair_num_vertices_ - 1);
        ++c_traversed_;
        return 1;  // one skipped vertex per unit
      }
      if (src_vert < invalid_vert) {
        ++repair_index_;
        return 0;
      }
      repair_src_vert_ = src_vert;
      repair_invalid_vert_ = invalid_vert;
      ring_it_ =
          VertexCornersIterator<CornerTable>(corner_table_.get(), src_vert);
      repair_state_ = 2;
      return 0;
    }
    // repair_state_ == 2: remap corners of |src_vert|.
    if (ring_it_.End()) {
      corner_table_->SetLeftMostCorner(
          repair_invalid_vert_,
          corner_table_->LeftMostCorner(repair_src_vert_));
      corner_table_->MakeVertexIsolated(repair_src_vert_);
      is_vert_hole_[repair_invalid_vert_.value()] =
          is_vert_hole_[repair_src_vert_.value()];
      is_vert_hole_[repair_src_vert_.value()] = false;
      --repair_num_vertices_;
      ++repair_index_;
      repair_state_ = 1;
      return 0;
    }
    const CornerIndex cid = ring_it_.Corner();
    if (corner_table_->Vertex(cid) != repair_src_vert_) {
      Fail(Status::DRACO_ERROR, "Corrupted invalid vertex remapping.");
      return 0;
    }
    corner_table_->MapCornerToVertex(cid, repair_invalid_vert_);
    ring_it_.Next();
    ++c_traversed_;
    return 1;
  }

  // --------------------------------------------------------- attribute seams

  size_t StepAttrSeams(size_t /*max_units*/) {
    if (num_attribute_data_ == 0) {
      DoneSeams();
      return 0;
    }
    if (seam_state_ == 0) {
      seam_face_ = 0;
      seam_corner_slot_ = 0;
      seam_attr_ = 0;
      seam_mode_ = 0;
      seam_state_ = 1;
      return 0;
    }
    if (seam_state_ == 1) {
      if (seam_face_ >= static_cast<uint32_t>(corner_table_->num_faces())) {
        DoneSeams();
        return 0;
      }
      const CornerIndex corner(3 * seam_face_);
      const CornerIndex corners[3] = {corner, corner_table_->Next(corner),
                                      corner_table_->Previous(corner)};
      const FaceIndex src_face_id = corner_table_->Face(corner);
      const CornerIndex opp = corner_table_->Opposite(corners[seam_corner_slot_]);
      bool need_bit = false;
      if (opp == kInvalidCornerIndex) {
        // Boundary edges are always attribute seams; no bit is decoded.
        for (int i = 0; i < num_attribute_data_; ++i) {
          seam_data_[i].seam_corners.push_back(
              corners[seam_corner_slot_].value());
        }
      } else if (corner_table_->Face(opp) >= src_face_id) {
        need_bit = true;
      }
      if (!need_bit) {
        ++seam_corner_slot_;
        if (seam_corner_slot_ == 3) {
          seam_corner_slot_ = 0;
          ++seam_face_;
          return 1;  // one processed face
        }
        return 0;
      }
      // Decode exactly one seam bit (1 unit).
      if (seam_decoders_[seam_attr_].DecodeNextBit()) {
        seam_data_[seam_attr_].seam_corners.push_back(
            corners[seam_corner_slot_].value());
      }
      ++c_seam_bits_;
      ++seam_attr_;
      if (seam_attr_ >= num_attribute_data_) {
        seam_attr_ = 0;
        ++seam_corner_slot_;
        if (seam_corner_slot_ == 3) {
          seam_corner_slot_ = 0;
          ++seam_face_;
        }
      }
      return 1;
    }
    return 0;
  }

  void DoneSeams() {
    symbol_buf_.EndBitDecoding();
    start_face_decoder_.EndDecoding();
    for (auto& d : seam_decoders_) d.EndDecoding();
    attr_conn_state_ = 0;
    attr_conn_index_ = 0;
    phase_ = Phase::kAttrConnectivity;
  }

  // -------------------------------------------------- attribute connectivity

  size_t StepAttrConnectivity(size_t /*max_units*/) {
    if (attr_conn_state_ == 0) {
      if (attr_conn_index_ >= static_cast<int>(seam_data_.size())) {
        pos_encoding_data_.Init(corner_table_->num_vertices());
        for (auto& sd : seam_data_) {
          int att_verts = sd.connectivity.num_vertices();
          if (att_verts < corner_table_->num_vertices()) {
            att_verts = corner_table_->num_vertices();
          }
          sd.encoding.Init(att_verts);
        }
        att_conns_.clear();
        for (auto& sd : seam_data_) {
          att_conns_.push_back(AttConn(&sd.connectivity));
        }
        point_map_state_ = 0;
        phase_ = Phase::kPointMapping;
        return 0;
      }
      seam_data_[attr_conn_index_].connectivity.InitEmpty(corner_table_.get());
      seam_add_index_ = 0;
      attr_conn_state_ = 1;
      return 0;
    }
    if (attr_conn_state_ == 1) {
      auto& sd = seam_data_[attr_conn_index_];
      if (seam_add_index_ < static_cast<int>(sd.seam_corners.size())) {
        sd.connectivity.AddSeamEdge(CornerIndex(sd.seam_corners[seam_add_index_]));
        ++seam_add_index_;
        ++c_traversed_;
        return 1;
      }
      sd.recompute_state = MeshAttributeCornerTable::IdentityRecomputeState();
      attr_conn_state_ = 2;
      return 0;
    }
    // attr_conn_state_ == 2
    auto& sd = seam_data_[attr_conn_index_];
    bool finished = false;
    if (!sd.connectivity.RecomputeVerticesIdentityStep(&sd.recompute_state,
                                                       &finished)) {
      Fail(Status::DRACO_ERROR, "Failed to recompute attribute vertices.");
      return 0;
    }
    ++c_traversed_;
    if (finished) {
      ++attr_conn_index_;
      attr_conn_state_ = 0;
    }
    return 1;
  }

  // ----------------------------------------------------------- point mapping

  size_t StepPointMapping(size_t /*max_units*/) {
    if (point_map_state_ == 0) {
      mesh_->SetNumFaces(corner_table_->num_faces());
      if (seam_data_.empty()) {
        point_map_state_ = 1;
        point_map_face_ = 0;
        return 0;
      }
      point_to_corner_map_.clear();
      corner_to_point_map_.assign(corner_table_->num_corners(), 0);
      point_map_vertex_ = 0;
      point_map_state_ = 3;
      return 0;
    }
    if (point_map_state_ == 1) {
      if (point_map_face_ >= static_cast<uint32_t>(mesh_->num_faces())) {
        mesh_->set_num_points(num_connectivity_verts_);
        phase_ = Phase::kAttrDecodersHeader;
        attribute_decoder_state_ = 0;
        return 0;
      }
      Mesh::Face face;
      const CornerIndex start_corner(3 * point_map_face_);
      for (int c = 0; c < 3; ++c) {
        const int32_t vert_id = corner_table_->Vertex(start_corner + c).value();
        face[c] = vert_id;
      }
      mesh_->SetFace(FaceIndex(point_map_face_), face);
      ++point_map_face_;
      ++c_traversed_;
      return 1;
    }
    if (point_map_state_ == 3) {
      if (point_map_vertex_ >= corner_table_->num_vertices()) {
        point_map_state_ = 4;
        point_map_face_ = 0;
        return 0;
      }
      DedupState& st = point_map_sub_;
      st.vertex = point_map_vertex_;
      st.c = corner_table_->LeftMostCorner(VertexIndex(point_map_vertex_));
      st.dedup_first = st.c;
      st.phase = 0;
      st.attr_index = 0;
      st.searching = false;
      ++point_map_vertex_;
      ++c_traversed_;
      if (st.c == kInvalidCornerIndex) {
        return 1;  // isolated vertex
      }
      point_map_state_ = 5;
      return 1;
    }
    if (point_map_state_ == 5) {
      return StepDedupVertex();
    }
    if (point_map_state_ == 4) {
      if (point_map_face_ >= static_cast<uint32_t>(mesh_->num_faces())) {
        mesh_->set_num_points(
            static_cast<uint32_t>(point_to_corner_map_.size()));
        phase_ = Phase::kAttrDecodersHeader;
        attribute_decoder_state_ = 0;
        return 0;
      }
      Mesh::Face face;
      for (int c = 0; c < 3; ++c) {
        face[c] = corner_to_point_map_[3 * point_map_face_ + c];
      }
      mesh_->SetFace(FaceIndex(point_map_face_), face);
      ++point_map_face_;
      ++c_traversed_;
      return 1;
    }
    return 0;
  }

  size_t StepDedupVertex() {
    DedupState& st = point_map_sub_;
    const int v = st.vertex;
    if (st.phase == 0) {
      if (is_vert_hole_[v]) {
        st.phase = 2;
      } else {
        st.attr_index = 0;
        st.phase = 1;
        st.searching = false;
      }
      return 0;
    }
    if (st.phase == 1) {
      // Find the first seam corner in the vertex ring.
      if (st.attr_index >= static_cast<int>(seam_data_.size())) {
        st.phase = 2;
        return 0;
      }
      auto& sd = seam_data_[st.attr_index];
      if (!st.searching) {
        if (!sd.connectivity.IsCornerOnSeam(st.c)) {
          ++st.attr_index;
          ++c_traversed_;
          return 1;
        }
        st.act_c = corner_table_->SwingRight(st.c);
        st.searching = true;
        ++c_traversed_;
        return 1;
      }
      const VertexIndex vert_id = sd.connectivity.Vertex(st.c);
      if (st.act_c == st.c) {
        st.searching = false;
        ++st.attr_index;
        return 0;
      }
      if (st.act_c == kInvalidCornerIndex) {
        Fail(Status::DRACO_ERROR, "Invalid seam vertex ring.");
        return 0;
      }
      ++c_traversed_;
      if (sd.connectivity.Vertex(st.act_c) != vert_id) {
        st.dedup_first = st.act_c;
        st.searching = false;
        st.phase = 2;
        return 1;
      }
      st.act_c = corner_table_->SwingRight(st.act_c);
      return 1;
    }
    if (st.phase == 2) {
      corner_to_point_map_[st.dedup_first.value()] =
          static_cast<uint32_t>(point_to_corner_map_.size());
      point_to_corner_map_.push_back(st.dedup_first.value());
      st.prev_c = st.dedup_first;
      st.c = corner_table_->SwingRight(st.dedup_first);
      st.phase = 3;
      ++c_traversed_;
      return 1;
    }
    // st.phase == 3: clockwise pass.
    if (st.c == kInvalidCornerIndex || st.c == st.dedup_first) {
      point_map_state_ = 3;
      return 0;
    }
    bool attribute_seam = false;
    for (auto& sd : seam_data_) {
      if (sd.connectivity.Vertex(st.c) != sd.connectivity.Vertex(st.prev_c)) {
        attribute_seam = true;
        break;
      }
    }
    if (attribute_seam) {
      corner_to_point_map_[st.c.value()] =
          static_cast<uint32_t>(point_to_corner_map_.size());
      point_to_corner_map_.push_back(st.c.value());
    } else {
      corner_to_point_map_[st.c.value()] =
          corner_to_point_map_[st.prev_c.value()];
    }
    st.prev_c = st.c;
    st.c = corner_table_->SwingRight(st.c);
    ++c_traversed_;
    return 1;
  }

  // --------------------------------------------------- attribute decoder hdr

  size_t StepAttrDecodersHeader(size_t /*max_units*/) {
    if (attribute_decoder_state_ == 0) {
      if (!main_buf_.Decode(&num_attribute_decoders_)) {
        Fail(Status::DRACO_ERROR, "Failed to decode attribute decoder count.");
        return 0;
      }
      groups_.clear();
      groups_.resize(num_attribute_decoders_);
      attribute_decoder_index_ = 0;
      pos_decoder_id_ = -1;
      attribute_decoder_state_ = 1;
      return 0;
    }
    if (attribute_decoder_state_ == 1) {
      if (attribute_decoder_index_ < num_attribute_decoders_) {
        int8_t att_data_id = 0;
        uint8_t decoder_type = 0;
        if (!main_buf_.Decode(&att_data_id) ||
            !main_buf_.Decode(&decoder_type)) {
          Fail(Status::DRACO_ERROR, "Failed to decode attribute decoder header.");
          return 0;
        }
        uint8_t traversal_method = MESH_TRAVERSAL_DEPTH_FIRST;
        if (!main_buf_.Decode(&traversal_method)) {
          Fail(Status::DRACO_ERROR, "Failed to decode traversal method.");
          return 0;
        }
        if (traversal_method >= NUM_TRAVERSAL_METHODS) {
          Fail(Status::DRACO_ERROR, "Invalid traversal method.");
          return 0;
        }
        if (decoder_type != MESH_VERTEX_ATTRIBUTE &&
            decoder_type != MESH_CORNER_ATTRIBUTE) {
          Fail(Status::DRACO_ERROR, "Invalid attribute decoder type.");
          return 0;
        }
        AttrGroup& g = groups_[attribute_decoder_index_];
        g.att_data_id = att_data_id;
        g.decoder_type = decoder_type;
        g.traversal_method = traversal_method;
        if (att_data_id >= 0) {
          if (att_data_id >= static_cast<int>(seam_data_.size())) {
            Fail(Status::DRACO_ERROR, "Invalid attribute data id.");
            return 0;
          }
          if (seam_data_[att_data_id].decoder_id >= 0) {
            Fail(Status::DRACO_ERROR, "Reused attribute data id.");
            return 0;
          }
          seam_data_[att_data_id].decoder_id = attribute_decoder_index_;
        } else {
          if (pos_decoder_id_ >= 0) {
            Fail(Status::DRACO_ERROR, "Reused position attribute data.");
            return 0;
          }
          pos_decoder_id_ = attribute_decoder_index_;
        }
        if (decoder_type == MESH_CORNER_ATTRIBUTE && att_data_id < 0) {
          Fail(Status::DRACO_ERROR, "Invalid per-corner position decoder.");
          return 0;
        }
        if (decoder_type == MESH_CORNER_ATTRIBUTE &&
            traversal_method != MESH_TRAVERSAL_DEPTH_FIRST) {
          Fail(Status::UNSUPPORTED_FEATURE,
               "Only depth-first per-corner traversal is supported.");
          return 0;
        }
        ++attribute_decoder_index_;
        return 0;
      }
      descriptor_group_ = 0;
      descriptor_state_ = 0;
      phase_ = Phase::kAttrDescriptors;
      return 0;
    }
    return 0;
  }

  // ---------------------------------------------------- attribute descriptors

  size_t StepAttrDescriptors(size_t /*max_units*/) {
    if (descriptor_state_ == 0) {
      if (descriptor_group_ >= static_cast<int>(groups_.size())) {
        if (!ValidateAttributes()) return 0;
        group_decode_state_ = 0;
        group_index_ = 0;
        phase_ = Phase::kGroupDecode;
        return 0;
      }
      uint32_t num_attributes = 0;
      if (!DecodeVarint<uint32_t>(&num_attributes, &main_buf_)) {
        Fail(Status::DRACO_ERROR, "Failed to decode attribute count.");
        return 0;
      }
      if (num_attributes == 0) {
        Fail(Status::DRACO_ERROR, "Invalid attribute count.");
        return 0;
      }
      if (num_attributes > 5 * main_buf_.remaining_size()) {
        Fail(Status::DRACO_ERROR, "Invalid attribute count.");
        return 0;
      }
      descriptor_num_attributes_ = num_attributes;
      descriptor_attr_ = 0;
      descriptor_state_ = 1;
      return 0;
    }
    if (descriptor_state_ == 1) {
      if (descriptor_attr_ < static_cast<int>(descriptor_num_attributes_)) {
        uint8_t att_type = 0, data_type = 0, num_components = 0, normalized = 0;
        if (!main_buf_.Decode(&att_type) || !main_buf_.Decode(&data_type) ||
            !main_buf_.Decode(&num_components) ||
            !main_buf_.Decode(&normalized)) {
          Fail(Status::DRACO_ERROR, "Failed to decode attribute descriptor.");
          return 0;
        }
        if (att_type >= GeometryAttribute::NAMED_ATTRIBUTES_COUNT) {
          Fail(Status::DRACO_ERROR, "Invalid attribute type.");
          return 0;
        }
        if (data_type == DT_INVALID || data_type >= DT_TYPES_COUNT) {
          Fail(Status::DRACO_ERROR, "Invalid attribute data type.");
          return 0;
        }
        if (num_components == 0) {
          Fail(Status::DRACO_ERROR, "Invalid attribute component count.");
          return 0;
        }
        uint32_t unique_id = 0;
        if (!DecodeVarint<uint32_t>(&unique_id, &main_buf_)) {
          Fail(Status::DRACO_ERROR, "Failed to decode attribute unique id.");
          return 0;
        }
        const DataType dt = static_cast<DataType>(data_type);
        GeometryAttribute ga;
        ga.Init(static_cast<GeometryAttribute::Type>(att_type), nullptr,
                num_components, dt, normalized > 0,
                DataTypeLength(dt) * num_components, 0);
        const int att_id = mesh_->AddAttribute(
            std::unique_ptr<PointAttribute>(new PointAttribute(ga)));
        mesh_->attribute(att_id)->set_unique_id(unique_id);
        AttrDecode ad;
        ad.point_att_id = att_id;
        ad.type = static_cast<GeometryAttribute::Type>(att_type);
        ad.num_components = num_components;
        ad.data_type = dt;
        ad.unique_id = unique_id;
        ad.normalized = normalized > 0;
        attrs_.push_back(std::move(ad));
        groups_[descriptor_group_].attr_indices.push_back(
            static_cast<int>(attrs_.size()) - 1);
        ++descriptor_attr_;
        return 0;
      }
      descriptor_attr_ = 0;
      descriptor_state_ = 2;
      return 0;
    }
    if (descriptor_state_ == 2) {
      if (descriptor_attr_ >= static_cast<int>(descriptor_num_attributes_)) {
        ++descriptor_group_;
        descriptor_state_ = 0;
        return 0;
      }
      uint8_t seq_type = 0;
      if (!main_buf_.Decode(&seq_type)) {
        Fail(Status::DRACO_ERROR, "Failed to decode sequential decoder type.");
        return 0;
      }
      AttrDecode& ad =
          attrs_[groups_[descriptor_group_].attr_indices[descriptor_attr_]];
      ad.seq_decoder_type = seq_type;
      ++descriptor_attr_;
      return 0;
    }
    return 0;
  }

  bool ValidateAttributes() {
    if (attrs_.empty()) {
      Fail(Status::DRACO_ERROR, "No attributes.");
      return false;
    }
    int positions = 0, uvs = 0;
    for (auto& ad : attrs_) {
      if (ad.normalized) {
        Fail(Status::UNSUPPORTED_FEATURE,
             "Normalized attributes are not supported.");
        return false;
      }
      if (ad.type == GeometryAttribute::POSITION) {
        if (ad.data_type != DT_FLOAT32 || ad.num_components != 3) {
          Fail(Status::UNSUPPORTED_FEATURE,
               "Only 3-component FLOAT32 positions are supported.");
          return false;
        }
        ++positions;
      } else if (ad.type == GeometryAttribute::TEX_COORD) {
        if (ad.data_type != DT_FLOAT32 || ad.num_components != 2) {
          Fail(Status::UNSUPPORTED_FEATURE,
               "Only 2-component FLOAT32 texture coordinates are supported.");
          return false;
        }
        ++uvs;
      } else {
        Fail(Status::UNSUPPORTED_FEATURE,
             "Only position and texture coordinate attributes are supported.");
        return false;
      }
      if (ad.seq_decoder_type != SEQUENTIAL_ATTRIBUTE_ENCODER_GENERIC &&
          ad.seq_decoder_type != SEQUENTIAL_ATTRIBUTE_ENCODER_QUANTIZATION) {
        Fail(Status::UNSUPPORTED_FEATURE,
             "Unsupported sequential attribute decoder.");
        return false;
      }
      ad.quantized =
          ad.seq_decoder_type == SEQUENTIAL_ATTRIBUTE_ENCODER_QUANTIZATION;
    }
    if (positions != 1 || uvs > 1) {
      Fail(Status::UNSUPPORTED_FEATURE, "Unsupported attribute set.");
      return false;
    }
    for (auto& g : groups_) {
      if (g.attr_indices.empty()) {
        Fail(Status::DRACO_ERROR, "Empty attribute decoder.");
        return false;
      }
      if (g.att_data_id >= 0) {
        bool has_position = false, has_uv = false;
        for (int idx : g.attr_indices) {
          if (attrs_[idx].type == GeometryAttribute::POSITION) {
            has_position = true;
          } else if (attrs_[idx].type == GeometryAttribute::TEX_COORD) {
            has_uv = true;
          }
        }
        if (has_position || !has_uv) {
          Fail(Status::UNSUPPORTED_FEATURE,
               "Unsupported attribute decoder grouping.");
          return false;
        }
      }
    }
    if (!seam_data_.empty() && pos_decoder_id_ < 0) {
      Fail(Status::DRACO_ERROR, "Missing position attribute decoder.");
      return false;
    }
    return true;
  }

  // -------------------------------------------------------------- groups

  size_t StepGroupDecode(size_t /*max_units*/) {
    if (group_decode_state_ == 0) {
      if (group_index_ >= static_cast<int>(groups_.size())) {
        phase_ = Phase::kFinished;
        return 0;
      }
      InitGroup();
      group_decode_state_ = 1;
      return 0;
    }
    return StepCurrentGroup();
  }

  void InitGroup() {
    AttrGroup& g = groups_[group_index_];
    GroupState gs;
    gs.group_index = group_index_;
    if (g.att_data_id < 0) {
      gs.conn = base_conn_.get();
      gs.enc = &pos_encoding_data_;
    } else {
      auto& sd = seam_data_[g.att_data_id];
      if (g.decoder_type == MESH_VERTEX_ATTRIBUTE) {
        sd.is_connectivity_used = false;
        gs.conn = base_conn_.get();
        gs.enc = &sd.encoding;
      } else {
        gs.conn = &att_conns_[g.att_data_id];
        gs.enc = &sd.encoding;
      }
    }
    gs.phase = kGroupSeqRun;
    gs.local = 0;
    gs.map_next_face = 0;
    gs.map_local = 0;
    SeqRunner& s = gs.seq;
    s.kind = g.traversal_method == MESH_TRAVERSAL_PREDICTION_DEGREE ? 1 : 0;
    s.conn = gs.conn;
    s.enc = gs.enc;
    s.num_faces = gs.conn->num_faces();
    s.face_visited.assign(s.num_faces, 0);
    s.vert_visited.assign(gs.conn->num_vertices(), 0);
    s.outer = 0;
    s.state = 0;
    s.corner = kInvalidCornerIndex;
    s.pred_degree.assign(gs.conn->num_vertices(), 0);
    s.done = false;
    s.traversed = &c_traversed_;
    group_state_ = gs;
  }

  size_t StepCurrentGroup() {
    GroupState& gs = group_state_;
    AttrGroup& g = groups_[gs.group_index];
    switch (gs.phase) {
      case kGroupSeqRun: {
        const size_t used = StepSequence();
        if (state_ != State::kWorking) return used;
        if (gs.seq.done) {
          group_point_ids_ = gs.seq.out;
          gs.phase = kGroupMap;
          gs.map_local = 0;
          gs.map_next_face = 0;
          for (int idx : g.attr_indices) {
            attrs_[idx].map_initialized = false;
          }
        }
        return used;
      }
      case kGroupMap: {
        if (gs.map_local >= static_cast<int>(g.attr_indices.size())) {
          gs.phase = kGroupPortable;
          gs.local = 0;
          InitializeAttrDecode(g.attr_indices[0], gs);
          return 0;
        }
        AttrDecode& ad = attrs_[g.attr_indices[gs.map_local]];
        PointAttribute* att = mesh_->attribute(ad.point_att_id);
        const size_t used = StepMapping(gs, att);
        return used;
      }
      case kGroupPortable: {
        if (gs.local >= static_cast<int>(g.attr_indices.size())) {
          gs.phase = kGroupData;
          gs.local = 0;
          return 0;
        }
        AttrDecode& ad = attrs_[g.attr_indices[gs.local]];
        const size_t used = StepPortable(ad, gs);
        if (state_ != State::kWorking) return used;
        if (AttrPortableDone(ad)) {
          ++gs.local;
          if (gs.local < static_cast<int>(g.attr_indices.size())) {
            InitializeAttrDecode(g.attr_indices[gs.local], gs);
          }
        }
        return used;
      }
      case kGroupData: {
        if (gs.local >= static_cast<int>(g.attr_indices.size())) {
          gs.phase = kGroupTransform;
          gs.local = 0;
          return 0;
        }
        AttrDecode& ad = attrs_[g.attr_indices[gs.local]];
        if (!ad.quantized) {
          ad.aux_done = false;
          ++gs.local;
          return 0;
        }
        if (!StepQuantData(ad)) return 0;
        ++gs.local;
        return 0;
      }
      case kGroupTransform: {
        if (gs.local >= static_cast<int>(g.attr_indices.size())) {
          gs.phase = kGroupDone;
          ++group_index_;
          group_decode_state_ = 0;
          return 0;
        }
        AttrDecode& ad = attrs_[g.attr_indices[gs.local]];
        const size_t used = StepTransform(ad);
        if (state_ != State::kWorking) return used;
        if (ad.aux_done) ++gs.local;
        return used;
      }
      default:
        ++group_index_;
        group_decode_state_ = 0;
        return 0;
    }
  }

  void InitializeAttrDecode(int attr_index, GroupState& gs) {
    AttrDecode& ad = attrs_[attr_index];
    ad.entries = static_cast<uint32_t>(group_point_ids_.size());
    ad.num_values = ad.entries * ad.num_components;
    ad.state = 0;
    ad.value_id = 0;
    ad.pending_components = 0;
    ad.pending_bits = 0;
    ad.sym.reset();
    ad.pdata = nullptr;
    ad.portable.reset();
    ad.portable_pos_ = nullptr;
    ad.copy_next = 0;
    ad.mapping_next = 0;
    ad.dequant_next = 0;
    ad.map_src = nullptr;
    ad.map_next = 0;
    ad.map_size = 0;
    ad.map_initialized = false;
    ad.has_quant = false;
    ad.aux_done = false;
    ad.copying_skip = false;
    ad.skip_map.clear();
    ad.entropy_raw = false;
    ad.scheme = 0;
    ad.bits_active = false;
    ad.pred = Predictor();
    ad.pred.num_components = ad.num_components;
    // Mesh prediction schemes read the same connectivity and encoding order
    // that the attribute decoder used for its traversal.
    ad.pred.conn = const_cast<MeshConn*>(gs.conn);
    ad.pred.enc = gs.enc;
  }

  bool AttrPortableDone(const AttrDecode& ad) const {
    return ad.state >= (ad.quantized ? 100 : 50);
  }

  // ------------------------------------------------------- sequence runners

  size_t StepSequence() {
    SeqRunner& s = group_state_.seq;
    if (s.done) return 0;
    if (s.kind == 0) return StepSequenceDfs();
    return StepSequencePd();
  }

  size_t StepSequenceDfs() {
    SeqRunner& s = group_state_.seq;
    if (s.state == 0) {
      if (s.outer >= s.num_faces) {
        s.done = true;
        return 0;
      }
      s.corner = CornerIndex(3 * s.outer);
      ++s.outer;
      if (s.IsFaceVisited(FaceIndex(s.corner.value() / 3))) {
        return 1;
      }
      s.stack.clear();
      s.stack.push_back(s.corner);
      const VertexIndex next_vert = s.conn->Vertex(s.conn->Next(s.corner));
      const VertexIndex prev_vert = s.conn->Vertex(s.conn->Previous(s.corner));
      if (next_vert == kInvalidVertexIndex ||
          prev_vert == kInvalidVertexIndex) {
        Fail(Status::DRACO_ERROR, "Invalid face in attribute traversal.");
        return 0;
      }
      s.state = 1;
      return 1;
    }
    if (s.state == 1) {
      const VertexIndex next_vert = s.conn->Vertex(s.conn->Next(s.corner));
      if (!s.IsVertVisited(next_vert)) {
        s.vert_visited[next_vert.value()] = 1;
        s.NewVertex(mesh_.get(), next_vert, s.conn->Next(s.corner));
      }
      s.state = 2;
      return 1;
    }
    if (s.state == 2) {
      const VertexIndex prev_vert = s.conn->Vertex(s.conn->Previous(s.corner));
      if (!s.IsVertVisited(prev_vert)) {
        s.vert_visited[prev_vert.value()] = 1;
        s.NewVertex(mesh_.get(), prev_vert, s.conn->Previous(s.corner));
      }
      s.state = 3;
      return 1;
    }
    if (s.state == 3) {
      if (s.stack.empty()) {
        s.state = 0;
        return 0;
      }
      s.corner = s.stack.back();
      if (s.corner == kInvalidCornerIndex ||
          s.IsFaceVisited(FaceIndex(s.corner.value() / 3))) {
        s.stack.pop_back();
        return 1;
      }
      s.face = FaceIndex(s.corner.value() / 3);
      s.state = 4;
      return 0;
    }
    // s.state == 4: one visited face per unit.
    s.face_visited[s.face.value()] = 1;
    ++c_traversed_;
    const VertexIndex vert_id = s.conn->Vertex(s.corner);
    if (vert_id == kInvalidVertexIndex) {
      Fail(Status::DRACO_ERROR, "Invalid vertex in attribute traversal.");
      return 0;
    }
    bool advanced = false;
    if (!s.IsVertVisited(vert_id)) {
      const bool on_boundary = s.conn->IsOnBoundary(vert_id);
      s.vert_visited[vert_id.value()] = 1;
      s.NewVertex(mesh_.get(), vert_id, s.corner);
      if (!on_boundary) {
        s.corner = s.conn->GetRightCorner(s.corner);
        s.face = FaceIndex(s.corner.value() / 3);
        advanced = true;
      }
    }
    if (!advanced) {
      const CornerIndex right = s.conn->GetRightCorner(s.corner);
      const CornerIndex left = s.conn->GetLeftCorner(s.corner);
      const FaceIndex rface(right == kInvalidCornerIndex
                                ? kInvalidFaceIndex
                                : FaceIndex(right.value() / 3));
      const FaceIndex lface(left == kInvalidCornerIndex
                                ? kInvalidFaceIndex
                                : FaceIndex(left.value() / 3));
      if (s.IsFaceVisited(rface)) {
        if (s.IsFaceVisited(lface)) {
          s.stack.pop_back();
          s.state = 3;
        } else {
          s.corner = left;
          s.face = lface;
        }
      } else {
        if (s.IsFaceVisited(lface)) {
          s.corner = right;
          s.face = rface;
        } else {
          s.stack.back() = left;
          s.stack.push_back(right);
          s.state = 3;
        }
      }
    }
    return 1;
  }

  size_t StepSequencePd() {
    SeqRunner& s = group_state_.seq;
    if (s.state == 0) {
      if (s.outer >= s.num_faces) {
        s.done = true;
        return 0;
      }
      s.corner = CornerIndex(3 * s.outer);
      ++s.outer;
      if (s.IsFaceVisited(FaceIndex(s.corner.value() / 3))) {
        return 1;
      }
      for (int i = 0; i < 3; ++i) s.pd_stack[i].clear();
      s.pd_stack[0].push_back(s.corner);
      s.pd_best = 0;
      s.state = 1;
      return 1;
    }
    if (s.state >= 1 && s.state <= 3) {
      CornerIndex target;
      if (s.state == 1) {
        target = s.conn->Next(s.corner);
      } else if (s.state == 2) {
        target = s.conn->Previous(s.corner);
      } else {
        target = s.corner;
      }
      const VertexIndex v = s.conn->Vertex(target);
      if (!s.IsVertVisited(v)) {
        s.vert_visited[v.value()] = 1;
        s.NewVertex(mesh_.get(), v, target);
      }
      ++s.state;
      if (s.state == 4) s.state = 5;
      return 1;
    }
    if (s.state == 5) {
      CornerIndex next = kInvalidCornerIndex;
      for (int i = s.pd_best; i < 3; ++i) {
        if (!s.pd_stack[i].empty()) {
          next = s.pd_stack[i].back();
          s.pd_stack[i].pop_back();
          s.pd_best = i;
          break;
        }
      }
      if (next == kInvalidCornerIndex) {
        s.state = 0;
        return 0;
      }
      s.corner = next;
      s.state = 6;
      return 0;
    }
    if (s.state == 6) {
      const FaceIndex face_id(s.corner.value() / 3);
      if (s.IsFaceVisited(face_id)) {
        s.state = 5;
        return 1;
      }
      s.face = face_id;
      s.state = 7;
      return 0;
    }
    // s.state == 7: one visited face per unit.
    s.face = FaceIndex(s.corner.value() / 3);
    s.face_visited[s.face.value()] = 1;
    ++c_traversed_;
    const VertexIndex vert_id = s.conn->Vertex(s.corner);
    if (!s.IsVertVisited(vert_id)) {
      s.vert_visited[vert_id.value()] = 1;
      s.NewVertex(mesh_.get(), vert_id, s.corner);
    }
    const CornerIndex right = s.conn->GetRightCorner(s.corner);
    const CornerIndex left = s.conn->GetLeftCorner(s.corner);
    const FaceIndex rface(right == kInvalidCornerIndex
                              ? kInvalidFaceIndex
                              : FaceIndex(right.value() / 3));
    const FaceIndex lface(left == kInvalidCornerIndex
                              ? kInvalidFaceIndex
                              : FaceIndex(left.value() / 3));
    const bool rvisited = s.IsFaceVisited(rface);
    const bool lvisited = s.IsFaceVisited(lface);
    if (!lvisited) {
      const int priority = ComputePdPriority(s, left);
      if (rvisited && priority <= s.pd_best) {
        s.corner = left;
        return 1;
      }
      AddPdCorner(s, left, priority);
    }
    if (!rvisited) {
      const int priority = ComputePdPriority(s, right);
      if (priority <= s.pd_best) {
        s.corner = right;
        return 1;
      }
      AddPdCorner(s, right, priority);
    }
    s.state = 5;
    return 1;
  }

  int ComputePdPriority(SeqRunner& s, CornerIndex c) {
    const VertexIndex v_tip = s.conn->Vertex(c);
    int priority = 0;
    if (!s.IsVertVisited(v_tip)) {
      const int degree = ++s.pred_degree[v_tip.value()];
      priority = (degree > 1 ? 1 : 2);
    }
    if (priority >= 3) priority = 2;
    return priority;
  }
  void AddPdCorner(SeqRunner& s, CornerIndex c, int priority) {
    s.pd_stack[priority].push_back(c);
    if (priority < s.pd_best) s.pd_best = priority;
  }

  // --------------------------------------------------------- attribute map

  size_t StepMapping(GroupState& gs, PointAttribute* att) {
    const MeshConn* conn = gs.conn;
    const MeshAttributeIndicesEncodingData* enc = gs.enc;
    AttrDecode& ad = attrs_[groups_[gs.group_index].attr_indices[gs.map_local]];
    if (!ad.map_initialized) {
      att->SetExplicitMapping(mesh_->num_points());
      ad.map_initialized = true;
    }
    const uint32_t num_faces = mesh_->num_faces();
    if (gs.map_next_face >= num_faces) {
      ++gs.map_local;
      gs.map_next_face = 0;
      return 0;
    }
    const auto& face = mesh_->face(FaceIndex(gs.map_next_face));
    for (int p = 0; p < 3; ++p) {
      const PointIndex point_id = face[p];
      const VertexIndex vert_id =
          conn->Vertex(CornerIndex(3 * gs.map_next_face + p));
      if (vert_id == kInvalidVertexIndex) {
        Fail(Status::DRACO_ERROR, "Invalid vertex during point mapping.");
        return 0;
      }
      const int32_t mapped = enc->vertex_to_encoded_attribute_value_index_map
                                 [vert_id.value()];
      if (mapped < 0 || static_cast<uint32_t>(mapped) >= group_point_ids_.size()) {
        Fail(Status::DRACO_ERROR, "Invalid attribute value mapping.");
        return 0;
      }
      att->SetPointMapEntry(point_id, AttributeValueIndex(mapped));
    }
    ++gs.map_next_face;
    ++c_traversed_;
    return 1;
  }

  // ------------------------------------------------------- portable decode

  size_t StepPortable(AttrDecode& ad, GroupState& /*gs*/) {
    if (!ad.quantized) return StepGenericFloat(ad);
    return StepQuantizedPortable(ad);
  }

  size_t StepGenericFloat(AttrDecode& ad) {
    PointAttribute* out = mesh_->attribute(ad.point_att_id);
    if (ad.state == 0) {
      if (!out->Reset(group_point_ids_.size())) {
        Fail(Status::DRACO_ERROR, "Failed to allocate attribute.");
        return 0;
      }
      ad.state = 1;
      ad.copy_next = 0;
      return 0;
    }
    // ad.state == 1: copy raw values one vector per unit.
    if (ad.copy_next >= group_point_ids_.size()) {
      ad.state = 50;
      return 0;
    }
    const int entry_size = static_cast<int>(out->byte_stride());
    if (!main_buf_.Decode(out->buffer()->data() +
                              static_cast<int64_t>(ad.copy_next) * entry_size,
                          entry_size)) {
      Fail(Status::DRACO_ERROR, "Failed to decode attribute value.");
      return 0;
    }
    ++ad.copy_next;
    return 1;
  }

  size_t StepQuantizedPortable(AttrDecode& ad) {
    PointAttribute* out = mesh_->attribute(ad.point_att_id);
    switch (ad.state) {
      case 0: {
        int8_t method = 0;
        if (!main_buf_.Decode(&method)) {
          Fail(Status::DRACO_ERROR, "Failed to decode prediction method.");
          return 0;
        }
        if (method < PREDICTION_NONE || method >= NUM_PREDICTION_SCHEMES) {
          Fail(Status::DRACO_ERROR, "Invalid prediction method.");
          return 0;
        }
        ad.pred.method = method;
        if (method != PREDICTION_NONE) {
          int8_t transform = 0;
          if (!main_buf_.Decode(&transform)) {
            Fail(Status::DRACO_ERROR, "Failed to decode prediction transform.");
            return 0;
          }
          if (transform < PREDICTION_TRANSFORM_NONE ||
              transform >= NUM_PREDICTION_SCHEME_TRANSFORM_TYPES) {
            Fail(Status::DRACO_ERROR, "Invalid prediction transform.");
            return 0;
          }
          if (transform != PREDICTION_TRANSFORM_WRAP) {
            Fail(Status::UNSUPPORTED_FEATURE,
                 "Only the wrap prediction transform is supported.");
            return 0;
          }
          if (!ConfigurePredictor(ad)) return 0;
        }
        ad.state = 1;
        return 0;
      }
      case 1: {
        // Optional parent mapping copy for the portable UV predictor.
        if (ad.map_src == nullptr) {
          ad.state = 2;
          return 0;
        }
        if (!ad.map_initialized) {
          ad.map_size = static_cast<uint32_t>(
              ad.map_src->is_mapping_identity() ? mesh_->num_points()
                                                : ad.map_src->indices_map_size());
          PointAttribute* portable =
              const_cast<PointAttribute*>(ad.portable_pos_);
          portable->SetExplicitMapping(ad.map_size);
          ad.map_initialized = true;
          ad.map_next = 0;
        }
        if (ad.map_next < ad.map_size) {
          PointAttribute* portable =
              const_cast<PointAttribute*>(ad.portable_pos_);
          portable->SetPointMapEntry(
              PointIndex(ad.map_next),
              ad.map_src->mapped_index(PointIndex(ad.map_next)));
          ++ad.map_next;
          ++c_traversed_;
          return 1;
        }
        ad.map_src = nullptr;
        ad.state = 2;
        return 0;
      }
      case 2: {
        if (!out->Reset(group_point_ids_.size())) {
          Fail(Status::DRACO_ERROR, "Failed to allocate attribute.");
          return 0;
        }
        PreparePortable(ad);
        ad.state = 3;
        return 0;
      }
      case 3: {
        uint8_t compressed = 0;
        if (!main_buf_.Decode(&compressed)) {
          Fail(Status::DRACO_ERROR, "Failed to decode entropy flag.");
          return 0;
        }
        if (compressed == 0) {
          uint8_t num_bytes = 0;
          if (!main_buf_.Decode(&num_bytes)) {
            Fail(Status::DRACO_ERROR, "Failed to decode value size.");
            return 0;
          }
          ad.entropy_raw = true;
          ad.raw_num_bytes = num_bytes;
          ad.value_id = 0;
          ad.state = 9;
          return 0;
        }
        uint8_t scheme = 0;
        if (!main_buf_.Decode(&scheme)) {
          Fail(Status::DRACO_ERROR, "Failed to decode entropy scheme.");
          return 0;
        }
        if (ad.num_values == 0) {
          ad.state = 10;
          return 0;
        }
        if (scheme == SYMBOL_CODING_TAGGED) {
          ad.scheme = 1;
          ad.sym.reset(new SymDecoder<5>());
          if (!ad.sym->ReadHeader(&main_buf_)) {
            Fail(Status::DRACO_ERROR, "Failed to decode symbol header.");
            return 0;
          }
        } else if (scheme == SYMBOL_CODING_RAW) {
          ad.scheme = 2;
          uint8_t max_bit_length = 0;
          if (!main_buf_.Decode(&max_bit_length)) {
            Fail(Status::DRACO_ERROR, "Failed to decode bit length.");
            return 0;
          }
          ad.sym = CreateRawSymDecoder(max_bit_length);
          if (!ad.sym) {
            Fail(Status::DRACO_ERROR, "Invalid bit length.");
            return 0;
          }
          if (!ad.sym->ReadHeader(&main_buf_)) {
            Fail(Status::DRACO_ERROR, "Failed to decode symbol header.");
            return 0;
          }
        } else {
          Fail(Status::DRACO_ERROR, "Invalid entropy scheme.");
          return 0;
        }
        ad.state = 4;
        return 0;
      }
      case 4: {
        bool done = false, err = false;
        const size_t used = ad.sym->TableStep(1, &main_buf_, &done, &err);
        if (err) {
          Fail(Status::DRACO_ERROR, "Failed to decode probability table.");
          return 0;
        }
        if (done) ad.state = 5;
        return used;
      }
      case 5: {
        if (!ad.sym->Start(&main_buf_)) {
          Fail(Status::DRACO_ERROR, "Failed to start entropy decoder.");
          return 0;
        }
        if (ad.scheme == 1) {
          main_buf_.StartBitDecoding(false, nullptr);
          ad.bits_active = true;
        }
        ad.value_id = 0;
        ad.pending_components = 0;
        ad.state = 6;
        return 0;
      }
      case 6: {
        if (ad.value_id >= ad.num_values) {
          if (ad.bits_active) {
            main_buf_.EndBitDecoding();
            ad.bits_active = false;
          }
          if (ad.scheme == 1) ad.sym->End();
          ad.value_id = 0;  // restart for sign conversion
          ad.state = 10;
          return 0;
        }
        if (ad.scheme == 1) {
          if (ad.pending_components > 0) {
            uint32_t val = 0;
            main_buf_.DecodeLeastSignificantBits32(ad.pending_bits, &val);
            ad.pdata[ad.value_id++] = static_cast<int32_t>(val);
            --ad.pending_components;
            ++c_entropy_residuals_;
            return 1;
          }
          ad.pending_bits = ad.sym->Decode();
          ad.pending_components = ad.num_components;
          return 1;  // one unit per tag
        }
        const uint32_t val = ad.sym->Decode();
        ad.pdata[ad.value_id++] = static_cast<int32_t>(val);
        ++c_entropy_residuals_;
        return 1;
      }
      case 9: {
        if (ad.value_id >= ad.num_values) {
          ad.value_id = 0;  // restart for sign conversion
          ad.state = 10;
          return 0;
        }
        uint32_t v = 0;
        if (!main_buf_.Decode(&v, ad.raw_num_bytes)) {
          Fail(Status::DRACO_ERROR, "Failed to decode integer value.");
          return 0;
        }
        ad.pdata[ad.value_id++] = static_cast<int32_t>(v);
        ++c_entropy_residuals_;
        return 1;
      }
      case 10: {
        if (ad.value_id < ad.num_values) {
          uint32_t tmp;
          std::memcpy(&tmp, &ad.pdata[ad.value_id], sizeof(uint32_t));
          ad.pdata[ad.value_id] =
              ConvertSymbolToSignedInt<uint32_t>(tmp);
          ++ad.value_id;
          return 1;
        }
        ad.value_id = 0;
        ad.state = 11;
        return 0;
      }
      case 11: {
        if (ad.pred.method == PREDICTION_NONE) {
          ad.state = 100;
          return 0;
        }
        if (ad.pred.method == MESH_PREDICTION_TEX_COORDS_PORTABLE &&
            !ad.pred.orient_done) {
          if (ad.pred.sub == 0) {
            int32_t num_orientations = 0;
            if (!main_buf_.Decode(&num_orientations) || num_orientations < 0) {
              Fail(Status::DRACO_ERROR, "Failed to decode orientations.");
              return 0;
            }
            if (num_orientations > static_cast<int32_t>(ad.num_values)) {
              Fail(Status::DRACO_ERROR, "Too many orientations.");
              return 0;
            }
            ad.pred.num_orientations = num_orientations;
            ad.pred.orientations.assign(num_orientations, 1);
            ad.pred.orient_next = 0;
            ad.pred.last_orientation = true;
            if (!ad.pred.orient_decoder.StartDecoding(&main_buf_)) {
              Fail(Status::DRACO_ERROR, "Failed to start orientation decoder.");
              return 0;
            }
            ad.pred.sub = 1;
            return 0;
          }
          if (ad.pred.orient_next < ad.pred.num_orientations) {
            if (!ad.pred.orient_decoder.DecodeNextBit()) {
              ad.pred.last_orientation = !ad.pred.last_orientation;
            }
            ad.pred.orientations[ad.pred.orient_next] =
                ad.pred.last_orientation ? 1 : 0;
            ++ad.pred.orient_next;
            ++c_direction_bits_;
            return 1;  // one direction bit
          }
          ad.pred.orient_decoder.EndDecoding();
          ad.pred.orient_done = true;
          ad.pred.sub = 0;
          return 0;
        }
        if (!ad.pred.transform.set) {
          int32_t mn = 0, mx = 0;
          if (!main_buf_.Decode(&mn) || !main_buf_.Decode(&mx)) {
            Fail(Status::DRACO_ERROR, "Failed to decode prediction bounds.");
            return 0;
          }
          if (!ad.pred.transform.SetBounds(mn, mx)) {
            Fail(Status::DRACO_ERROR, "Invalid prediction bounds.");
            return 0;
          }
          return 0;
        }
        ad.value_id = 0;
        ad.state = 20;
        return 0;
      }
      case 20: {
        if (ad.value_id >= ad.entries) {
          ad.state = 100;
          return 0;
        }
        if (!PredictOne(ad)) return 0;
        return 1;  // one reconstructed value vector
      }
      default:
        return 0;
    }
  }

  bool ConfigurePredictor(AttrDecode& ad) {
    const int method = ad.pred.method;
    if (method == PREDICTION_DIFFERENCE ||
        method == MESH_PREDICTION_PARALLELOGRAM) {
      return true;
    }
    if (method != MESH_PREDICTION_TEX_COORDS_PORTABLE) {
      Fail(Status::UNSUPPORTED_FEATURE, "Unsupported prediction method.");
      return false;
    }
    if (ad.type != GeometryAttribute::TEX_COORD || ad.num_components != 2) {
      Fail(Status::UNSUPPORTED_FEATURE, "Portable UV prediction not valid.");
      return false;
    }
    const int pos_id = mesh_->GetNamedAttributeId(GeometryAttribute::POSITION);
    if (pos_id < 0) {
      Fail(Status::DRACO_ERROR, "Missing position attribute.");
      return false;
    }
    const PointAttribute* portable_pos = FindPortableAttribute(pos_id);
    if (portable_pos == nullptr) {
      Fail(Status::DRACO_ERROR, "Missing portable position attribute.");
      return false;
    }
    const PointAttribute* final_pos = mesh_->attribute(pos_id);
    if (!final_pos->is_mapping_identity() &&
        portable_pos->is_mapping_identity()) {
      ad.map_src = final_pos;
    }
    ad.portable_pos_ = portable_pos;
    ad.pred.pos_portable = portable_pos;
    ad.pred.entry_to_point = &group_point_ids_;
    return true;
  }

  const PointAttribute* FindPortableAttribute(int point_att_id) const {
    for (const auto& ad : attrs_) {
      if (ad.point_att_id == point_att_id && ad.portable) {
        return ad.portable.get();
      }
    }
    return nullptr;
  }

  void PreparePortable(AttrDecode& ad) {
    GeometryAttribute ga;
    ga.Init(ad.type, nullptr, ad.num_components, DT_INT32, false,
            ad.num_components * DataTypeLength(DT_INT32), 0);
    ad.portable.reset(new PointAttribute(ga));
    ad.portable->SetIdentityMapping();
    ad.portable->Reset(group_point_ids_.size());
    ad.portable->set_unique_id(ad.unique_id);
    ad.pdata = reinterpret_cast<int32_t*>(
        ad.portable->GetAddress(AttributeValueIndex(0)));
  }

  bool PredictOne(AttrDecode& ad) {
    const int nc = ad.num_components;
    const uint32_t p = ad.value_id;
    int32_t predicted[3] = {0, 0, 0};
    bool have_prediction = false;
    if (ad.pred.method == PREDICTION_DIFFERENCE) {
      if (p > 0) {
        std::memcpy(predicted, ad.pdata + (p - 1) * nc, sizeof(int32_t) * nc);
        have_prediction = true;
      }
    } else if (ad.pred.method == MESH_PREDICTION_PARALLELOGRAM) {
      if (p > 0) {
        have_prediction = ComputeParallelogram(ad, p, predicted);
        if (!have_prediction) {
          std::memcpy(predicted, ad.pdata + (p - 1) * nc,
                      sizeof(int32_t) * nc);
          have_prediction = true;
        }
      }
    } else if (ad.pred.method == MESH_PREDICTION_TEX_COORDS_PORTABLE) {
      if (!ComputePortableUv(ad, p, predicted)) {
        Fail(Status::DRACO_ERROR, "Failed to compute UV prediction.");
        return false;
      }
      have_prediction = true;
    }
    if (!have_prediction) std::memset(predicted, 0, sizeof(predicted));
    ad.pred.transform.Apply(predicted, ad.pdata + p * nc, ad.pdata + p * nc, nc);
    ++ad.value_id;
    ++c_predicted_;
    return true;
  }

  bool ComputeParallelogram(AttrDecode& ad, uint32_t p, int32_t* out) const {
    const MeshConn* table = ad.pred.conn;
    const auto* corner_map =
        &ad.pred.enc->encoded_attribute_value_index_to_corner_map;
    const auto& vmap = ad.pred.enc->vertex_to_encoded_attribute_value_index_map;
    if (p >= corner_map->size()) return false;
    const CornerIndex ci = corner_map->at(p);
    const CornerIndex oci = table->Opposite(ci);
    if (oci == kInvalidCornerIndex) return false;
    const int opp_entry = vmap[table->Vertex(oci).value()];
    const int next_entry = vmap[table->Vertex(table->Next(oci)).value()];
    const int prev_entry = vmap[table->Vertex(table->Previous(oci)).value()];
    if (opp_entry < 0 || next_entry < 0 || prev_entry < 0) return false;
    if (static_cast<uint32_t>(opp_entry) < p &&
        static_cast<uint32_t>(next_entry) < p &&
        static_cast<uint32_t>(prev_entry) < p) {
      const int nc = ad.num_components;
      for (int c = 0; c < nc; ++c) {
        const int64_t result =
            static_cast<int64_t>(ad.pdata[next_entry * nc + c]) +
            static_cast<int64_t>(ad.pdata[prev_entry * nc + c]) -
            static_cast<int64_t>(ad.pdata[opp_entry * nc + c]);
        out[c] = static_cast<int32_t>(result);
      }
      return true;
    }
    return false;
  }

  bool ComputePortableUv(AttrDecode& ad, uint32_t p, int32_t* out) const {
    const MeshConn* table = ad.pred.conn;
    const auto* corner_map =
        &ad.pred.enc->encoded_attribute_value_index_to_corner_map;
    const auto& vmap = ad.pred.enc->vertex_to_encoded_attribute_value_index_map;
    if (p >= corner_map->size()) return false;
    const CornerIndex corner_id = corner_map->at(p);
    const int next_vert = table->Vertex(table->Next(corner_id)).value();
    const int prev_vert = table->Vertex(table->Previous(corner_id)).value();
    const int next_data = vmap[next_vert];
    const int prev_data = vmap[prev_vert];
    const int nc = 2;
    if (prev_data >= 0 && next_data >= 0 &&
        static_cast<uint32_t>(prev_data) < p &&
        static_cast<uint32_t>(next_data) < p) {
      const int64_t n_uv[2] = {ad.pdata[next_data * nc],
                               ad.pdata[next_data * nc + 1]};
      const int64_t p_uv[2] = {ad.pdata[prev_data * nc],
                               ad.pdata[prev_data * nc + 1]};
      if (p_uv[0] == n_uv[0] && p_uv[1] == n_uv[1]) {
        out[0] = static_cast<int32_t>(p_uv[0]);
        out[1] = static_cast<int32_t>(p_uv[1]);
        return true;
      }
      int64_t tip_pos[3], next_pos[3], prev_pos[3];
      if (!GetPosition(ad, static_cast<int>(p), tip_pos) ||
          !GetPosition(ad, next_data, next_pos) ||
          !GetPosition(ad, prev_data, prev_pos)) {
        return false;
      }
      const int64_t pn[3] = {prev_pos[0] - next_pos[0],
                             prev_pos[1] - next_pos[1],
                             prev_pos[2] - next_pos[2]};
      const uint64_t pn_norm2_squared =
          static_cast<uint64_t>(pn[0] * pn[0] + pn[1] * pn[1] + pn[2] * pn[2]);
      if (pn_norm2_squared != 0) {
        const int64_t cn[3] = {tip_pos[0] - next_pos[0],
                               tip_pos[1] - next_pos[1],
                               tip_pos[2] - next_pos[2]};
        const int64_t cn_dot_pn =
            pn[0] * cn[0] + pn[1] * cn[1] + pn[2] * cn[2];
        const int64_t pn_uv[2] = {p_uv[0] - n_uv[0], p_uv[1] - n_uv[1]};
        const int64_t n_uv_absmax =
            std::max(std::abs(n_uv[0]), std::abs(n_uv[1]));
        if (n_uv_absmax < 0 ||
            static_cast<uint64_t>(n_uv_absmax) >
                std::numeric_limits<int64_t>::max() / pn_norm2_squared) {
          return false;
        }
        const int64_t pn_uv_absmax =
            std::max(std::abs(pn_uv[0]), std::abs(pn_uv[1]));
        if (pn_uv_absmax <= 0) {
          // Degenerate UV: dividing by zero is not meaningful; mirror the
          // reference behavior which only guards against positive overflow.
        }
        if (pn_uv_absmax > 0 &&
            std::abs(cn_dot_pn) >
                std::numeric_limits<int64_t>::max() / pn_uv_absmax) {
          return false;
        }
        const uint64_t x_uv0 =
            static_cast<uint64_t>(n_uv[0]) * pn_norm2_squared +
            static_cast<uint64_t>(pn_uv[0]) *
                static_cast<uint64_t>(cn_dot_pn);
        const uint64_t x_uv1 =
            static_cast<uint64_t>(n_uv[1]) * pn_norm2_squared +
            static_cast<uint64_t>(pn_uv[1]) *
                static_cast<uint64_t>(cn_dot_pn);
        const int64_t pn_absmax =
            std::max(std::max(std::abs(pn[0]), std::abs(pn[1])),
                     std::abs(pn[2]));
        if (pn_absmax > 0 &&
            std::abs(cn_dot_pn) >
                std::numeric_limits<int64_t>::max() / pn_absmax) {
          return false;
        }
        const int64_t pn_sq = static_cast<int64_t>(pn_norm2_squared);
        const int64_t x_pos[3] = {
            next_pos[0] + (cn_dot_pn * pn[0]) / pn_sq,
            next_pos[1] + (cn_dot_pn * pn[1]) / pn_sq,
            next_pos[2] + (cn_dot_pn * pn[2]) / pn_sq};
        const int64_t cx[3] = {tip_pos[0] - x_pos[0], tip_pos[1] - x_pos[1],
                               tip_pos[2] - x_pos[2]};
        const uint64_t cx_norm2_squared = static_cast<uint64_t>(
            cx[0] * cx[0] + cx[1] * cx[1] + cx[2] * cx[2]);
        const uint64_t norm_squared =
            IntSqrt(cx_norm2_squared * pn_norm2_squared);
        const int64_t cx_uv[2] = {
            pn_uv[1] * static_cast<int64_t>(norm_squared),
            -pn_uv[0] * static_cast<int64_t>(norm_squared)};
        if (ad.pred.orientations.empty()) return false;
        const bool orientation = ad.pred.orientations.back() != 0;
        ad.pred.orientations.pop_back();
        const uint64_t c0 = static_cast<uint64_t>(cx_uv[0]);
        const uint64_t c1 = static_cast<uint64_t>(cx_uv[1]);
        const uint64_t pred0 = orientation ? x_uv0 + c0 : x_uv0 - c0;
        const uint64_t pred1 = orientation ? x_uv1 + c1 : x_uv1 - c1;
        const int64_t pn_sq_signed = static_cast<int64_t>(pn_norm2_squared);
        out[0] = static_cast<int32_t>(
            static_cast<int64_t>(pred0) / pn_sq_signed);
        out[1] = static_cast<int32_t>(
            static_cast<int64_t>(pred1) / pn_sq_signed);
        return true;
      }
    }
    int data_offset = 0;
    bool use = false;
    if (prev_data >= 0 && static_cast<uint32_t>(prev_data) < p) {
      data_offset = prev_data * nc;
      use = true;
    }
    if (next_data >= 0 && static_cast<uint32_t>(next_data) < p) {
      data_offset = next_data * nc;
      use = true;
    } else if (!use && p > 0) {
      data_offset = static_cast<int>((p - 1) * nc);
      use = true;
    }
    if (!use) {
      out[0] = 0;
      out[1] = 0;
      return true;
    }
    out[0] = ad.pdata[data_offset];
    out[1] = ad.pdata[data_offset + 1];
    return true;
  }

  bool GetPosition(const AttrDecode& ad, int entry, int64_t* out) const {
    if (ad.pred.entry_to_point == nullptr || ad.pred.pos_portable == nullptr) {
      return false;
    }
    if (entry < 0 ||
        entry >= static_cast<int>(ad.pred.entry_to_point->size())) {
      return false;
    }
    const PointIndex point_id = ad.pred.entry_to_point->at(entry);
    const AttributeValueIndex avi =
        ad.pred.pos_portable->mapped_index(point_id);
    return ad.pred.pos_portable->ConvertValue<int64_t>(avi, 3, out);
  }

  // --------------------------------------------------- quantization & final

  bool StepQuantData(AttrDecode& ad) {
    if (ad.has_quant) return true;
    const int nc = ad.num_components;
    std::vector<float> mins(nc);
    float range = 0.f;
    for (int c = 0; c < nc; ++c) {
      if (!main_buf_.Decode(&mins[c])) {
        Fail(Status::DRACO_ERROR, "Failed to decode quantization data.");
        return false;
      }
    }
    if (!main_buf_.Decode(&range)) {
      Fail(Status::DRACO_ERROR, "Failed to decode quantization range.");
      return false;
    }
    uint8_t bits = 0;
    if (!main_buf_.Decode(&bits)) {
      Fail(Status::DRACO_ERROR, "Failed to decode quantization bits.");
      return false;
    }
    if (bits < 1 || bits > 30) {
      Fail(Status::DRACO_ERROR, "Invalid quantization bits.");
      return false;
    }
    if (!ad.quant.SetParameters(bits, mins.data(), nc, range)) {
      Fail(Status::DRACO_ERROR, "Invalid quantization parameters.");
      return false;
    }
    if (ad.portable) {
      if (!ad.quant.TransferToAttribute(ad.portable.get())) {
        Fail(Status::DRACO_ERROR, "Failed to store transform data.");
        return false;
      }
    }
    ad.has_quant = true;
    ad.aux_done = false;
    ad.dequant_next = 0;
    ad.pending_float = false;
    ad.copy_next = 0;
    ad.mapping_next = 0;
    ad.copying_skip = false;
    return true;
  }

  size_t StepTransform(AttrDecode& ad) {
    if (!ad.quantized) {
      ad.aux_done = true;
      return 0;
    }
    if (!ad.has_quant) {
      if (!StepQuantData(ad)) return 0;
    }
    PointAttribute* out = mesh_->attribute(ad.point_att_id);
    const bool skip = skip_[ad.type];
    if (skip && ad.portable) {
      return StepSkipCopy(ad, out);
    }
    if (ad.portable) return StepDequantize(ad, out);
    ad.aux_done = true;
    return 0;
  }

  size_t StepSkipCopy(AttrDecode& ad, PointAttribute* out) {
    if (!ad.copying_skip) {
      // Preserve the sequencing mapping of the final attribute (the reference
      // decoder copies it into the portable attribute before publishing it).
      ad.skip_map.resize(mesh_->num_points());
      for (uint32_t i = 0; i < mesh_->num_points(); ++i) {
        ad.skip_map[i] = out->mapped_index(PointIndex(i));
      }
      out->Init(ad.type, ad.num_components, DT_INT32, false,
                group_point_ids_.size());
      out->set_unique_id(ad.unique_id);
      std::unique_ptr<AttributeTransformData> data(
          new AttributeTransformData());
      ad.quant.CopyToAttributeTransformData(data.get());
      out->SetAttributeTransformData(std::move(data));
      out->SetExplicitMapping(ad.skip_map.size());
      ad.copying_skip = true;
      ad.copy_next = 0;
      ad.mapping_next = 0;
      return 0;
    }
    if (ad.mapping_next < ad.skip_map.size()) {
      out->SetPointMapEntry(PointIndex(ad.mapping_next),
                            ad.skip_map[ad.mapping_next]);
      ++ad.mapping_next;
      ++c_traversed_;
      return 1;
    }
    if (ad.copy_next < group_point_ids_.size()) {
      const int64_t entry_size = out->byte_stride();
      std::memcpy(out->buffer()->data() +
                      static_cast<int64_t>(ad.copy_next) * entry_size,
                  ad.portable->GetAddress(AttributeValueIndex(ad.copy_next)),
                  static_cast<size_t>(entry_size));
      ++ad.copy_next;
      return 1;
    }
    ad.aux_done = true;
    return 0;
  }

  size_t StepDequantize(AttrDecode& ad, PointAttribute* out) {
    const int nc = ad.num_components;
    const uint32_t total = group_point_ids_.size();
    if (ad.dequant_next >= total) {
      ad.aux_done = true;
      return 0;
    }
    const int32_t max_quantized_value =
        (1u << static_cast<uint32_t>(ad.quant.quantization_bits())) - 1;
    Dequantizer dequantizer;
    if (!dequantizer.Init(ad.quant.range(), max_quantized_value)) {
      Fail(Status::DRACO_ERROR, "Failed to initialize dequantizer.");
      return 0;
    }
    float values[3];
    for (int c = 0; c < nc; ++c) {
      float value = dequantizer.DequantizeFloat(
          ad.pdata[ad.dequant_next * nc + c]);
      value = value + ad.quant.min_value(c);
      values[c] = value;
    }
    // Inverse transform and floating point write of one value vector are
    // charged as two discrete operations. If only one unit is available the
    // write is deferred by storing the transformed vector.
    if (!ad.pending_float) {
      for (int c = 0; c < nc; ++c) ad.pending_values[c] = values[c];
      ad.pending_float = true;
      ++c_inverse_;
      return 1;
    }
    const int64_t byte_pos =
        static_cast<int64_t>(ad.dequant_next) * nc * sizeof(float);
    out->buffer()->Write(byte_pos, ad.pending_values, sizeof(float) * nc);
    ad.pending_float = false;
    ++ad.dequant_next;
    return 1;
  }

  // -------------------------------------------------------------- members

  MeshDecodeSession* owner_;
  State state_ = State::kInitial;
  Status error_;
  std::vector<uint8_t> buffer_;
  std::unique_ptr<Mesh> mesh_;
  std::unique_ptr<CornerTable> corner_table_;
  std::unique_ptr<BaseConn> base_conn_;
  std::vector<AttConn> att_conns_;
  std::vector<AttrSeamData> seam_data_;
  std::vector<AttrGroup> groups_;
  std::vector<AttrDecode> attrs_;
  std::vector<int> processed_connectivity_corners_;
  std::vector<int> init_corners_;
  std::vector<TopologySplitEventData> topology_split_data_;
  std::vector<HoleEventData> hole_event_data_;
  std::vector<CornerIndex> active_corner_stack_;
  std::unordered_map<int, CornerIndex> topology_split_active_corners_;
  std::vector<VertexIndex> invalid_vertices_;
  std::vector<bool> is_vert_hole_;
  std::vector<int32_t> point_to_corner_map_;
  std::vector<int32_t> corner_to_point_map_;
  std::vector<PointIndex> group_point_ids_;

  DecoderBuffer main_buf_;
  DecoderBuffer symbol_buf_;
  RAnsBitDecoder start_face_decoder_;
  std::vector<RAnsBitDecoder> seam_decoders_;

  MeshAttributeIndicesEncodingData pos_encoding_data_;

  bool skip_[GeometryAttribute::NAMED_ATTRIBUTES_COUNT] = {false};

  Phase phase_ = Phase::kBodyCounts;
  int counts_state_ = 0;
  uint32_t num_encoded_vertices_ = 0;
  uint32_t num_faces_ = 0;
  uint32_t num_encoded_symbols_ = 0;
  uint32_t num_encoded_split_symbols_ = 0;
  uint8_t num_attribute_data_ = 0;
  int max_num_vertices_ = 0;
  int num_faces_decoded_ = 0;

  int split_state_ = 0;
  uint32_t num_topology_splits_ = 0;
  uint32_t split_index_ = 0;
  int last_source_symbol_id_ = 0;

  int setup_state_ = 0;
  uint8_t traversal_decoder_type_ = 0;
  int seam_index_ = 0;

  int symbol_id_ = 0;
  int sym_sub_state_ = 0;
  uint32_t current_symbol_ = 0;
  FaceIndex current_face_ = kInvalidFaceIndex;
  bool check_topology_split_ = false;
  CornerIndex ring_corner_ = kInvalidCornerIndex;
  CornerIndex ring_first_ = kInvalidCornerIndex;
  VertexIndex ring_vertex_p_ = kInvalidVertexIndex;
  VertexIndex ring_vertex_n_ = kInvalidVertexIndex;

  int repair_state_ = 0;
  int repair_num_vertices_ = 0;
  int repair_index_ = 0;
  VertexIndex repair_src_vert_ = kInvalidVertexIndex;
  VertexIndex repair_invalid_vert_ = kInvalidVertexIndex;
  VertexCornersIterator<CornerTable> ring_it_;
  int num_connectivity_verts_ = 0;

  int seam_state_ = 0;
  uint32_t seam_face_ = 0;
  int seam_corner_slot_ = 0;
  int seam_attr_ = 0;
  int seam_mode_ = 0;

  int attr_conn_state_ = 0;
  int attr_conn_index_ = 0;
  int seam_add_index_ = 0;

  int point_map_state_ = 0;
  uint32_t point_map_face_ = 0;
  int point_map_vertex_ = 0;
  DedupState point_map_sub_;

  int attribute_decoder_state_ = 0;
  uint8_t num_attribute_decoders_ = 0;
  int attribute_decoder_index_ = 0;
  int pos_decoder_id_ = -1;

  int descriptor_state_ = 0;
  int descriptor_group_ = 0;
  int descriptor_attr_ = 0;
  uint32_t descriptor_num_attributes_ = 0;

  int group_decode_state_ = 0;
  int group_index_ = 0;
  GroupState group_state_;

  uint64_t total_work_ = 0;
  uint64_t c_topology_symbols_ = 0;
  uint64_t c_seam_bits_ = 0;
  uint64_t c_traversed_ = 0;
  uint64_t c_entropy_residuals_ = 0;
  uint64_t c_predicted_ = 0;
  uint64_t c_inverse_ = 0;
  uint64_t c_direction_bits_ = 0;
  size_t zero_progress_ = 0;
};

// ---------------------------------------------------------------------------
// Public API forwarding.
// ---------------------------------------------------------------------------
MeshDecodeSession::MeshDecodeSession() : impl_(new Impl(this)) {}
MeshDecodeSession::~MeshDecodeSession() = default;
MeshDecodeSession::MeshDecodeSession(MeshDecodeSession&& other) noexcept
    : impl_(std::move(other.impl_)) {}
MeshDecodeSession& MeshDecodeSession::operator=(
    MeshDecodeSession&& other) noexcept {
  impl_ = std::move(other.impl_);
  return *this;
}

void MeshDecodeSession::SetSkipAttributeTransform(
    GeometryAttribute::Type type) {
  impl_->SetSkip(type);
}

MeshDecodeSession::BeginResult MeshDecodeSession::begin(const void* data,
                                                        size_t size) {
  return impl_->Begin(data, size);
}

MeshDecodeSession::StepResult MeshDecodeSession::step(size_t budget) {
  return impl_->Step(budget);
}

MeshDecodeSession::Progress MeshDecodeSession::progress() const {
  return impl_->progress();
}

MeshDecodeSession::State MeshDecodeSession::state() const {
  return impl_->state();
}

const Status& MeshDecodeSession::error_status() const {
  return impl_->error_status();
}

const Mesh* MeshDecodeSession::result() const { return impl_->result(); }

void MeshDecodeSession::cancel() { impl_->Cancel(); }
void MeshDecodeSession::reset() { impl_->Reset(); }

Status MeshDecodeSession::DecodeToCompletion(const DecoderOptions& options,
                                             Mesh* out_mesh) {
  return impl_->DecodeToCompletion(options, out_mesh);
}

}  // namespace draco
