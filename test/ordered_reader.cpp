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
  \brief KaxOrderedReader tests: chapter linking, seeking and IO behaviour
*/
#include "task_support/check.h"

#include "matroska/KaxOrderedReader.h"

#include "ebml/StdIOCallback.h"
#include "ebml/EbmlHead.h"
#include "ebml/EbmlSubHead.h"
#include "ebml/EbmlStream.h"

#include "matroska/KaxSegment.h"
#include "matroska/KaxInfo.h"
#include "matroska/KaxInfoData.h"
#include "matroska/KaxTracks.h"
#include "matroska/KaxTrackVideo.h"
#include "matroska/KaxChapters.h"
#include "matroska/KaxCluster.h"
#include "matroska/KaxBlock.h"
#include "matroska/KaxBlockData.h"
#include "matroska/KaxCues.h"
#include "matroska/KaxSemantic.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <utility>
#include <memory>
#include <string>
#include <vector>

using namespace libebml;
using namespace libmatroska;

namespace {

constexpr uint64_t NS = 1000000;
constexpr uint64_t TRACK_UID = 71;
constexpr uint64_t EDITION_UID = 91;

std::vector<uint8_t> bytes(uint8_t tag, std::size_t size) {
  std::vector<uint8_t> out(size);
  for (std::size_t i = 0; i < size; ++i)
    out[i] = static_cast<uint8_t>(tag + static_cast<int>(i));
  return out;
}

std::vector<uint8_t> loadFile(const std::string &path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}

std::uint64_t findOffset(const std::vector<uint8_t> &file, const std::vector<uint8_t> &needle) {
  auto it = std::search(file.begin(), file.end(), needle.begin(), needle.end());
  if (it == file.end())
    return UINT64_MAX;
  return static_cast<std::uint64_t>(it - file.begin());
}

//! IO callback that records every read range and can inject short reads.
struct RecordedIO : public IOCallback {
  explicit RecordedIO(std::shared_ptr<IOCallback> innerIn) : inner(std::move(innerIn)) {}

  struct Range {
    std::uint64_t offset;
    std::size_t length;
  };

  uint32_t read(void *buffer, size_t size) override {
    ranges.push_back({inner->getFilePointer(), size});
    if (fault)
      return 0; // injected short read
    return inner->read(buffer, size);
  }
  void setFilePointer(int64 offset, seek_mode mode = seek_beginning) override {
    inner->setFilePointer(offset, mode);
  }
  size_t write(const void *buffer, size_t size) override { return inner->write(buffer, size); }
  uint64_t getFilePointer() override { return inner->getFilePointer(); }
  void close() override { inner->close(); }

