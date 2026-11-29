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
#ifndef DRACO_COMPRESSION_MESH_MESH_DECODE_SESSION_H_
#define DRACO_COMPRESSION_MESH_MESH_DECODE_SESSION_H_

#include <cstddef>
#include <cstdint>
#include <memory>

#include "draco/attributes/geometry_attribute.h"
#include "draco/compression/config/decoder_options.h"
#include "draco/core/status.h"
#include "draco/mesh/mesh.h"

namespace draco {

// Cooperative, budgeted decoder for the standard (Spirale Reversi) Edgebreaker
// bitstream.
//
// A session owns the complete compressed input and advances the *actual*
// decoding computation one caller-controlled chunk at a time. It never starts
// background work while paused, and it never decodes the whole mesh eagerly
// (not in begin(), not in step(0), not during phase transitions).
//
// Supported bitstreams:
//   * Draco version 2.2 triangular meshes,
//   * standard Edgebreaker connectivity (MESH_EDGEBREAKER_STANDARD_ENCODING),
//   * one three-component FLOAT32 POSITION attribute,
//   * zero or one two-component FLOAT32 TEX_COORD attribute,
//   * quantized or unquantized floating point attributes,
//   * difference / parallelogram position prediction and difference / portable
//     texture coordinate prediction (wrap transform).
//
// The mesh may be an open 2-manifold with multiple connected components and
// arbitrary UV seams. Metadata, additional/other attribute types, other
// bitstream versions and other Edgebreaker traversal encodings are rejected
// with a Status whose code is Status::UNSUPPORTED_FEATURE.
//
// Life cycle / ownership:
//   * begin() copies the complete input. The caller may release its buffer as
//     soon as begin() returns kOk. begin() only validates the fixed 11 byte
//     Draco header; it does not parse topology, attributes, or entropy data.
//   * While the session is working, calling begin() returns kBusy and leaves
//     the session untouched. In any other state a new begin() with an invalid
//     fixed header returns kInvalidHeader and also leaves the session
//     untouched; a new begin() with a valid header discards the previous
//     result/error and starts a fresh decode (all work counters are reset).
//   * step() performs at most |budget| discrete operations and returns the
//     number actually performed. A budget of 0 never advances. After the
//     session is done, step() keeps returning {0, kDone}.
//   * cancel() abandons the object under construction, frees its storage and
//     enters kCancelled. It does not finish any remaining decoding or scanning
//     and never exposes a partial mesh.
//   * reset() returns to kInitial and frees all storage.
//   * result() returns nullptr unless the state is kDone. The returned mesh is
//     owned by the session and stays valid until the next successful begin(),
//     cancel() or reset(). The mesh is read-only.
//   * An error detected while parsing (including errors that the regular
//     Draco core detects for the same stream) moves the session to kError;
//     there is no result, error_status() describes the failure, and the
//     progress counters (and total work) remain available for diagnostics.
//     A new valid begin() recovers from kError.
//
// Work accounting (budget units, never wall-clock time):
//   * 1 unit per decoded topology symbol, start-face flag, topology split
//     event, or attribute seam bit.
//   * 1 unit per corner/vertex/mapping item actually visited by topology
//     repair, vertex-ring scans, seam-vertex reconstruction, attribute
//     traversal/sequencing, point mapping, and the associated initialization
//     and copy loops.
//   * 1 unit per decoded integer residual component, plus 1 extra per tag of a
//     tagged entropy stream, plus 1 per probability-table entry processed.
//   * 1 unit per decoded prediction direction bit.
//   * 1 unit per reconstructed attribute value vector, per value vector that is
//     inverse transformed, and per value vector written as floating point.
//   Fixed-size header parsing, state changes and memory allocation are not
//   charged. Input copying happens only in begin().
class MeshDecodeSession {
 public:
  // Session state. kInitial is the state before the first successful begin().
  enum class State {
    kInitial,
    kWorking,
    kDone,
    kCancelled,
    kError,
  };

