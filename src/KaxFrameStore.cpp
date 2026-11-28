// Copyright © 2002-2020 Matroska (non-profit organisation).
// SPDX-License-Identifier: LGPL-2.1-or-later

/*!
  \file
  \brief backing storage for compressed frame payloads
*/
#include <cassert>
#include <stdexcept>
#include <utility>
#include <vector>

#include <ebml/IOCallback.h>

#include "matroska/KaxBlock.h"
#include "matroska/KaxBlockData.h"
#include "matroska/KaxCluster.h"
#include "matroska/KaxFrameStore.h"
#include "matroska/KaxSemantic.h"

using namespace libebml;

namespace libmatroska {

namespace {

/*!
  \brief a resident frame that still has to be committed to the store

  The store is only advanced once every frame has been written, so a failed
  migration can be retried from the same resident buffers.
*/
struct PendingFrame {
  DataBuffer * Buffer;
  std::uint64_t Offset;
  std::uint32_t Size;
};

} // namespace

KaxFrameStore::KaxFrameStore(std::shared_ptr<IOCallback> stream)
  :BackingStream(std::move(stream))
{
  if (!BackingStream)
    throw std::invalid_argument("KaxFrameStore requires a backing stream");
}

KaxFrameStore::~KaxFrameStore()
{
  Alive = false;
}

bool KaxCluster::SpoolFrames(const std::shared_ptr<KaxFrameStore> & store)
{
  if (!store)
    return false;

  // Find every block of this cluster that still holds resident frames and check
  // ownership first, so a refusal never mutates the cluster.
  std::vector<KaxInternalBlock *> blocks;
  std::vector<std::vector<PendingFrame>> pendingPerBlock;

  auto considerBlock = [&](KaxInternalBlock & block) -> bool {
    // a block may only hold frames of a single store
    for (const auto & frame : block.mySpooledFrames) {
      if (frame.Store != store)
        return false;
    }

    std::vector<PendingFrame> pending;
    // frames added after a previous SpoolFrames call start a fresh block, so
    // these are exactly the frames not spooled yet
    for (auto * buffer : block.myBuffers) {
      assert(buffer);
      pending.push_back({buffer, 0, buffer->Size()});
    }

    if (!pending.empty()) {
      blocks.push_back(&block);
      pendingPerBlock.push_back(std::move(pending));
    }
    return true;
  };

  for (auto * blob : Blobs) {
    if (!considerBlock(static_cast<KaxInternalBlock &>(*blob)))
      return false;
  }
  for (auto * element : GetElementList()) {
    if (EbmlId(*element) == EBML_ID(KaxBlockGroup)) {
      auto * block = FindChild<KaxBlock>(*static_cast<KaxBlockGroup *>(element));
      if (block && !considerBlock(*block))
        return false;
    } else if (EbmlId(*element) == EBML_ID(KaxSimpleBlock)) {
      // a rendered blob is moved from Blobs into the element list
      if (!considerBlock(*static_cast<KaxSimpleBlock *>(element)))
        return false;
    }
  }

  // nothing left to do is a success: repeated calls don't rewrite old frames
  if (blocks.empty())
    return true;

  std::vector<PendingFrame> all;
  for (const auto & pending : pendingPerBlock)
    all.insert(all.end(), pending.begin(), pending.end());

  // Write everything before releasing anything. A failure (short write, seek
  // error or exception from the stream) leaves the cluster untouched.
  IOCallback & output = *store->BackingStream;
  const std::uint64_t start = store->DataEnd;
  std::uint64_t cursor = start;
  try {
    if (output.getFilePointer() != cursor)
      output.setFilePointer(static_cast<std::int64_t>(cursor), seek_beginning);

    for (auto & frame : all) {
      frame.Offset = cursor;
      const binary * data = frame.Buffer->Buffer();
      std::uint32_t remaining = frame.Size;
      while (remaining != 0) {
        const std::size_t written = output.write(data, remaining);
        if (written == 0)
          return false; // short write: no resident frame is released
        data += written;
        remaining -= static_cast<std::uint32_t>(written);
        cursor += written;
      }
    }
  } catch (...) {
    // keep the stream usable for a retry at the same place
    try {
      output.setFilePointer(static_cast<std::int64_t>(start), seek_beginning);
    } catch (...) {
    }
    return false;
  }

  // commit: from here on the bytes are part of the store
  store->DataEnd = cursor;

  // release the payloads that were just committed and remember their location
  std::size_t committed = 0;
  for (std::size_t index = 0; index < blocks.size(); ++index) {
    KaxInternalBlock & block = *blocks[index];
    for (std::size_t frame = 0; frame < pendingPerBlock[index].size(); ++frame) {
      const PendingFrame & p = all[committed++];
      SpooledFrame spooled;
      spooled.Store = store;
      spooled.Offset = p.Offset;
      spooled.Size = p.Size;
      block.mySpooledFrames.push_back(spooled);
    }
    for (auto * buffer : block.myBuffers) {
      buffer->FreeBuffer(*buffer);
      // the block object owns the wrapper, not just the payload
      delete buffer;
    }
    block.myBuffers.clear();
  }

  return true;
}

} // namespace libmatroska