  std::shared_ptr<IOCallback> inner;
  std::vector<Range> ranges;
  bool fault{false};
};

struct FrameSpec {
  std::vector<uint8_t> payload;
  uint64_t timeNS{0};
  uint64_t durationNS{0};
  bool simple{false};
  int16_t reference{0}; // only used for BlockGroups
};

struct SourceSpec {
  std::string path;
  std::array<uint8_t, 16> uid{};
  uint64_t timecodeScale{NS};
  uint64_t trackNumber{7};
  std::vector<uint8_t> codecPrivate;
  uint64_t defaultDuration{0};
  std::vector<FrameSpec> frames;
  bool duplicateVideoTrack{false};
};

void addSimpleBlock(KaxCluster &cluster, const KaxTrackEntry &track, const FrameSpec &frame) {
  auto *block = new KaxSimpleBlock();
  block->SetParent(cluster);
  std::vector<uint8_t> copy = frame.payload; // DataBuffer takes a non-const pointer
  auto *buffer = new DataBuffer(copy.data(),
                                static_cast<uint32>(copy.size()), nullptr, true);
  block->AddFrame(track, frame.timeNS, *buffer, LACING_NONE);
  block->SetKeyframe(true);
  cluster.PushElement(*block);
}

void addBlockGroup(KaxCluster &cluster, const KaxTrackEntry &track, const FrameSpec &frame) {
  KaxBlockGroup *group = nullptr;
  std::vector<uint8_t> copy = frame.payload;
  auto *buffer = new DataBuffer(copy.data(),
                                static_cast<uint32>(copy.size()), nullptr, true);
  cluster.AddFrame(track, frame.timeNS, *buffer, group, LACING_NONE);
  group->SetBlockDuration(frame.durationNS);
  GetChild<KaxReferenceBlock>(*group).SetReferencedTimecode(frame.reference);
}

KaxTrackEntry &buildTrack(KaxTracks &tracks, uint64_t trackNumber,
                          const std::vector<uint8_t> &codecPrivate,
                          uint64_t defaultDuration, uint64_t scale) {
  auto &track = GetChild<KaxTrackEntry>(tracks);
  GetChild<KaxTrackNumber>(track).SetValue(trackNumber);
  GetChild<KaxTrackUID>(track).SetValue(TRACK_UID);
  GetChild<KaxTrackType>(track).SetValue(MATROSKA_TRACK_TYPE_VIDEO);
  GetChild<KaxCodecID>(track).SetValue("V_TEST");
  GetChild<KaxCodecPrivate>(track).CopyBuffer(codecPrivate.data(),
                                               static_cast<uint32>(codecPrivate.size()));
  GetChild<KaxTrackDefaultDuration>(track).SetValue(defaultDuration);
  track.SetGlobalTimecodeScale(scale);
  track.EnableLacing(false);
  auto &video = GetChild<KaxTrackVideo>(track);
  GetChild<KaxVideoPixelWidth>(video).SetValue(32);
  GetChild<KaxVideoPixelHeight>(video).SetValue(32);
  return track;
}

void buildSource(const SourceSpec &spec) {
  StdIOCallback io(spec.path.c_str(), MODE_CREATE);

  EbmlHead head;
  GetChild<EDocType>(head).SetValue("matroska");
  GetChild<EDocTypeVersion>(head).SetValue(4);
  GetChild<EDocTypeReadVersion>(head).SetValue(2);
  head.Render(io);

  KaxSegment segment;
  segment.SetSizeInfinite(false);

  auto &info = GetChild<KaxInfo>(segment);
  GetChild<KaxTimecodeScale>(info).SetValue(spec.timecodeScale);
  GetChild<KaxMuxingApp>(info).SetValueUTF8("ordered-test");
  GetChild<KaxWritingApp>(info).SetValueUTF8("ordered-test");
  GetChild<KaxSegmentUID>(info).CopyBuffer(spec.uid.data(), 16);

  auto &tracks = GetChild<KaxTracks>(segment);
  KaxTrackEntry &track = buildTrack(tracks, spec.trackNumber, spec.codecPrivate,
                                    spec.defaultDuration, spec.timecodeScale);
  if (spec.duplicateVideoTrack)
    buildTrack(tracks, spec.trackNumber + 100, spec.codecPrivate,
               spec.defaultDuration, spec.timecodeScale);

  auto &cluster = GetChild<KaxCluster>(segment);
  cluster.SetParent(segment);
  cluster.SetPreviousTimecode(0, static_cast<int64>(spec.timecodeScale));
  cluster.InitTimecode(0, spec.timecodeScale);
  GetChild<KaxClusterTimecode>(cluster).SetValue(0);
  for (const FrameSpec &frame : spec.frames) {
    if (frame.simple)
      addSimpleBlock(cluster, track, frame);
    else
      addBlockGroup(cluster, track, frame);
  }

  segment.Render(io);
  io.close();
}

void addChapter(KaxEditionEntry &edition, uint64_t chapterUID, uint64_t beginNS, uint64_t endNS,
                bool enabled, bool hidden, const std::array<uint8_t, 16> *segmentUID) {
  auto &atom = AddNewChild<KaxChapterAtom>(edition);
  GetChild<KaxChapterUID>(atom).SetValue(chapterUID);
  GetChild<KaxChapterTimeStart>(atom).SetValue(beginNS);
  GetChild<KaxChapterTimeEnd>(atom).SetValue(endNS);
  GetChild<KaxChapterFlagEnabled>(atom).SetValue(enabled ? 1u : 0u);
  GetChild<KaxChapterFlagHidden>(atom).SetValue(hidden ? 1u : 0u);
  if (segmentUID != nullptr)
    GetChild<KaxChapterSegmentUID>(atom).CopyBuffer(segmentUID->data(), 16);
}

//! Root source: edition 91 with enabled, hidden, disabled, repeated and reversed refs.
void buildRootSource(const SourceSpec &spec, const std::array<uint8_t, 16> &sourceBUID,
                     bool ordered = true) {
  StdIOCallback io(spec.path.c_str(), MODE_CREATE);

  EbmlHead head;
  GetChild<EDocType>(head).SetValue("matroska");
  GetChild<EDocTypeVersion>(head).SetValue(4);
  GetChild<EDocTypeReadVersion>(head).SetValue(2);
  head.Render(io);

  KaxSegment segment;
  segment.SetSizeInfinite(false);

  auto &info = GetChild<KaxInfo>(segment);
  GetChild<KaxTimecodeScale>(info).SetValue(spec.timecodeScale);
  GetChild<KaxMuxingApp>(info).SetValueUTF8("ordered-test");
  GetChild<KaxWritingApp>(info).SetValueUTF8("ordered-test");
  GetChild<KaxSegmentUID>(info).CopyBuffer(spec.uid.data(), 16);

  auto &tracks = GetChild<KaxTracks>(segment);
  KaxTrackEntry &track = buildTrack(tracks, spec.trackNumber, spec.codecPrivate,
                                    spec.defaultDuration, spec.timecodeScale);

  auto &cluster = GetChild<KaxCluster>(segment);
  cluster.SetParent(segment);
  cluster.SetPreviousTimecode(0, static_cast<int64>(spec.timecodeScale));
  cluster.InitTimecode(0, spec.timecodeScale);
  GetChild<KaxClusterTimecode>(cluster).SetValue(0);
  for (const FrameSpec &frame : spec.frames) {
    if (frame.simple)
      addSimpleBlock(cluster, track, frame);
    else
      addBlockGroup(cluster, track, frame);
  }

  auto &chapters = GetChild<KaxChapters>(segment);
  auto &edition = GetChild<KaxEditionEntry>(chapters);
  GetChild<KaxEditionUID>(edition).SetValue(EDITION_UID);
  GetChild<KaxEditionFlagOrdered>(edition).SetValue(ordered ? 1u : 0u);

  // Index 0: root A, [0, 120ms)
  addChapter(edition, 801, 0, 120 * NS, true, false, nullptr);
  // Index 1: hidden but still enabled, source B, [0, 40ms)
  addChapter(edition, 802, 0, 40 * NS, true, true, &sourceBUID);
  // Index 2: disabled, skipped while keeping its ordinal
  addChapter(edition, 803, 0, 40 * NS, false, false, nullptr);
  // Index 3: source B again, [40ms, 60ms)
  addChapter(edition, 804, 40 * NS, 60 * NS, true, false, &sourceBUID);
  // Index 4: back to root A (reversed, repeated reference), [120ms, 160ms)
  addChapter(edition, 805, 120 * NS, 160 * NS, true, false, nullptr);

  segment.Render(io);
  io.close();
}

//! Source whose Cluster is physically written before Info/Tracks/Chapters.
void buildPostClusterSource(const std::string &path) {
  StdIOCallback io(path.c_str(), MODE_CREATE);
  const uint64_t scale = NS;

  EbmlHead head;
  GetChild<EDocType>(head).SetValue("matroska");
  GetChild<EDocTypeVersion>(head).SetValue(4);
  GetChild<EDocTypeReadVersion>(head).SetValue(2);
  head.Render(io);

  KaxSegment segment;
  segment.SetSizeInfinite(false);

  auto &info = GetChild<KaxInfo>(segment);
  GetChild<KaxTimecodeScale>(info).SetValue(scale);
  GetChild<KaxMuxingApp>(info).SetValueUTF8("ordered-test");
  GetChild<KaxWritingApp>(info).SetValueUTF8("ordered-test");
  std::array<uint8_t, 16> uid{};
  uid.fill(0xC3);
  GetChild<KaxSegmentUID>(info).CopyBuffer(uid.data(), 16);

  auto &tracks = GetChild<KaxTracks>(segment);
  auto &track = buildTrack(tracks, 11, bytes(0x70, 5), 40 * NS, scale);

  auto &cluster = GetChild<KaxCluster>(segment);
  cluster.SetParent(segment);
  cluster.SetPreviousTimecode(0, static_cast<int64>(scale));
  cluster.InitTimecode(0, scale);
  GetChild<KaxClusterTimecode>(cluster).SetValue(0);
  addSimpleBlock(cluster, track, FrameSpec{bytes(0xC0, 12), 0, 40 * NS, true, 0});
  addSimpleBlock(cluster, track, FrameSpec{bytes(0xC1, 12), 40 * NS, 40 * NS, true, 0});

  auto &chapters = GetChild<KaxChapters>(segment);
  auto &edition = GetChild<KaxEditionEntry>(chapters);
  GetChild<KaxEditionUID>(edition).SetValue(EDITION_UID);
  GetChild<KaxEditionFlagOrdered>(edition).SetValue(1u);
  addChapter(edition, 901, 0, 80 * NS, true, false, nullptr);

  // Reorder the level 1 children so the Cluster is physically first.
  auto &level1 = segment.GetElementList();
  for (auto it = level1.begin(); it != level1.end(); ++it) {
    if (EbmlId(**it) == EBML_ID(KaxCluster)) {
      std::rotate(level1.begin(), it, it + 1);
      break;
    }
  }

  segment.Render(io);
  io.close();
}

struct Fixture {
  std::array<uint8_t, 16> uidA{};
  std::array<uint8_t, 16> uidB{};
  std::vector<uint8_t> privA{bytes(0x61, 6)};
  std::vector<uint8_t> privB{bytes(0x62, 6)};