  // Coarse decoding stage, reported by progress().
  enum class Stage {
    kIdle,
    kConnectivity,         // topology symbols, splits and start faces
    kAttributeSeams,       // decoding of attribute seam bits
    kAttributeConnectivity,  // attribute corner tables
    kPointMapping,         // point/attribute-value deduplication
    kAttributeSequence,    // attribute traversal order and point mapping
    kAttributeEntropy,     // entropy decoding of integer residuals
    kAttributePrediction,  // prediction data and value reconstruction
    kAttributeTransform,   // inverse quantization / float output
    kFinished,
  };

  // Result of MeshDecodeSession::begin().
  enum class BeginResult {
    kOk,
    kBusy,           // A decode is in progress; the session is unchanged.
    kInvalidHeader,  // Fixed header invalid; the session is unchanged.
  };

  // Result of MeshDecodeSession::step().
  struct StepResult {
    // Number of discrete operations performed by this call; never > budget.
    size_t work;
    State state;
  };

  // Snapshot of the cumulative progress counters.
  struct Progress {
    Stage stage;
    // Cumulative number of budgeted operations performed since begin().
    uint64_t total_work;
    // Number of decoded topology symbols. Topology split events are accounted
    // for in the total work budget; start-face flags are not symbols.
    uint64_t topology_symbols;
    // Number of decoded attribute seam bits.
    uint64_t seam_bits;
    // Number of corners/vertices visited by traversals, ring scans and point
    // mapping loops.
    uint64_t traversed_corners;
    // Number of decoded integer residual components (plus entropy tags).
    uint64_t entropy_residual_components;
    // Number of attribute value vectors reconstructed by prediction.
    uint64_t predicted_values;
    // Number of attribute value vectors inverse transformed (dequantized).
    uint64_t inverse_transformed_values;
  };

  MeshDecodeSession();
  ~MeshDecodeSession();

  MeshDecodeSession(MeshDecodeSession&& other) noexcept;
  MeshDecodeSession& operator=(MeshDecodeSession&& other) noexcept;
  MeshDecodeSession(const MeshDecodeSession&) = delete;
  MeshDecodeSession& operator=(const MeshDecodeSession&) = delete;

  // Mirrors Decoder::SetSkipAttributeTransform(). When set for POSITION or
  // TEX_COORD, the corresponding quantized attribute is published in its
  // portable (quantized integer) form together with its AttributeTransformData,
  // exactly like the regular Decoder. The option is remembered across begin().
  void SetSkipAttributeTransform(GeometryAttribute::Type type);

  // Starts decoding |size| bytes at |data|. The input is copied.
  BeginResult begin(const void* data, size_t size);

  // Performs at most |budget| units of work. Returns the work actually done and
  // the state after the call. If the session is not working (done, error,
  // cancelled, or never begun), no work is done.
  StepResult step(size_t budget);

  // Returns a snapshot of the current progress counters.
  Progress progress() const;

  State state() const;

  // Error description valid in kError (and empty otherwise).
  const Status& error_status() const;

  // Returns the decoded mesh, or nullptr unless the state is kDone.
  const Mesh* result() const;

  // Abandons the decode and frees storage; enters kCancelled.
  void cancel();

  // Returns to kInitial and frees storage.
  void reset();

  // Drives the session to completion (calling step() with an effectively
  // unlimited budget) and copies the decoded mesh into |*out_mesh| on success.
  // The session is left in kInitial (or kError) and does not keep the result.
  // This is the single implementation used by the regular Decoder /
  // MeshEdgebreakerDecoder entry points for supported streams. |options|
  // supplies "skip_attribute_transform" settings exactly like DecoderOptions
  // does for the regular decoder.
  Status DecodeToCompletion(const DecoderOptions& options, Mesh* out_mesh);

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace draco

#endif  // DRACO_COMPRESSION_MESH_MESH_DECODE_SESSION_H_
