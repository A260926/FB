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
  \brief Metadata/frame index used by KaxOrderedReader (no payload caching)
*/
#include "matroska/KaxOrderedReader.h"

#include "ebml/EbmlStream.h"
#include "ebml/EbmlHead.h"
#include "ebml/EbmlSubHead.h"
#include "ebml/EbmlMaster.h"
#include "ebml/EbmlBinary.h"
#include "ebml/EbmlUInteger.h"
#include "ebml/EbmlSInteger.h"
#include "ebml/EbmlFloat.h"
#include "ebml/EbmlString.h"
#include "ebml/EbmlDummy.h"
#include "ebml/EbmlId.h"

#include "matroska/KaxSegment.h"
#include "matroska/KaxContexts.h"
#include "matroska/KaxInfo.h"
#include "matroska/KaxInfoData.h"
#include "matroska/KaxTracks.h"
#include "matroska/KaxTrackVideo.h"
#include "matroska/KaxChapters.h"
#include "matroska/KaxCluster.h"
#include "matroska/KaxBlock.h"
#include "matroska/KaxBlockData.h"
#include "matroska/KaxContentEncoding.h"
#include "matroska/KaxSemantic.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace libmatroska {
namespace ordered_detail {

namespace {

using libebml::EbmlElement;
using libebml::EbmlMaster;
using libebml::EbmlStream;
using libebml::EbmlId;
using libebml::IOCallback;

[[noreturn]] void fail(const char *msg) {
  throw std::runtime_error(std::string("KaxOrderedReader: ") + msg);
}

std::uint64_t uvalue(const EbmlElement &e) {
  return static_cast<const libebml::EbmlUInteger &>(e).GetValue();
}

std::int64_t svalue(const EbmlElement &e) {
  return static_cast<const libebml::EbmlSInteger &>(e).GetValue();
}

double fvalue(const EbmlElement &e) {
  return static_cast<const libebml::EbmlFloat &>(e).GetValue();
}

std::string strvalue(const EbmlElement &e) {
  return static_cast<const libebml::EbmlString &>(e).GetValue();
}

bool isId(const EbmlElement &e, const EbmlId &id) {
  return EbmlId(e) == id;
}

const EbmlElement *findChild(const EbmlMaster &m, const libebml::EbmlCallbacks &cb) {
  return m.FindFirstElt(cb);
}

//! Fully read a finite master element (metadata only, never cluster payloads).
void readMaster(EbmlStream &stream, EbmlMaster &m) {
  if (!m.IsFiniteSize())
    fail("unexpected infinite master element");
  int up = 0;
  EbmlElement *found = nullptr;
  m.Read(stream, EBML_CONTEXT(&m), up, found, true);
}

void parseInfo(EbmlStream &stream, KaxInfo &info, SourceIndex &out) {
  readMaster(stream, info);

  const auto *uid = static_cast<const KaxSegmentUID *>(findChild(info, EBML_INFO(KaxSegmentUID)));
  if (uid == nullptr || uid->GetSize() != 16 || uid->GetBuffer() == nullptr)
    fail("missing or invalid 16 byte SegmentUID");
  std::memcpy(out.segmentUID.data(), uid->GetBuffer(), 16);

  if (const auto *scale = static_cast<const KaxTimecodeScale *>(findChild(info, EBML_INFO(KaxTimecodeScale)))) {
    out.timecodeScale = uvalue(*scale);
    if (out.timecodeScale == 0)
      fail("TimecodeScale must be non zero");
  }
}

void parseTracks(EbmlStream &stream, KaxTracks &tracks, std::uint64_t trackUID, SourceIndex &out) {
  readMaster(stream, tracks);

  const KaxTrackEntry *match = nullptr;
  unsigned matchCount = 0;
  for (EbmlElement *e : tracks.GetElementList()) {
    if (!isId(*e, EBML_ID(KaxTrackEntry)))
      continue;
    const auto *entry = static_cast<const KaxTrackEntry *>(e);
    const auto *uidElt = static_cast<const KaxTrackUID *>(entry->FindFirstElt(EBML_INFO(KaxTrackUID)));
    if (uidElt == nullptr || uvalue(*uidElt) != trackUID)
      continue;
    const auto *typeElt = static_cast<const KaxTrackType *>(entry->FindFirstElt(EBML_INFO(KaxTrackType)));
    if (typeElt == nullptr || uvalue(*typeElt) != MATROSKA_TRACK_TYPE_VIDEO)
      fail("matching TrackUID is not a video track");
    ++matchCount;
    match = entry;
  }
  if (matchCount == 0)
    fail("no video track with the requested TrackUID");
  if (matchCount > 1)
    fail("ambiguous TrackUID in a source");

  if (match->FindFirstElt(EBML_INFO(KaxContentEncodings)) != nullptr)
    fail("ContentEncodings are not supported");
  if (const auto *t = static_cast<const KaxTrackTimecodeScale *>(match->FindFirstElt(EBML_INFO(KaxTrackTimecodeScale)))) {
    if (fvalue(*t) != 1.0)
      fail("non unitary TrackTimecodeScale is not supported");
  }
  if (const auto *t = static_cast<const KaxCodecDelay *>(match->FindFirstElt(EBML_INFO(KaxCodecDelay)))) {
    if (uvalue(*t) != 0)
      fail("non zero CodecDelay is not supported");
  }
  if (const auto *t = static_cast<const KaxSeekPreRoll *>(match->FindFirstElt(EBML_INFO(KaxSeekPreRoll)))) {
    if (uvalue(*t) != 0)
      fail("non zero SeekPreRoll is not supported");
  }

  const auto *num = static_cast<const KaxTrackNumber *>(match->FindFirstElt(EBML_INFO(KaxTrackNumber)));
  if (num == nullptr)
    fail("selected track has no TrackNumber");
  out.trackNumber = uvalue(*num);
  if (out.trackNumber == 0 || out.trackNumber > 0x3FFF)
    fail("unsupported TrackNumber range");

  const auto *codec = static_cast<const KaxCodecID *>(match->FindFirstElt(EBML_INFO(KaxCodecID)));
  if (codec == nullptr)
    fail("selected track has no CodecID");
  out.codecID = strvalue(*codec);

  const auto *video = static_cast<const KaxTrackVideo *>(match->FindFirstElt(EBML_INFO(KaxTrackVideo)));
  if (video == nullptr)
    fail("selected video track has no video settings");
  const auto *w = static_cast<const KaxVideoPixelWidth *>(video->FindFirstElt(EBML_INFO(KaxVideoPixelWidth)));
  const auto *h = static_cast<const KaxVideoPixelHeight *>(video->FindFirstElt(EBML_INFO(KaxVideoPixelHeight)));
  if (w == nullptr || h == nullptr)
    fail("selected video track has no pixel dimensions");
  out.pixelWidth = static_cast<std::uint32_t>(uvalue(*w));
  out.pixelHeight = static_cast<std::uint32_t>(uvalue(*h));

  if (const auto *priv = static_cast<const KaxCodecPrivate *>(match->FindFirstElt(EBML_INFO(KaxCodecPrivate)))) {
    if (priv->GetBuffer() != nullptr && priv->GetSize() > 0)
      out.codecPrivate.assign(priv->GetBuffer(), priv->GetBuffer() + priv->GetSize());
  }
}

//! Read a Block/SimpleBlock head; payload is never cached (at most 8 bytes touched).
struct BlockHead {
  std::uint16_t trackNumber{0};
  std::int16_t localTimecode{0};
  std::uint8_t flags{0};
  std::uint32_t headSize{0};
  std::uint32_t payloadSize{0};
  std::uint64_t payloadOffset{0};
};

BlockHead readBlockHead(IOCallback &io, const EbmlElement &block) {
  BlockHead head;
  const std::uint64_t dataStart = block.GetElementPosition() + block.HeadSize();
  std::uint8_t raw[5];
  io.setFilePointer(dataStart, libebml::seek_beginning);
  io.readFully(raw, 4);

  if ((raw[0] & 0x80) != 0) {
    head.trackNumber = static_cast<std::uint16_t>(raw[0] & 0x7F);
    head.headSize = 4;
  } else {
    if ((raw[0] & 0x40) == 0)
      fail("Block track number is too large");
    io.readFully(raw + 4, 1);
    head.trackNumber = static_cast<std::uint16_t>(((raw[0] & 0x3F) << 8) | raw[4]);
    head.headSize = 5;
  }
  const std::uint8_t tcHi = raw[head.headSize - 3];
  const std::uint8_t tcLo = raw[head.headSize - 2];
  head.localTimecode = static_cast<std::int16_t>((static_cast<unsigned>(tcHi) << 8) | tcLo);
  head.flags = raw[head.headSize - 1];

  if (block.GetSize() < head.headSize)
    fail("truncated Block header");
  head.payloadSize = static_cast<std::uint32_t>(block.GetSize() - head.headSize);
  head.payloadOffset = dataStart + head.headSize;

  // Partial read entry point: at most eight payload bytes may be touched.
  std::uint8_t probe[8];
  const std::uint32_t touch = static_cast<std::uint32_t>(std::min<std::uint64_t>(8, head.payloadSize));
  if (touch != 0)
    io.readFully(probe, touch);

  io.setFilePointer(block.GetEndPosition(), libebml::seek_beginning);
  return head;
}

std::uint64_t scaleSourceTime(std::int64_t unscaled, std::uint64_t scale) {
  if (unscaled < 0)
    fail("negative frame source timecode");
  const std::uint64_t positive = static_cast<std::uint64_t>(unscaled);
  if (scale != 0 && positive > std::numeric_limits<std::uint64_t>::max() / scale)
    fail("frame source timecode overflows uint64");
  return positive * scale;
}

void parseCluster(EbmlStream &stream, KaxCluster &cluster, const SourceIndex &idx,
                  std::uint64_t defaultDuration, std::vector<FrameRecord> &frames) {
  if (!cluster.IsFiniteSize())
    fail("infinite Cluster is not supported");
  IOCallback &io = stream.I_O();
  const std::uint64_t clusterEnd = cluster.GetEndPosition();

  std::uint64_t clusterTimecode = 0;
  bool haveTimecode = false;

  int up = 0;
  while (true) {
    const std::uint64_t pos = io.getFilePointer();
    if (pos >= clusterEnd)
      break;
    EbmlElement *e = stream.FindNextElement(EBML_CONTEXT(&cluster), up, clusterEnd - pos, true);
    if (e == nullptr)
      break;
    if (up != 0) { // upper level element: owned by a caller, resume past the cluster
      io.setFilePointer(clusterEnd, libebml::seek_beginning);
      break;
    }

    if (isId(*e, EBML_ID(KaxClusterTimecode))) {
      e->ReadData(io);
      clusterTimecode = uvalue(*e);
      haveTimecode = true;
    } else if (isId(*e, EBML_ID(KaxSimpleBlock))) {
      if (!haveTimecode)
        fail("SimpleBlock before ClusterTimecode");
      const BlockHead head = readBlockHead(io, *e);
      if ((head.flags & 0x06) != 0)
        fail("lacing is not supported");
      if (head.trackNumber == idx.trackNumber) {
        if (defaultDuration == 0)
          fail("SimpleBlock without a positive TrackDefaultDuration");
        FrameRecord rec;
        rec.fileOffset = head.payloadOffset;
        rec.payloadSize = head.payloadSize;
        rec.sourceNS = scaleSourceTime(static_cast<std::int64_t>(clusterTimecode) + head.localTimecode,
                                       idx.timecodeScale);
        rec.durationNS = defaultDuration;
        rec.keyframe = (head.flags & 0x80) != 0;
        frames.push_back(rec);
      }
    } else if (isId(*e, EBML_ID(KaxBlockGroup))) {
      if (!haveTimecode)
        fail("BlockGroup before ClusterTimecode");
      auto *group = static_cast<KaxBlockGroup *>(e);
      const std::uint64_t groupEnd = group->GetEndPosition();

      bool sawBlock = false;
      bool selected = false;
      BlockHead block{};
      bool sawReference = false;
      bool haveDuration = false;
      std::uint64_t durationScaled = 0;

      int gup = 0;
      while (true) {
        const std::uint64_t gpos = io.getFilePointer();
        if (gpos >= groupEnd)
          break;
        EbmlElement *ge = stream.FindNextElement(EBML_CONTEXT(group), gup, groupEnd - gpos, true);
        if (ge == nullptr)
          break;
        if (gup != 0) { // upper level element: resume past the block group
          io.setFilePointer(groupEnd, libebml::seek_beginning);
          break;
        }
        if (isId(*ge, EBML_ID(KaxBlock))) {
          block = readBlockHead(io, *ge);
          sawBlock = true;
          selected = (block.trackNumber == idx.trackNumber);
          if ((block.flags & 0x06) != 0)
            fail("lacing is not supported");
        } else if (isId(*ge, EBML_ID(KaxBlockDuration))) {
          ge->ReadData(io);
          durationScaled = uvalue(*ge);
          haveDuration = true;
        } else if (isId(*ge, EBML_ID(KaxReferenceBlock))) {
          ge->ReadData(io);
          (void)svalue(*ge); // a value of zero still counts as a reference
          sawReference = true;
        } else if (isId(*ge, EBML_ID(KaxCodecState))) {
          fail("CodecState is not supported");
        } else if (isId(*ge, EBML_ID(KaxDiscardPadding))) {
          ge->ReadData(io);
          if (svalue(*ge) != 0)
            fail("non zero DiscardPadding is not supported");
        } else {
          ge->SkipData(stream, EBML_CONTEXT(ge));
        }
        delete ge;
      }

      if (!sawBlock)
        fail("BlockGroup without a Block");
      if (selected) {
        std::uint64_t durationNS = 0;
        if (haveDuration) {
          if (durationScaled > std::numeric_limits<std::uint64_t>::max() / idx.timecodeScale)
            fail("BlockDuration overflows uint64");
          durationNS = durationScaled * idx.timecodeScale;
        } else {
          if (defaultDuration == 0)
            fail("frame without BlockDuration or positive TrackDefaultDuration");
          durationNS = defaultDuration;
        }
        FrameRecord rec;
        rec.fileOffset = block.payloadOffset;
        rec.payloadSize = block.payloadSize;
        rec.sourceNS = scaleSourceTime(static_cast<std::int64_t>(clusterTimecode) + block.localTimecode,
                                       idx.timecodeScale);
        rec.durationNS = durationNS;
        rec.keyframe = !sawReference;
        frames.push_back(rec);
      }
    } else {
      e->SkipData(stream, EBML_CONTEXT(e));
    }
    delete e;
  }
}

void parseChapters(EbmlStream &stream, KaxChapters &chapters, std::uint64_t editionUID, ParsedSource &out) {
  readMaster(stream, chapters);

  const KaxEditionEntry *match = nullptr;
  unsigned matchCount = 0;
  for (EbmlElement *e : chapters.GetElementList()) {
    if (!isId(*e, EBML_ID(KaxEditionEntry)))
      continue;
    const auto *edition = static_cast<const KaxEditionEntry *>(e);
    const auto *uidElt = static_cast<const KaxEditionUID *>(edition->FindFirstElt(EBML_INFO(KaxEditionUID)));
    if (uidElt != nullptr && uvalue(*uidElt) == editionUID) {
      ++matchCount;
      match = edition;
    }
  }
  if (matchCount == 0)
    return; // editionFound stays false
  if (matchCount > 1)
    fail("the requested EditionUID is not unique");
  out.editionFound = true;

  const auto *ordered = static_cast<const KaxEditionFlagOrdered *>(
      match->FindFirstElt(EBML_INFO(KaxEditionFlagOrdered)));
  if (ordered == nullptr || uvalue(*ordered) != 1)
    fail("the requested edition is not ordered");
  out.editionOrdered = true;

  std::size_t ordinal = 0;
  for (EbmlElement *e : match->GetElementList()) {
    if (!isId(*e, EBML_ID(KaxChapterAtom)))
      continue;
    const std::size_t chapterIndex = ordinal++;
    const auto *atom = static_cast<const KaxChapterAtom *>(e);

    bool enabled = true;
    if (const auto *flag = static_cast<const KaxChapterFlagEnabled *>(
            atom->FindFirstElt(EBML_INFO(KaxChapterFlagEnabled)))) {
      enabled = (uvalue(*flag) != 0);
    }
    if (!enabled)
      continue; // disabled atoms are skipped, the ordinal still counts them

    // Only enabled, played chapters have to satisfy the flat chapter rules.
    if (atom->FindFirstElt(EBML_INFO(KaxChapterAtom)) != nullptr)
      fail("nested ChapterAtom is not supported");
    if (atom->FindFirstElt(EBML_INFO(KaxChapterProcess)) != nullptr)
      fail("ChapterProcess is not supported");
    if (atom->FindFirstElt(EBML_INFO(KaxChapterTrack)) != nullptr)
      fail("ChapterTrack is not supported");
    if (atom->FindFirstElt(EBML_INFO(KaxChapterSegmentEditionUID)) != nullptr)
      fail("ChapterSegmentEditionUID is not supported");

    const auto *begin = static_cast<const KaxChapterTimeStart *>(
        atom->FindFirstElt(EBML_INFO(KaxChapterTimeStart)));
    const auto *end = static_cast<const KaxChapterTimeEnd *>(
        atom->FindFirstElt(EBML_INFO(KaxChapterTimeEnd)));
    if (begin == nullptr || end == nullptr)
      fail("enabled ChapterAtom needs a begin and an end");
    RawChapter chapter;
    chapter.chapterIndex = chapterIndex;
    chapter.enabled = true;
    chapter.beginNS = uvalue(*begin);
    chapter.endNS = uvalue(*end);
    if (chapter.beginNS >= chapter.endNS)
      fail("chapter begin must be strictly before end");

    if (const auto *seg = static_cast<const KaxChapterSegmentUID *>(
            atom->FindFirstElt(EBML_INFO(KaxChapterSegmentUID)))) {
      if (seg->GetSize() != 16 || seg->GetBuffer() == nullptr)
        fail("invalid ChapterSegmentUID size");
      chapter.hasSegmentUID = true;
      std::memcpy(chapter.segmentUID.data(), seg->GetBuffer(), 16);
    }
    out.chapters.push_back(chapter);
  }
}

} // namespace

ParsedSource ParseSource(const std::shared_ptr<IOCallback> &ioPtr,
                         std::uint64_t trackUID,
                         std::uint64_t editionUID,
                         bool wantChapters) {
  if (!ioPtr)
    fail("null source IO");
  IOCallback &io = *ioPtr;
  io.setFilePointer(0, libebml::seek_beginning);

  EbmlStream stream(io);

  std::unique_ptr<EbmlElement> head(stream.FindNextID(EBML_INFO(libebml::EbmlHead), UINT64_MAX));
  if (!head)
    fail("missing EBML header");
  head->SkipData(stream, EBML_CONTEXT(head.get()));
  head.reset();

  std::unique_ptr<EbmlElement> segElt;
  while (true) {
    EbmlElement *candidate = stream.FindNextID(EBML_INFO(KaxSegment), UINT64_MAX);
    if (candidate == nullptr)
      fail("missing Segment");
    if (!candidate->IsDummy()) {
      segElt.reset(candidate);
      break;
    }
    candidate->SkipData(stream, EBML_CONTEXT(candidate));
    delete candidate;
  }
  if (!isId(*segElt, EBML_ID(KaxSegment)))
    fail("missing Segment");
  if (!segElt->IsFiniteSize())
    fail("infinite Segment is not supported");

  auto *segment = static_cast<KaxSegment *>(segElt.get());
  const std::uint64_t segmentEnd = segment->GetEndPosition();

  ParsedSource parsed;
  std::uint64_t defaultDuration = 0;
  bool sawTracks = false;
  bool sawInfo = false;
  std::vector<std::unique_ptr<KaxCluster>> pendingClusters;

  int up = 0;
  while (true) {
    const std::uint64_t pos = io.getFilePointer();
    if (pos >= segmentEnd)
      break;
    EbmlElement *e = stream.FindNextElement(EBML_CONTEXT(segment), up, segmentEnd - pos, true);
    if (e == nullptr)
      break;
    if (up != 0) { // upper level element: stop scanning the segment contents
      io.setFilePointer(segmentEnd, libebml::seek_beginning);
      break;
    }

    if (isId(*e, EBML_ID(KaxInfo))) {
      parseInfo(stream, *static_cast<KaxInfo *>(e), parsed.index);
      sawInfo = true;
      delete e;
    } else if (isId(*e, EBML_ID(KaxTracks))) {
      parseTracks(stream, *static_cast<KaxTracks *>(e), trackUID, parsed.index);
      if (const auto *tracks = static_cast<const KaxTracks *>(e)) {
        for (EbmlElement *te : tracks->GetElementList()) {
          if (!isId(*te, EBML_ID(KaxTrackEntry)))
            continue;
          const auto *entry = static_cast<const KaxTrackEntry *>(te);
          const auto *uidElt = static_cast<const KaxTrackUID *>(entry->FindFirstElt(EBML_INFO(KaxTrackUID)));
          if (uidElt == nullptr || uvalue(*uidElt) != trackUID)
            continue;
          if (const auto *d = static_cast<const KaxTrackDefaultDuration *>(
                  entry->FindFirstElt(EBML_INFO(KaxTrackDefaultDuration)))) {
            defaultDuration = uvalue(*d);
            if (defaultDuration == 0)
              fail("TrackDefaultDuration must be positive when present");
          }
        }
      }
      sawTracks = true;
      delete e;
    } else if (isId(*e, EBML_ID(KaxCluster))) {
      // Metadata may live after the clusters: remember the header and parse it later.
      pendingClusters.emplace_back(static_cast<KaxCluster *>(e));
    } else if (isId(*e, EBML_ID(KaxChapters))) {
      if (wantChapters)
        parseChapters(stream, *static_cast<KaxChapters *>(e), editionUID, parsed);
      else
        e->SkipData(stream, EBML_CONTEXT(e));
      delete e;
    } else {
      e->SkipData(stream, EBML_CONTEXT(e));
      delete e;
    }
  }

  if (!sawInfo)
    fail("source has no Info element");
  if (!sawTracks)
    fail("source has no Tracks element");

  // Clusters are indexed in physical storage order, regardless of where the
  // Info/Tracks/Chapters metadata appeared in the segment.
  for (auto &cluster : pendingClusters) {
    io.setFilePointer(cluster->GetElementPosition() + cluster->HeadSize(), libebml::seek_beginning);
    parseCluster(stream, *cluster, parsed.index, defaultDuration, parsed.index.frames);
  }

  if (parsed.index.frames.empty())
    fail("selected track has no frames");

  // Frames must be strictly increasing and adjacent on the selected track.
  const auto &frames = parsed.index.frames;
  for (std::size_t i = 1; i < frames.size(); ++i) {
    if (frames[i].sourceNS <= frames[i - 1].sourceNS)
      fail("selected track frames are not strictly increasing");
    if (frames[i - 1].sourceNS + frames[i - 1].durationNS != frames[i].sourceNS)
      fail("selected track frames are not adjacent");
  }

  // Exactly one Segment per source file.
  io.setFilePointer(segmentEnd, libebml::seek_beginning);
  while (true) {
    EbmlElement *extra = stream.FindNextID(EBML_INFO(KaxSegment), UINT64_MAX);
    if (extra == nullptr)
      break;
    if (!extra->IsDummy()) {
      delete extra;
      fail("more than one Segment in a source");
    }
    extra->SkipData(stream, EBML_CONTEXT(extra));
    delete extra;
  }

  return parsed;
}

} // namespace ordered_detail
} // namespace libmatroska