  std::vector<uint8_t> pA0{bytes(0xA0, 12)};
  std::vector<uint8_t> pA1{bytes(0xA1, 12)};
  std::vector<uint8_t> pA2{bytes(0xA2, 12)};
  std::vector<uint8_t> pA3{bytes(0xA3, 12)};
  std::vector<uint8_t> pB0{bytes(0xB0, 12)};
  std::vector<uint8_t> pB1{bytes(0xB1, 12)};
  std::vector<uint8_t> pB2{bytes(0xB2, 12)};

  const std::string pathA{".task-build/ordered-A.mkv"};
  const std::string pathB{".task-build/ordered-B.mkv"};
  const std::string pathPost{".task-build/ordered-post.mkv"};

  void build() {
    uidA.fill(0xA1);
    uidB.fill(0xB2);

    SourceSpec a;
    a.path = pathA;
    a.uid = uidA;
    a.timecodeScale = NS;
    a.trackNumber = 7;
    a.codecPrivate = privA;
    a.defaultDuration = 40 * NS;
    a.frames = {
        {pA0, 0, 40 * NS, true, 0},        // SimpleBlock keyframe
        {pA1, 40 * NS, 40 * NS, false, -40}, // BlockGroup, backward reference
        {pA2, 80 * NS, 40 * NS, false, 0},   // BlockGroup, zero value reference
        {pA3, 120 * NS, 40 * NS, true, 0},   // SimpleBlock keyframe
    };
    buildRootSource(a, uidB);

    SourceSpec b;
    b.path = pathB;
    b.uid = uidB;
    b.timecodeScale = 2 * NS; // different time base
    b.trackNumber = 9;        // different track number
    b.codecPrivate = privB;
    b.defaultDuration = 20 * NS;
    b.frames = {
        {pB0, 0, 20 * NS, true, 0},       // SimpleBlock keyframe
        {pB1, 20 * NS, 20 * NS, false, -10}, // BlockGroup
        {pB2, 40 * NS, 20 * NS, true, 0}, // SimpleBlock keyframe
    };
    buildSource(b);

    buildPostClusterSource(pathPost);
  }

