// Runnable example: spool compressed frames to a backing store, then export the
// cluster to a re-readable Matroska file without decoding any media.
//
// Build (from the repository root):
//   c++ -std=c++17 -O1 -I. -Ivendor/libebml -Ivendor/utfcpp/source \
//       -Itask_support/include -include matroska/KaxFrameStore.h \
//       test/frame_store_example.cpp .task-build/libmedia.a -o .task-build/example
//   .task-build/example    # writes .task-build/frame-store-example.mkv

#include "matroska/KaxFrameStore.h"
#include "matroska/KaxBlock.h"
#include "matroska/KaxCluster.h"
#include "matroska/KaxCues.h"
#include "matroska/KaxSegment.h"
#include "matroska/KaxSemantic.h"
#include "matroska/KaxTracks.h"

#include <ebml/EbmlHead.h>
#include <ebml/MemIOCallback.h>
#include <ebml/StdIOCallback.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace libebml;
using namespace libmatroska;

namespace {

const std::uint64_t Scale = 1000000;

bool FreeFrame(const DataBuffer & buffer)
{
  delete [] const_cast<binary *>(buffer.Buffer());
  return true;
}

DataBuffer * MakeFrame(std::uint32_t seed, std::size_t size)
{
  auto * storage = new binary[size ? size : 1];
  for (std::size_t i = 0; i < size; ++i)
    storage[i] = static_cast<binary>((seed * 97u + i * 31u + 5u) & 0xFFu);
  return new DataBuffer(storage, static_cast<std::uint32_t>(size), FreeFrame, false);
}

void WriteHead(StdIOCallback & output)
{
  EbmlHead head;
  GetChild<EDocType>(head).SetValue("matroska");
  GetChild<EDocTypeVersion>(head).SetValue(4);
  GetChild<EDocTypeReadVersion>(head).SetValue(2);
  head.Render(output);
}

// Write a finite-size Segment header. KaxSegment leaves its size unknown, and
// unknown-size masters are written with a zero size marker by this libebml
// version, so the size is encoded here from the payload that follows.
void WriteSegmentHead(StdIOCallback & output, std::uint64_t payloadSize)
{
  const binary id[] = {0x18, 0x53, 0x80, 0x67};
  output.writeFully(id, sizeof(id));

  const unsigned int codedSize = CodedSizeLength(payloadSize, 0, true);
  binary size[8];
  CodedValueLength(payloadSize, codedSize, size);
  output.writeFully(size, codedSize);
}

} // namespace

int main()
{
  try {
    const char * const path = ".task-build/frame-store-example.mkv";

    KaxTrackEntry track;
    track.SetGlobalTimestampScale(Scale);
    GetChild<KaxTrackNumber>(track).SetValue(1);
    GetChild<KaxTrackUID>(track).SetValue(1);
    GetChild<KaxTrackType>(track).SetValue(track_video);
    GetChild<KaxCodecID>(track).SetValue("V_UNCOMPRESSED");
    track.EnableLacing(true);

    KaxCues cues;
    cues.SetGlobalTimestampScale(Scale);

    KaxCluster cluster;
    cluster.SetPreviousTimestamp(0, Scale);
    GetChild<KaxClusterTimestamp>(cluster).SetValue(1);

    // three compressed frames of very different sizes
    const std::size_t sizes[] = {300, 70000, 21};
    std::uint64_t timestamp = 1000000;
    for (std::size_t i = 0; i < 3; ++i) {
      DataBuffer * buffer = MakeFrame(static_cast<std::uint32_t>(i + 1), sizes[i]);
      KaxBlockGroup * group = nullptr;
      cluster.AddFrame(track, timestamp, *buffer, group, LACING_EBML);
      timestamp += 1000000;
    }

    // move the payloads out of memory; the block objects stay behind
    auto backing = std::make_shared<StdIOCallback>(".task-build/frame-store-example.frames", MODE_CREATE);
    auto store = std::make_shared<KaxFrameStore>(backing);
    if (!cluster.SpoolFrames(store))
      throw std::runtime_error("SpoolFrames failed");

    auto frames = backing->getFilePointer();
    std::printf("spooled %llu bytes to the backing store\n",
                static_cast<unsigned long long>(store->CommittedSize()));
    if (frames == 0)
      throw std::runtime_error("the backing store stayed empty");
    // the backing stream must stay open: the cluster reads it during Render

    // export the cluster from the backing store
    StdIOCallback output(path, MODE_CREATE);
    KaxSegment segment;

    KaxTracks & tracks = GetChild<KaxTracks>(segment);
    KaxTrackEntry & stored = GetChild<KaxTrackEntry>(tracks);
    stored.SetGlobalTimestampScale(Scale);
    GetChild<KaxTrackNumber>(stored).SetValue(1);
    GetChild<KaxTrackUID>(stored).SetValue(1);
    GetChild<KaxTrackType>(stored).SetValue(track_video);
    GetChild<KaxCodecID>(stored).SetValue("V_UNCOMPRESSED");
    stored.EnableLacing(true);

    KaxInfo & info = GetChild<KaxInfo>(segment);
    GetChild<KaxTimestampScale>(info).SetValue(Scale);
    GetChild<KaxMuxingApp>(info).SetValue("libmatroska frame_store_example");
    GetChild<KaxWritingApp>(info).SetValue("libmatroska frame_store_example");

    // render the segment payload first so its size can be written up front
    MemIOCallback body;
    tracks.Render(body);
    info.Render(body);

    // the cluster's parent is this segment; rendering pulls the frame bytes
    // from the backing store without decoding them
    cluster.SetParent(segment);
    cluster.Render(body, cues);
    cues.Render(body);

    WriteHead(output);
    WriteSegmentHead(output, body.getFilePointer());
    output.writeFully(body.GetDataBuffer(), body.getFilePointer());
    output.close();

    std::puts("EXAMPLE_WROTE .task-build/frame-store-example.mkv");
    return 0;
  } catch (const std::exception & e) {
    std::fprintf(stderr, "frame_store_example: %s\n", e.what());
    return 1;
  }
}
