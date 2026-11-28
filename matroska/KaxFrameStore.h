// Copyright © 2002-2020 Matroska (non-profit organisation).
// SPDX-License-Identifier: LGPL-2.1-or-later

/*!
  \file
  \brief backing storage for compressed frame payloads

  A muxer usually accumulates compressed frames in Clusters before deciding
  which Matroska output file those Clusters are written to. A KaxFrameStore
  lets it move the frame bytes out of memory while keeping the block objects,
  timestamps, references, flags, duration, lacing and cue relations alive.
  The Cluster can then be rendered later without decoding the media.

  The store owns nothing but the backing stream: both are held through
  std::shared_ptr and outlive the last block that refers to them. The stream
  is supplied by the caller, starts empty and must support reading, writing
  and seeking. A null stream is rejected at construction.
*/
#ifndef LIBMATROSKA_FRAME_STORE_H
#define LIBMATROSKA_FRAME_STORE_H

#include <memory>
#include <stdexcept>

#include "matroska/KaxTypes.h"

namespace libebml {
class IOCallback;
}

namespace libmatroska {

/*!
  \class KaxFrameStore
  \brief append-only backing stream for compressed frame payloads

  Frame payloads are appended sequentially. Nothing in the stream is treated
  as a frame unless the store has committed it, so trailing bytes left behind
  by a failed write are never exported on their own.

  A KaxFrameStore is not meant to be used concurrently from several threads.
*/
class MATROSKA_DLL_API KaxFrameStore
{
public:
  /*!
    \param stream backing stream, must not be null. It is expected to be empty,
    readable, writable and seekable.
    \throw std::invalid_argument when \p stream is null
  */
  explicit KaxFrameStore(std::shared_ptr<libebml::IOCallback> stream);

  ~KaxFrameStore();

  KaxFrameStore(const KaxFrameStore &) = delete;
  KaxFrameStore &operator=(const KaxFrameStore &) = delete;

  /*!
    \brief the backing stream this store writes to
  */
  const std::shared_ptr<libebml::IOCallback> & Stream() const { return BackingStream; }

  /*!
    \brief number of bytes committed to the backing stream so far
  */
  std::uint64_t CommittedSize() const { return DataEnd; }

private:
  friend class KaxCluster;
  friend class KaxInternalBlock;

  /*!
    \brief whether this store is still alive
    \note blocks may outlive their store; rendering such a block throws instead
    of reading a destroyed stream
  */
  bool IsAlive() const { return Alive; }

  std::shared_ptr<libebml::IOCallback> BackingStream;
  std::uint64_t DataEnd{0};
  bool Alive{true};
};

} // namespace libmatroska

#endif // LIBMATROSKA_FRAME_STORE_H