  std::vector<std::shared_ptr<IOCallback>> openSources(
      std::vector<std::shared_ptr<RecordedIO>> *recorders = nullptr) const {
    std::vector<std::shared_ptr<IOCallback>> out;
    auto ioA = std::make_shared<RecordedIO>(
        std::make_shared<StdIOCallback>(pathA.c_str(), MODE_READ));
    auto ioB = std::make_shared<RecordedIO>(
        std::make_shared<StdIOCallback>(pathB.c_str(), MODE_READ));
    if (recorders != nullptr)
      recorders->assign({ioA, ioB});
    out.push_back(ioA);
    out.push_back(ioB);
    return out;
  }
};

const Fixture &fx() {
  static Fixture fixture;
  static bool built = false;
  if (!built) {
    fixture.build();
    built = true;
  }
  return fixture;
}

using Reader = KaxOrderedReader;

bool openDefault(std::unique_ptr<Reader> &reader,
                 std::vector<std::shared_ptr<RecordedIO>> *recorders = nullptr) {
  return Reader::Open(fx().openSources(recorders), 0, EDITION_UID, TRACK_UID, reader);
}

// ---- linking group -------------------------------------------------------

int linkingFullProgram() {
  auto &f = fx();
  std::unique_ptr<Reader> r;
  TASK_CHECK(openDefault(r));
  TASK_CHECK(r->DurationNS() == 220 * NS);

  Reader::Packet p;
  // Chapter 0: source A, index 0, program start 0.
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok && p.kind == Reader::Kind::Config);
  TASK_CHECK(p.source_index == 0 && p.chapter_index == 0 && p.track_number == 7);
  TASK_CHECK(p.source_ns == 0 && p.program_ns == 0 && p.data == f.privA);
  TASK_CHECK(p.duration_ns == 0 && p.visible_begin_ns == 0 && p.visible_duration_ns == 0);
  TASK_CHECK(!p.keyframe);

