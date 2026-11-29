/****************************************************************************
** libmatroska : parse Matroska files, see https://www.matroska.org/
**
** This file is part of libmatroska.
**
** This library is free software; you can redistribute it and/or
** modify it under the terms of the GNU Lesser General Public
** License as published by the Free Software Foundation; either
** version 2.1 of the License, or (at your option) any later version.
**
** This library is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
** Lesser General Public License for more details.
**
** You should have received a copy of the GNU Lesser General Public
** License along with this library; if not, write to the Free Software
** Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
**
** See http://www.gnu.org/licenses/lgpl-2.1.html for LGPL licensing information.
** Contact license@matroska.org if any conditions of this licensing are
** not clear to you.
**
**********************************************************************/

/*!
  \file
  \brief KaxOrderedReader playback state machine over the ordered chapter index
*/
#include "matroska/KaxOrderedReader.h"

#include <algorithm>
#include <limits>
#include <map>
#include <stdexcept>

namespace libmatroska {

namespace {
using ordered_detail::FrameRecord;
using ordered_detail::ParsedSource;
using ordered_detail::RawChapter;
using ordered_detail::SourceIndex;

struct PlayChapter {
  std::size_t sourceIndex{0};
  std::size_t chapterIndex{0};
  std::uint64_t beginNS{0};
  std::uint64_t endNS{0};
  std::uint64_t programStart{0};
  std::uint64_t programDuration{0};
  std::size_t firstFrame{0};
  std::size_t lastFrame{0};
};
} // namespace

struct KaxOrderedReader::Impl {
  std::vector<std::shared_ptr<libebml::IOCallback>> sources;
  std::vector<SourceIndex> indices;
  std::vector<PlayChapter> chapters;
  std::uint64_t duration{0};

  // Playback cursor.
  bool ended{false};
  bool configPending{true};
  std::size_t curChapter{0};
  std::size_t framePos{0};

  // Seek window (program coordinates); only clips the seeked chapter.
  bool seekActive{false};
  std::size_t seekChapter{0};
  std::uint64_t seekTarget{0};

  void startChapter(std::size_t chapterPos) {
    curChapter = chapterPos;
    framePos = chapters[chapterPos].firstFrame;
    configPending = true;
  }

  KaxOrderedReader::Status emitConfig(Packet &out) {
    const PlayChapter &ch = chapters[curChapter];
    const SourceIndex &src = indices[ch.sourceIndex];

    Packet p;
    p.kind = Kind::Config;
    p.source_index = ch.sourceIndex;
    p.chapter_index = ch.chapterIndex;
    p.track_number = src.trackNumber;
    p.source_ns = ch.beginNS;
    p.program_ns = ch.programStart;
    p.duration_ns = 0;
    p.visible_begin_ns = 0;
    p.visible_duration_ns = 0;
    p.keyframe = false;
    p.data = src.codecPrivate;

    configPending = false;
    out = std::move(p);
    return Status::Ok;
  }

