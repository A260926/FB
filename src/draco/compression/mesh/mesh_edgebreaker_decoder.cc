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
#include "draco/compression/mesh/mesh_edgebreaker_decoder.h"

#include "draco/compression/config/compression_shared.h"
#include "draco/compression/mesh/mesh_decode_session.h"
#include "draco/compression/mesh/mesh_edgebreaker_decoder_impl.h"
#include "draco/compression/mesh/mesh_edgebreaker_traversal_predictive_decoder.h"
#include "draco/compression/mesh/mesh_edgebreaker_traversal_valence_decoder.h"

namespace draco {

MeshEdgebreakerDecoder::MeshEdgebreakerDecoder() = default;

std::optional<Status> MeshEdgebreakerDecoder::DelegateDecode() {
  // The cooperative decode session supports the standard Edgebreaker
  // traversal on version 2.2 streams. For those streams the regular decoder
  // must drive exactly the same state machine instead of keeping a second
  // synchronous implementation. Other streams fall back to the regular path.
  const uint16_t version = bitstream_version();
  DecoderBuffer* const src = buffer();
  if (version != DRACO_BITSTREAM_VERSION(2, 2) || src == nullptr ||
      options() == nullptr) {
    return std::nullopt;
  }
  // The traversal decoder type is the first byte after the fixed header.
  const uint8_t traversal_decoder_type =
      static_cast<const uint8_t*>(static_cast<const void*>(src->data_head()))[0];
  if (traversal_decoder_type != MESH_EDGEBREAKER_STANDARD_ENCODING) {
    return std::nullopt;
  }
  if (mesh() == nullptr) {
    return Status(Status::DRACO_ERROR, "No output mesh.");
  }
  MeshDecodeSession session;
  // Start decoding from the fixed header (the session copies the input). If
  // the session cannot even accept the fixed header (e.g. metadata, another
  // version), fall back to the regular path so previously supported streams
  // keep decoding.
  const int64_t decoded = src->decoded_size();
  const char* const data = src->data_head() - decoded;
  const size_t size = static_cast<size_t>(decoded + src->remaining_size());
  if (session.begin(data, size) != MeshDecodeSession::BeginResult::kOk) {
    return std::nullopt;
  }
  const Status status = session.DecodeToCompletion(*options(), mesh());
  if (status == Status::UNSUPPORTED_FEATURE) {
    // The stream uses a feature outside the session's supported range (extra
    // attributes, other attribute types, ...). The session has not published
    // any partial result and |mesh| is still empty, so the regular
    // implementation can handle the stream from a fresh buffer.
    return std::nullopt;
  }
  return status;
}

bool MeshEdgebreakerDecoder::CreateAttributesDecoder(int32_t att_decoder_id) {
  return impl_->CreateAttributesDecoder(att_decoder_id);
}

bool MeshEdgebreakerDecoder::InitializeDecoder() {
  uint8_t traversal_decoder_type;
  if (!buffer()->Decode(&traversal_decoder_type)) {
    return false;
  }
  impl_ = nullptr;
  if (traversal_decoder_type == MESH_EDGEBREAKER_STANDARD_ENCODING) {
#ifdef DRACO_STANDARD_EDGEBREAKER_SUPPORTED
    impl_ = std::unique_ptr<MeshEdgebreakerDecoderImplInterface>(
        new MeshEdgebreakerDecoderImpl<MeshEdgebreakerTraversalDecoder>());
#endif
  } else if (traversal_decoder_type == MESH_EDGEBREAKER_PREDICTIVE_ENCODING) {
#ifdef DRACO_BACKWARDS_COMPATIBILITY_SUPPORTED
#ifdef DRACO_PREDICTIVE_EDGEBREAKER_SUPPORTED
    impl_ = std::unique_ptr<MeshEdgebreakerDecoderImplInterface>(
        new MeshEdgebreakerDecoderImpl<
            MeshEdgebreakerTraversalPredictiveDecoder>());
#endif
#endif
  } else if (traversal_decoder_type == MESH_EDGEBREAKER_VALENCE_ENCODING) {
    impl_ = std::unique_ptr<MeshEdgebreakerDecoderImplInterface>(
        new MeshEdgebreakerDecoderImpl<
            MeshEdgebreakerTraversalValenceDecoder>());
  }
  if (!impl_) {
    return false;
  }
  if (!impl_->Init(this)) {
    return false;
  }
  return true;
}

bool MeshEdgebreakerDecoder::DecodeConnectivity() {
  return impl_->DecodeConnectivity();
}

bool MeshEdgebreakerDecoder::OnAttributesDecoded() {
  return impl_->OnAttributesDecoded();
}

}  // namespace draco