  struct Expect {
    Reader::Kind kind;
    std::size_t source;
    std::size_t chapter;
    uint64_t track;
    uint64_t src, prog, dur, visBegin, visDur;
    bool kf;
    std::vector<uint8_t> data;
  };
  const Expect events[] = {
      {Reader::Kind::Frame, 0, 0, 7, 0, 0, 40 * NS, 0, 40 * NS, true, f.pA0},
      {Reader::Kind::Frame, 0, 0, 7, 40 * NS, 40 * NS, 40 * NS, 40 * NS, 40 * NS, false, f.pA1},
      {Reader::Kind::Frame, 0, 0, 7, 80 * NS, 80 * NS, 40 * NS, 80 * NS, 40 * NS, false, f.pA2},
      // Chapter 1: hidden chapter still plays, source B index 1.
      {Reader::Kind::Config, 1, 1, 9, 0, 120 * NS, 0, 0, 0, false, f.privB},
      {Reader::Kind::Frame, 1, 1, 9, 0, 120 * NS, 20 * NS, 120 * NS, 20 * NS, true, f.pB0},
      {Reader::Kind::Frame, 1, 1, 9, 20 * NS, 140 * NS, 20 * NS, 140 * NS, 20 * NS, false, f.pB1},
      // Chapter 3: source B again, config is republished.
      {Reader::Kind::Config, 1, 3, 9, 40 * NS, 160 * NS, 0, 0, 0, false, f.privB},
      {Reader::Kind::Frame, 1, 3, 9, 40 * NS, 160 * NS, 20 * NS, 160 * NS, 20 * NS, true, f.pB2},
      // Chapter 4: reversed/repeated reference back to source A.
      {Reader::Kind::Config, 0, 4, 7, 120 * NS, 180 * NS, 0, 0, 0, false, f.privA},
      {Reader::Kind::Frame, 0, 4, 7, 120 * NS, 180 * NS, 40 * NS, 180 * NS, 40 * NS, true, f.pA3},
  };

  for (const Expect &e : events) {
    TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok && p.kind == e.kind);
    TASK_CHECK(p.source_index == e.source && p.chapter_index == e.chapter &&
               p.track_number == e.track);
    TASK_CHECK(p.source_ns == e.src && p.program_ns == e.prog && p.duration_ns == e.dur);
    TASK_CHECK(p.visible_begin_ns == e.visBegin && p.visible_duration_ns == e.visDur);
    TASK_CHECK(p.keyframe == e.kf && p.data == e.data);
  }

  TASK_CHECK(r->ReadNext(p) == Reader::Status::End);
  return 0;
}