  KaxOrderedReader::Status emitFrame(Packet &out) {
    const PlayChapter &ch = chapters[curChapter];
    const SourceIndex &src = indices[ch.sourceIndex];

    if (framePos > ch.lastFrame) {
      // This chapter is finished; move on, emitting its successor's Config.
      if (curChapter + 1 >= chapters.size()) {
        ended = true;
        return Status::End;
      }
      startChapter(curChapter + 1);
      return emitConfig(out);
    }

    const FrameRecord &frame = src.frames[framePos];

    // Re-read the payload from the original IO. Any failure must leave both
    // the output packet and the logical cursor untouched for a retry.
    std::vector<std::uint8_t> payload(frame.payloadSize);
    try {
      libebml::IOCallback &io = *sources[ch.sourceIndex];
      io.setFilePointer(static_cast<int64_t>(frame.fileOffset), libebml::seek_beginning);
      const std::uint32_t got = io.read(payload.data(), payload.size());
      if (got != frame.payloadSize)
        return Status::Error;
    } catch (...) {
      return Status::Error;
    }

    // Visible part of the frame inside the chapter window.
    const std::uint64_t frameEnd = frame.sourceNS + frame.durationNS;
    const std::uint64_t visSrcBegin = std::max(frame.sourceNS, ch.beginNS);
    const std::uint64_t visSrcEnd = std::min(frameEnd, ch.endNS);
    std::uint64_t visibleBegin = ch.programStart + (visSrcBegin - ch.beginNS);
    std::uint64_t visibleDuration = (visSrcEnd > visSrcBegin) ? (visSrcEnd - visSrcBegin) : 0;

    if (seekActive && seekChapter == curChapter) {
      if (visibleBegin + visibleDuration <= seekTarget) {
        // Fully hidden preroll frame.
        visibleBegin = 0;
        visibleDuration = 0;
      } else if (visibleBegin < seekTarget) {
        visibleDuration = visibleBegin + visibleDuration - seekTarget;
        visibleBegin = seekTarget;
      }
    }

    Packet p;
    p.kind = Kind::Frame;
    p.source_index = ch.sourceIndex;
    p.chapter_index = ch.chapterIndex;
    p.track_number = src.trackNumber;
    p.source_ns = frame.sourceNS;
    p.program_ns = ch.programStart + (frame.sourceNS - ch.beginNS);
    p.duration_ns = frame.durationNS;
    p.visible_begin_ns = visibleBegin;
    p.visible_duration_ns = visibleDuration;
    p.keyframe = frame.keyframe;
    p.data = std::move(payload);

    ++framePos;
    out = std::move(p);
    return Status::Ok;
  }
};

KaxOrderedReader::~KaxOrderedReader() = default;

bool KaxOrderedReader::Open(const std::vector<std::shared_ptr<libebml::IOCallback>> &sources,
                            std::size_t rootSource,
                            std::uint64_t editionUID,
                            std::uint64_t trackUID,
                            std::unique_ptr<KaxOrderedReader> &out) {
  out.reset();
  if (sources.empty() || rootSource >= sources.size())
    return false;

  auto reader = std::unique_ptr<KaxOrderedReader>(new KaxOrderedReader());
  reader->pimpl = std::make_unique<Impl>();
  Impl &impl = *reader->pimpl;

  try {
    impl.sources = sources;
    impl.indices.reserve(sources.size());

    std::vector<ParsedSource> parsed;
    parsed.reserve(sources.size());
    for (std::size_t i = 0; i < sources.size(); ++i)
      parsed.push_back(ordered_detail::ParseSource(sources[i], trackUID, editionUID, i == rootSource));

    // SegmentUIDs must be unique and every source has a 16 byte UID.
    std::map<std::array<std::uint8_t, 16>, std::size_t> uidToSource;
    for (std::size_t i = 0; i < parsed.size(); ++i) {
      const auto &uid = parsed[i].index.segmentUID;
      if (uidToSource.emplace(uid, i).second == false)
        throw std::runtime_error("KaxOrderedReader: duplicate SegmentUID");
    }

    // CodecID and video dimensions must match across all sources.
    const SourceIndex &ref = parsed[0].index;
    for (std::size_t i = 1; i < parsed.size(); ++i) {
      const SourceIndex &other = parsed[i].index;
      if (other.codecID != ref.codecID ||
          other.pixelWidth != ref.pixelWidth ||
          other.pixelHeight != ref.pixelHeight)
        throw std::runtime_error("KaxOrderedReader: incompatible source track parameters");
    }
    for (auto &p : parsed)
      impl.indices.push_back(std::move(p.index));

    const ParsedSource &root = parsed[rootSource];
    if (!root.editionFound || !root.editionOrdered)
      throw std::runtime_error("KaxOrderedReader: requested ordered edition not found");
    if (root.chapters.empty())
      throw std::runtime_error("KaxOrderedReader: edition has no enabled chapter");

    // Resolve and validate every chapter against its referenced source.
    std::uint64_t programCursor = 0;
    for (const RawChapter &raw : root.chapters) {
      const std::array<std::uint8_t, 16> &uid =
          raw.hasSegmentUID ? raw.segmentUID : root.index.segmentUID;
      auto found = uidToSource.find(uid);
      if (found == uidToSource.end())
        throw std::runtime_error("KaxOrderedReader: chapter references an unknown SegmentUID");
      const std::size_t sourceIdx = found->second;
      const SourceIndex &src = impl.indices[sourceIdx];
      const auto &frames = src.frames;

      // begin must land exactly on a keyframe start.
      auto beginIt = std::lower_bound(frames.begin(), frames.end(), raw.beginNS,
                                      [](const FrameRecord &f, std::uint64_t t) { return f.sourceNS < t; });
      if (beginIt == frames.end() || beginIt->sourceNS != raw.beginNS || !beginIt->keyframe)
        throw std::runtime_error("KaxOrderedReader: chapter begin is not a keyframe start");
      const std::size_t firstFrame = static_cast<std::size_t>(beginIt - frames.begin());

      // end may cut a frame but must not pass the end of the track.
      const FrameRecord &last = frames.back();
      if (raw.endNS > last.sourceNS + last.durationNS)
        throw std::runtime_error("KaxOrderedReader: chapter end exceeds the selected track");
      auto endIt = std::lower_bound(frames.begin(), frames.end(), raw.endNS,
                                    [](const FrameRecord &f, std::uint64_t t) { return f.sourceNS < t; });
      std::size_t lastFrame = static_cast<std::size_t>((endIt == frames.end() ? frames.size() : endIt - frames.begin()));
      if (lastFrame == firstFrame)
        throw std::runtime_error("KaxOrderedReader: chapter contains no frame");
      --lastFrame;

      const std::uint64_t chapterDuration = raw.endNS - raw.beginNS;
      if (programCursor > std::numeric_limits<std::uint64_t>::max() - chapterDuration)
        throw std::runtime_error("KaxOrderedReader: program duration overflows uint64");

      PlayChapter play;
      play.sourceIndex = sourceIdx;
      play.chapterIndex = raw.chapterIndex;
      play.beginNS = raw.beginNS;
      play.endNS = raw.endNS;
      play.programStart = programCursor;
      play.programDuration = chapterDuration;
      play.firstFrame = firstFrame;
      play.lastFrame = lastFrame;
      impl.chapters.push_back(play);

      programCursor += chapterDuration;
    }
    impl.duration = programCursor;
    impl.startChapter(0);

    out = std::move(reader);
    return true;
  } catch (...) {
    out.reset();
    return false;
  }
}

bool KaxOrderedReader::Seek(std::uint64_t programNS) {
  if (!pimpl)
    return false;
  Impl &impl = *pimpl;

  if (programNS > impl.duration)
    return false; // out of range: state is untouched

  if (programNS == impl.duration) {
    impl.ended = true;
    impl.seekActive = false;
    return true;
  }

  // Locate the chapter owning the half-open program position.
  std::size_t chapterPos = 0;
  while (chapterPos + 1 < impl.chapters.size() &&
         programNS >= impl.chapters[chapterPos].programStart + impl.chapters[chapterPos].programDuration) {
    ++chapterPos;
  }
  const PlayChapter &ch = impl.chapters[chapterPos];
  const SourceIndex &src = impl.indices[ch.sourceIndex];

  const std::uint64_t targetSourceNS = ch.beginNS + (programNS - ch.programStart);

  // Latest keyframe not later than the target, inside the chapter window.
  std::size_t key = ch.firstFrame;
  for (std::size_t i = ch.firstFrame; i <= ch.lastFrame; ++i) {
    const FrameRecord &f = src.frames[i];
    if (f.sourceNS > targetSourceNS)
      break;
    if (f.keyframe)
      key = i;
  }

  impl.ended = false;
  impl.curChapter = chapterPos;
  impl.framePos = key;
  impl.configPending = true;
  impl.seekActive = true;
  impl.seekChapter = chapterPos;
  impl.seekTarget = programNS;
  return true;
}

KaxOrderedReader::Status KaxOrderedReader::ReadNext(Packet &out) {
  if (!pimpl)
    return Status::Error;
  Impl &impl = *pimpl;

  if (impl.ended)
    return Status::End;

  if (impl.configPending)
    return impl.emitConfig(out);

  return impl.emitFrame(out);
}

std::uint64_t KaxOrderedReader::DurationNS() const {
  if (!pimpl)
    return 0;
  return pimpl->duration;
}

} // namespace libmatroska