int linkingConfigsAndOrder() {
  auto &f = fx();
  std::unique_ptr<Reader> r;
  TASK_CHECK(openDefault(r));

  const std::size_t expectedSource[] = {0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0};
  const std::size_t expectedChapter[] = {0, 0, 0, 0, 1, 1, 1, 3, 3, 4, 4};
  Reader::Packet p;
  std::size_t configs = 0;
  for (std::size_t i = 0; i < 11; ++i) {
    TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok);
    TASK_CHECK(p.source_index == expectedSource[i]);
    TASK_CHECK(p.chapter_index == expectedChapter[i]);
    if (p.kind == Reader::Kind::Config) {
      ++configs;
      const bool sourceA = p.source_index == 0;
      TASK_CHECK(p.data == (sourceA ? f.privA : f.privB));
      TASK_CHECK(p.track_number == (sourceA ? 7u : 9u));
    }
  }
  TASK_CHECK(configs == 4); // one Config per chapter appearance
  TASK_CHECK(r->ReadNext(p) == Reader::Status::End);
  return 0;
}

int linkingZeroReferenceIsNotKeyframe() {
  std::unique_ptr<Reader> r;
  TASK_CHECK(openDefault(r));
  Reader::Packet p;
  bool sawZeroRef = false;
  while (r->ReadNext(p) == Reader::Status::Ok) {
    if (p.kind == Reader::Kind::Frame && p.source_ns == 80 * NS && p.source_index == 0) {
      sawZeroRef = true;
      TASK_CHECK(!p.keyframe); // ReferenceBlock value 0 still counts as a reference
    }
  }
  TASK_CHECK(sawZeroRef);
  return 0;
}

// ---- seek group ----------------------------------------------------------

int seekIntraFrame() {
  std::unique_ptr<Reader> r;
  TASK_CHECK(openDefault(r));
  Reader::Packet p;

  TASK_CHECK(r->Seek(60 * NS));
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok && p.kind == Reader::Kind::Config);

  // A0 is fully hidden preroll.
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok && p.kind == Reader::Kind::Frame);
  TASK_CHECK(p.source_ns == 0 && p.visible_begin_ns == 0 && p.visible_duration_ns == 0);

  // A1 is cut at the seek target.
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok);
  TASK_CHECK(p.source_ns == 40 * NS && p.visible_begin_ns == 60 * NS &&
             p.visible_duration_ns == 20 * NS);

  // A2 is untouched.
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok);
  TASK_CHECK(p.source_ns == 80 * NS && p.visible_begin_ns == 80 * NS &&
             p.visible_duration_ns == 40 * NS);
  return 0;
}

int seekCrossChapter() {
  std::unique_ptr<Reader> r;
  TASK_CHECK(openDefault(r));
  Reader::Packet p;

  TASK_CHECK(r->Seek(150 * NS)); // inside chapter 1 (source B), target source 30ms
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok && p.kind == Reader::Kind::Config);
  TASK_CHECK(p.chapter_index == 1);

  // B0 preroll is fully hidden.
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok);
  TASK_CHECK(p.source_index == 1 && p.source_ns == 0 && p.visible_duration_ns == 0);

  // B1 keeps only the part at/after 150ms (10ms visible).
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok);
  TASK_CHECK(p.source_ns == 20 * NS && p.visible_begin_ns == 150 * NS &&
             p.visible_duration_ns == 10 * NS);

  // Playback then continues into chapter 3.
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok && p.kind == Reader::Kind::Config);
  TASK_CHECK(p.chapter_index == 3);
  return 0;
}

int seekBoundaries() {
  std::unique_ptr<Reader> r;
  TASK_CHECK(openDefault(r));
  Reader::Packet p;

  // Seeking back to zero restarts the whole program.
  TASK_CHECK(r->Seek(0));
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok && p.kind == Reader::Kind::Config);
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok && p.source_ns == 0 &&
             p.visible_duration_ns == 40 * NS);

  // Out of range seeks fail without changing state.
  TASK_CHECK(!r->Seek(220 * NS + 1));
  TASK_CHECK(!r->Seek(UINT64_MAX));

  // Seeking exactly to the duration is legal and lands on End.
  TASK_CHECK(r->Seek(220 * NS));
  TASK_CHECK(r->ReadNext(p) == Reader::Status::End);

  // End stays End and leaves the packet untouched.
  Reader::Packet saved = p;
  TASK_CHECK(r->ReadNext(p) == Reader::Status::End);
  TASK_CHECK(p.kind == saved.kind && p.source_ns == saved.source_ns &&
             p.data == saved.data);
  return 0;
}

// ---- io group ------------------------------------------------------------

int ioOpenDoesNotCachePayloads() {
  auto &f = fx();
  std::vector<std::shared_ptr<RecordedIO>> recorders;
  std::unique_ptr<Reader> r;
  TASK_CHECK(Reader::Open(f.openSources(&recorders), 0, EDITION_UID, TRACK_UID, r));

  const std::size_t openReadsA = recorders[0]->ranges.size();
  const std::size_t openReadsB = recorders[1]->ranges.size();
  TASK_CHECK(openReadsA > 0 && openReadsB > 0);

  const std::vector<uint8_t> fileA = loadFile(f.pathA);
  const std::vector<uint8_t> fileB = loadFile(f.pathB);

  // During Open each frame payload can only be touched by the <=8 byte probe.
  const std::vector<uint8_t> payloadsA[] = {f.pA0, f.pA1, f.pA2, f.pA3};
  const std::vector<uint8_t> payloadsB[] = {f.pB0, f.pB1, f.pB2};

  // Distinct payload bytes covered by the recorded read ranges (union).
  auto coveredBytes = [](const std::vector<RecordedIO::Range> &ranges, std::size_t count,
                         std::uint64_t start, std::uint64_t length) {
    std::vector<std::pair<std::uint64_t, std::uint64_t>> intervals;
    for (std::size_t i = 0; i < count; ++i) {
      const std::uint64_t rs = ranges[i].offset;
      const std::uint64_t re = ranges[i].offset + ranges[i].length;
      if (re > start && rs < start + length)
        intervals.emplace_back(std::max(rs, start), std::min(re, start + length));
    }
    std::sort(intervals.begin(), intervals.end());
    std::uint64_t covered = 0;
    std::uint64_t curEnd = start;
    for (const auto &iv : intervals) {
      if (iv.second <= curEnd)
        continue;
      covered += iv.second - std::max(iv.first, curEnd);
      curEnd = iv.second;
    }
    return covered;
  };

  for (const auto &payload : payloadsA) {
    const std::uint64_t off = findOffset(fileA, payload);
    TASK_CHECK(off != UINT64_MAX);
    TASK_CHECK(coveredBytes(recorders[0]->ranges, openReadsA, off, payload.size()) <= 8);
  }
  for (const auto &payload : payloadsB) {
    const std::uint64_t off = findOffset(fileB, payload);
    TASK_CHECK(off != UINT64_MAX);
    TASK_CHECK(coveredBytes(recorders[1]->ranges, openReadsB, off, payload.size()) <= 8);
  }

  // After ReadNext the whole payload is re-read from disk.
  Reader::Packet p;
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok); // config
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok && p.data == f.pA0);
  TASK_CHECK(coveredBytes(recorders[0]->ranges, recorders[0]->ranges.size(),
                          findOffset(fileA, f.pA0), f.pA0.size()) == f.pA0.size());
  return 0;
}

int ioRetryAfterFailure() {
  std::vector<std::shared_ptr<RecordedIO>> recorders;
  std::unique_ptr<Reader> r;
  TASK_CHECK(Reader::Open(fx().openSources(&recorders), 0, EDITION_UID, TRACK_UID, r));

  Reader::Packet p;
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok); // config
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok); // first frame
  const Reader::Packet good = p;

  // Inject a short read: the frame read fails but state and packet are kept.
  recorders[0]->fault = true;
  const Reader::Status failed = r->ReadNext(p);
  TASK_CHECK(failed == Reader::Status::Error);
  TASK_CHECK(p.kind == good.kind && p.source_ns == good.source_ns &&
             p.program_ns == good.program_ns && p.data == good.data);

  // Once the IO is repaired the same event is returned.
  recorders[0]->fault = false;
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok);
  TASK_CHECK(p.kind == Reader::Kind::Frame && p.source_ns == 40 * NS &&
             p.data == fx().pA1);
  return 0;
}

int ioPostClusterMetadata() {
  std::vector<std::shared_ptr<IOCallback>> sources;
  auto io = std::make_shared<RecordedIO>(
      std::make_shared<StdIOCallback>(fx().pathPost.c_str(), MODE_READ));
  sources.push_back(io);

  std::unique_ptr<Reader> r;
  TASK_CHECK(Reader::Open(sources, 0, EDITION_UID, TRACK_UID, r));
  TASK_CHECK(r->DurationNS() == 80 * NS);

  Reader::Packet p;
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok && p.kind == Reader::Kind::Config);
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok && p.source_ns == 0 &&
             p.visible_duration_ns == 40 * NS && p.keyframe);
  TASK_CHECK(r->ReadNext(p) == Reader::Status::Ok && p.source_ns == 40 * NS &&
             p.visible_duration_ns == 40 * NS && p.keyframe);
  TASK_CHECK(r->ReadNext(p) == Reader::Status::End);
  return 0;
}

int ioRejectsInvalid() {
  auto &f = fx();

  // Missing source: only the root is provided, a chapter UID cannot resolve.
  {
    std::vector<std::shared_ptr<IOCallback>> onlyRoot;
    onlyRoot.push_back(std::make_shared<RecordedIO>(
        std::make_shared<StdIOCallback>(f.pathA.c_str(), MODE_READ)));
    std::unique_ptr<Reader> r;
    TASK_CHECK(!Reader::Open(onlyRoot, 0, EDITION_UID, TRACK_UID, r));
    TASK_CHECK(!r);
  }

  // Ambiguous SegmentUID: the same file opened twice.
  {
    std::vector<std::shared_ptr<IOCallback>> duplicated;
    duplicated.push_back(std::make_shared<RecordedIO>(
        std::make_shared<StdIOCallback>(f.pathA.c_str(), MODE_READ)));
    duplicated.push_back(std::make_shared<RecordedIO>(
        std::make_shared<StdIOCallback>(f.pathA.c_str(), MODE_READ)));
    std::unique_ptr<Reader> r;
    TASK_CHECK(!Reader::Open(duplicated, 0, EDITION_UID, TRACK_UID, r));
    TASK_CHECK(!r);
  }

  // Ambiguous TrackUID inside one source.
  {
    SourceSpec spec;
    spec.path = ".task-build/ordered-ambiguous-track.mkv";
    spec.uid = f.uidA;
    spec.codecPrivate = f.privA;
    spec.defaultDuration = 40 * NS;
    spec.duplicateVideoTrack = true;
    spec.frames = {{f.pA0, 0, 40 * NS, true, 0}};
    buildSource(spec);

    std::vector<std::shared_ptr<IOCallback>> sources;
    sources.push_back(std::make_shared<RecordedIO>(
        std::make_shared<StdIOCallback>(spec.path.c_str(), MODE_READ)));
    std::unique_ptr<Reader> r;
    TASK_CHECK(!Reader::Open(sources, 0, EDITION_UID, TRACK_UID, r));
    TASK_CHECK(!r);
  }

  // Non ordered edition.
  {
    const std::string path = ".task-build/ordered-not-ordered.mkv";
    SourceSpec spec;
    spec.path = path;
    spec.uid = f.uidA;
    spec.codecPrivate = f.privA;
    spec.defaultDuration = 40 * NS;
    spec.frames = {{f.pA0, 0, 40 * NS, true, 0}};
    buildRootSource(spec, f.uidB, /*ordered=*/false);

    std::vector<std::shared_ptr<IOCallback>> sources;
    sources.push_back(std::make_shared<RecordedIO>(
        std::make_shared<StdIOCallback>(path.c_str(), MODE_READ)));
    std::unique_ptr<Reader> r;
    TASK_CHECK(!Reader::Open(sources, 0, EDITION_UID, TRACK_UID, r));
    TASK_CHECK(!r);
  }
  return 0;
}

} // namespace

const task_case task_cases[] = {
    {"linking", "full_program", linkingFullProgram},
    {"linking", "configs_and_order", linkingConfigsAndOrder},
    {"linking", "zero_reference_not_keyframe", linkingZeroReferenceIsNotKeyframe},
    {"seek", "intra_frame", seekIntraFrame},
    {"seek", "cross_chapter", seekCrossChapter},
    {"seek", "boundaries", seekBoundaries},
    {"io", "open_no_payload_cache", ioOpenDoesNotCachePayloads},
    {"io", "retry_after_failure", ioRetryAfterFailure},
    {"io", "post_cluster_metadata", ioPostClusterMetadata},
    {"io", "rejects_invalid", ioRejectsInvalid},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
