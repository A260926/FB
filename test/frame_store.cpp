// Tests for KaxFrameStore / KaxCluster::SpoolFrames.
// Case registration and TASK_CHECK follow task_support/check.h; there is no main.

#include "matroska/KaxFrameStore.h"
#include "matroska/KaxBlock.h"
#include "matroska/KaxBlockData.h"
#include "matroska/KaxCluster.h"
#include "matroska/KaxCues.h"
#include "matroska/KaxCuesData.h"
#include "matroska/KaxSegment.h"
#include "matroska/KaxSemantic.h"
#include "matroska/KaxTracks.h"

#include <ebml/IOCallback.h>
#include <ebml/MemIOCallback.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

#include "task_support/check.h"

using namespace libebml;
using namespace libmatroska;

namespace {

// ---------------------------------------------------------------------------
// deterministic frame payloads and release accounting
// ---------------------------------------------------------------------------

int g_freed = 0;

bool ReleaseCallback(const DataBuffer & buffer)
{
  ++g_freed;
  delete [] const_cast<binary *>(buffer.Buffer());
  return true;
}

DataBuffer * MakeBuffer(const std::vector<binary> & bytes)
{
  auto * storage = new binary[bytes.size() ? bytes.size() : 1];
  if (!bytes.empty())
    memcpy(storage, bytes.data(), bytes.size());
  return new DataBuffer(storage, static_cast<std::uint32_t>(bytes.size()), ReleaseCallback, false);
}

std::vector<binary> MakeFrame(std::uint32_t seed, std::size_t size)
{
  std::vector<binary> result(size);
  for (std::size_t i = 0; i < size; ++i)
    result[i] = static_cast<binary>((seed * 131u + i * 17u + (i >> 7) * 29u + 7u) & 0xFFu);
  return result;
}

// ---------------------------------------------------------------------------
// in-memory stream with fault injection
// ---------------------------------------------------------------------------

struct TestStream : IOCallback
{
  std::vector<binary> bytes;
  std::uint64_t pos{0};

  // read observation
  std::size_t readCalls{0};
  std::size_t maxReadRequest{0};

  // write observation
  std::size_t writeCalls{0};
  std::size_t maxWriteRequest{0};

  // fault injection
  bool throwOnRead{false};
  bool throwOnWrite{false};
  bool throwOnSeek{false};
  bool shortRead{false};
  std::size_t writeBudget{std::numeric_limits<std::size_t>::max()};

  void ResetObservation()
  {
    readCalls = 0;
    maxReadRequest = 0;
    writeCalls = 0;
    maxWriteRequest = 0;
  }

  void ResetFaults()
  {
    throwOnRead = throwOnWrite = throwOnSeek = shortRead = false;
    writeBudget = std::numeric_limits<std::size_t>::max();
  }

  std::size_t read(void * buffer, std::size_t size) override
  {
    ++readCalls;
    maxReadRequest = std::max(maxReadRequest, size);
    if (throwOnRead)
      throw std::runtime_error("injected read failure");
    if (size == 0 || pos >= bytes.size())
      return 0;
    std::size_t take = std::min<std::size_t>(size, bytes.size() - static_cast<std::size_t>(pos));
    if (shortRead && take == size && take > 1)
      take -= 1;
    memcpy(buffer, bytes.data() + pos, take);
    pos += take;
    return take;
  }

  void setFilePointer(std::int64_t offset, seek_mode mode = seek_beginning) override
  {
    if (throwOnSeek)
      throw std::runtime_error("injected seek failure");
    std::int64_t target;
    if (mode == seek_beginning)
      target = offset;
    else if (mode == seek_current)
      target = static_cast<std::int64_t>(pos) + offset;
    else
      target = static_cast<std::int64_t>(bytes.size()) + offset;
    if (target < 0)
      throw std::runtime_error("seek before start");
    pos = static_cast<std::uint64_t>(target);
  }

  std::size_t write(const void * buffer, std::size_t size) override
  {
    ++writeCalls;
    maxWriteRequest = std::max(maxWriteRequest, size);
    if (throwOnWrite)
      throw std::runtime_error("injected write failure");
    if (writeBudget == 0)
      return 0;
    const std::size_t allowed = std::min(size, writeBudget);
    if (pos + allowed > bytes.size())
      bytes.resize(static_cast<std::size_t>(pos) + allowed);
    memcpy(bytes.data() + pos, buffer, allowed);
    pos += allowed;
    writeBudget -= allowed;
    return allowed;
  }

  std::uint64_t getFilePointer() override { return pos; }
  void close() override {}
};

// ---------------------------------------------------------------------------
// fixtures
// ---------------------------------------------------------------------------

const std::uint64_t Scale = 1000000;

struct Fixture
{
  KaxTrackEntry track;
  KaxSegment segment;
  KaxCues cues;
  KaxCluster cluster;

  explicit Fixture(std::uint64_t scale = Scale)
  {
    track.SetGlobalTimestampScale(scale);
    GetChild<KaxTrackNumber>(track).SetValue(1);
    track.EnableLacing(true);
    cues.SetGlobalTimestampScale(scale);
    cluster.SetPreviousTimestamp(0, scale);
    GetChild<KaxClusterTimestamp>(cluster).SetValue(1);
    cluster.SetParent(segment);
  }
};

KaxBlockGroup * AddFrame(Fixture & fixture, std::uint64_t timestamp,
                         const std::vector<binary> & bytes, LacingType lacing,
                         KaxBlockGroup * past = nullptr)
{
  DataBuffer * buffer = MakeBuffer(bytes);
  KaxBlockGroup * group = nullptr;
  if (past)
    fixture.cluster.AddFrame(fixture.track, timestamp, *buffer, group, *past, lacing);
  else
    fixture.cluster.AddFrame(fixture.track, timestamp, *buffer, group, lacing);
  return group;
}

std::vector<binary> RenderCluster(Fixture & fixture)
{
  MemIOCallback output;
  fixture.segment.WriteHead(output, 5);
  fixture.cluster.SetParent(fixture.segment);
  fixture.cluster.Render(output, fixture.cues);
  return std::vector<binary>(output.GetDataBuffer(),
                             output.GetDataBuffer() + output.getFilePointer());
}

void RenderClusterTo(Fixture & fixture, IOCallback & output)
{
  fixture.segment.WriteHead(output, 5);
  fixture.cluster.SetParent(fixture.segment);
  fixture.cluster.Render(output, fixture.cues);
}

KaxInternalBlock & FirstBlock(KaxCluster & cluster)
{
  for (auto * element : cluster.GetElementList()) {
    if (EbmlId(*element) == EBML_ID(KaxBlockGroup)) {
      auto & group = *static_cast<KaxBlockGroup *>(element);
      return static_cast<KaxInternalBlock &>(group);
    }
  }
  throw std::runtime_error("cluster has no block group");
}

// ---------------------------------------------------------------------------
// independent Matroska / block / lace parser
// ---------------------------------------------------------------------------

struct ParsedBlock
{
  std::uint16_t track{0};
  std::int16_t relativeTimestamp{0};
  int lacing{0};
  bool keyframe{false};
  bool invisible{false};
  unsigned references{0};
  bool hasDuration{false};
  std::uint64_t duration{0};
  std::vector<std::vector<binary>> frames;
};

struct ParsedCluster
{
  std::uint64_t timestamp{0};
  std::vector<ParsedBlock> blocks;
};

struct Elem
{
  std::uint64_t id{0};
  std::size_t start{0};
  std::size_t end{0};
};

bool ReadVint(const std::vector<binary> & data, std::size_t & pos, std::size_t limit,
              bool isId, std::uint64_t & value, unsigned & length, bool & unknown)
{
  unknown = false;
  if (pos >= limit || pos >= data.size())
    return false;
  const binary first = data[pos];
  if (first == 0)
    return false;
  unsigned n = 1;
  binary mask = 0x80;
  while (!(first & mask)) {
    mask >>= 1;
    ++n;
    if (n > 8)
      return false;
  }
  if (pos + n > limit)
    return false;
  if (isId) {
    std::uint64_t result = 0;
    for (unsigned i = 0; i < n; ++i)
      result = (result << 8) | data[pos + i];
    value = result;
  } else {
    std::uint64_t result = first & static_cast<binary>(mask - 1);
    for (unsigned i = 1; i < n; ++i)
      result = (result << 8) | data[pos + i];
    if (n < 8)
      unknown = result == ((std::uint64_t(1) << (7 * n)) - 1);
    value = result;
  }
  length = n;
  pos += n;
  return true;
}

bool ReadElem(const std::vector<binary> & data, std::size_t & pos, std::size_t limit, Elem & elem)
{
  std::uint64_t id = 0, size = 0;
  unsigned idLen = 0, sizeLen = 0;
  bool unknown = false;
  if (!ReadVint(data, pos, limit, true, id, idLen, unknown))
    return false;
  if (!ReadVint(data, pos, limit, false, size, sizeLen, unknown))
    return false;
  elem.id = id;
  elem.start = pos;
  if (unknown)
    elem.end = std::min(limit, data.size());
  else {
    if (size > limit - pos)
      throw std::runtime_error("element payload runs past its parent");
    elem.end = pos + static_cast<std::size_t>(size);
  }
  pos = elem.end;
  return true;
}

std::vector<binary> Payload(const std::vector<binary> & data, const Elem & elem)
{
  return std::vector<binary>(data.begin() + elem.start, data.begin() + elem.end);
}

std::uint64_t ReadUInt(const std::vector<binary> & data, const Elem & elem)
{
  std::uint64_t value = 0;
  for (std::size_t i = elem.start; i < elem.end; ++i)
    value = (value << 8) | data[i];
  return value;
}

ParsedBlock ParseBlock(const std::vector<binary> & data, std::size_t begin, std::size_t end)
{
  ParsedBlock block;
  std::size_t pos = begin;
  if (pos >= end)
    throw std::runtime_error("empty block");
  if (data[pos] & 0x80) {
    block.track = data[pos] & 0x7F;
    ++pos;
  } else {
    if (pos + 1 >= end)
      throw std::runtime_error("truncated track number");
    block.track = static_cast<std::uint16_t>(((data[pos] & 0x3F) << 8) | data[pos + 1]);
    pos += 2;
  }
  if (pos + 3 > end)
    throw std::runtime_error("truncated block header");
  block.relativeTimestamp = static_cast<std::int16_t>((data[pos] << 8) | data[pos + 1]);
  pos += 2;
  const unsigned flags = data[pos++];
  block.keyframe = (flags & 0x80) != 0;
  block.invisible = (flags & 0x08) != 0;
  block.lacing = (flags & 0x06) >> 1;

  if (block.lacing == 0) {
    block.frames.push_back(std::vector<binary>(data.begin() + pos, data.begin() + end));
    return block;
  }

  if (pos >= end)
    throw std::runtime_error("missing lace count");
  const std::size_t laceCount = data[pos++]; // number of additional laces
  const std::size_t frameCount = laceCount + 1;
  std::vector<std::size_t> sizes(frameCount, 0);
  std::size_t totalSize = 0;

  if (block.lacing == 1) { // Xiph
    for (std::size_t i = 0; i < laceCount; ++i) {
      std::size_t size = 0;
      while (true) {
        if (pos >= end)
          throw std::runtime_error("truncated Xiph lace size");
        const binary value = data[pos++];
        size += value;
        if (value != 0xFF)
          break;
      }
      sizes[i] = size;
      totalSize += size;
    }
  } else if (block.lacing == 3) { // EBML
    std::uint64_t value = 0;
    unsigned length = 0;
    bool unknown = false;
    if (!ReadVint(data, pos, end, false, value, length, unknown) || unknown)
      throw std::runtime_error("invalid EBML lace size");
    sizes[0] = static_cast<std::size_t>(value);
    totalSize += sizes[0];
    for (std::size_t i = 1; i < laceCount; ++i) {
      if (!ReadVint(data, pos, end, false, value, length, unknown) || unknown)
        throw std::runtime_error("invalid EBML signed lace size");
      const std::int64_t shift = (std::int64_t(1) << (7 * length - 1)) - 1;
      const std::int64_t difference = static_cast<std::int64_t>(value) - shift;
      const std::int64_t next = static_cast<std::int64_t>(sizes[i - 1]) + difference;
      if (next <= 0)
        throw std::runtime_error("invalid EBML lace size delta");
      sizes[i] = static_cast<std::size_t>(next);
      totalSize += sizes[i];
    }
  } else if (block.lacing == 2) { // fixed
    const std::size_t remaining = end - pos;
    if (remaining % frameCount != 0)
      throw std::runtime_error("fixed lace payload is not divisible");
    for (std::size_t i = 0; i < frameCount; ++i)
      sizes[i] = remaining / frameCount;
    totalSize = remaining;
    // every size is already known, including the last one
    for (std::size_t i = 0; i < frameCount; ++i) {
      block.frames.emplace_back(data.begin() + pos, data.begin() + pos + sizes[i]);
      pos += sizes[i];
    }
    if (pos != end)
      throw std::runtime_error("fixed lace did not consume the block payload");
    return block;
  } else {
    throw std::runtime_error("unknown lacing type");
  }

  if (totalSize > end - pos)
    throw std::runtime_error("lace sizes exceed the block payload");
  sizes[frameCount - 1] = end - pos - totalSize;

  for (std::size_t i = 0; i < frameCount; ++i) {
    if (sizes[i] > end - pos)
      throw std::runtime_error("truncated laced frame");
    block.frames.emplace_back(data.begin() + pos, data.begin() + pos + sizes[i]);
    pos += sizes[i];
  }
  if (pos != end)
    throw std::runtime_error("lace did not consume the block payload");
  return block;
}

ParsedCluster ParseClusterRange(const std::vector<binary> & data, std::size_t begin, std::size_t end)
{
  ParsedCluster cluster;
  std::size_t pos = begin;
  while (pos < end) {
    Elem elem;
    if (!ReadElem(data, pos, end, elem))
      break;
    if (elem.id == 0xE7) { // ClusterTimestamp
      cluster.timestamp = ReadUInt(data, elem);
    } else if (elem.id == 0xA3) { // SimpleBlock
      cluster.blocks.push_back(ParseBlock(data, elem.start, elem.end));
    } else if (elem.id == 0xA0) { // BlockGroup
      ParsedBlock block;
      std::size_t childPos = elem.start;
      while (childPos < elem.end) {
        Elem child;
        if (!ReadElem(data, childPos, elem.end, child))
          break;
        if (child.id == 0xA1) { // Block
          block = ParseBlock(data, child.start, child.end);
        } else if (child.id == 0xFB) { // ReferenceBlock
          ++block.references;
        } else if (child.id == 0x9B) { // BlockDuration
          block.hasDuration = true;
          block.duration = ReadUInt(data, child);
        }
      }
      cluster.blocks.push_back(block);
    }
  }
  return cluster;
}

ParsedCluster ParseFirstCluster(const std::vector<binary> & data)
{
  std::size_t pos = 0;
  while (pos < data.size()) {
    Elem elem;
    if (!ReadElem(data, pos, data.size(), elem))
      break;
    if (elem.id == 0x1F43B675) // Cluster
      return ParseClusterRange(data, elem.start, elem.end);
    if (elem.id == 0x18538067) { // Segment
      std::size_t childPos = elem.start;
      while (childPos < elem.end) {
        Elem child;
        if (!ReadElem(data, childPos, elem.end, child))
          break;
        if (child.id == 0x1F43B675)
          return ParseClusterRange(data, child.start, child.end);
      }
    }
  }
  throw std::runtime_error("no cluster found");
}

std::vector<std::vector<binary>> FlattenFrames(const ParsedCluster & cluster)
{
  std::vector<std::vector<binary>> result;
  for (const auto & block : cluster.blocks)
    for (const auto & frame : block.frames)
      result.push_back(frame);
  return result;
}

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------

std::shared_ptr<TestStream> NewBacking(std::shared_ptr<KaxFrameStore> & store)
{
  auto stream = std::make_shared<TestStream>();
  store = std::make_shared<KaxFrameStore>(stream);
  return stream;
}

#define CASE_BEGIN try {
#define CASE_END } catch (...) { return 1; }

// ---------------------------------------------------------------------------
// transaction group
// ---------------------------------------------------------------------------

int CaseSuccessReleaseEqual()
{
  CASE_BEGIN
    g_freed = 0;
    Fixture fixture;
    const auto frame1 = MakeFrame(1, 5);
    const auto frame2 = MakeFrame(2, 300);
    AddFrame(fixture, 1000000, frame1, LACING_XIPH);
    AddFrame(fixture, 2000000, frame2, LACING_XIPH);

    // resident GetBuffer keeps working
    auto & residentBlock = FirstBlock(fixture.cluster);
    TASK_CHECK(residentBlock.NumberFrames() == 2);
    TASK_CHECK(residentBlock.GetBuffer(0).Size() == frame1.size());
    TASK_CHECK(memcmp(residentBlock.GetBuffer(0).Buffer(), frame1.data(), frame1.size()) == 0);
    TASK_CHECK(residentBlock.GetBuffer(1).Size() == frame2.size());

    const auto expected = RenderCluster(fixture);

    std::shared_ptr<KaxFrameStore> store;
    auto stream = NewBacking(store);
    TASK_CHECK(fixture.cluster.SpoolFrames(store));
    TASK_CHECK(g_freed == 2);
    TASK_CHECK(store->CommittedSize() == frame1.size() + frame2.size());
    TASK_CHECK(stream->bytes.size() == frame1.size() + frame2.size());

    // spooled frames refuse to become resident again
    bool threw = false;
    try {
      (void)residentBlock.GetBuffer(0);
    } catch (const std::logic_error &) {
      threw = true;
    }
    TASK_CHECK(threw);

    // repeated spooling does not rewrite the old frames
    const std::size_t committed = store->CommittedSize();
    TASK_CHECK(fixture.cluster.SpoolFrames(store));
    TASK_CHECK(store->CommittedSize() == committed);
    TASK_CHECK(g_freed == 2);

    const auto after = RenderCluster(fixture);
    TASK_CHECK(after == expected);

    const auto parsed = ParseFirstCluster(after);
    TASK_CHECK(parsed.blocks.size() == 1);
    TASK_CHECK(parsed.blocks[0].track == 1);
    TASK_CHECK(parsed.blocks[0].frames.size() == 2);
    TASK_CHECK(parsed.blocks[0].frames[0] == frame1);
    TASK_CHECK(parsed.blocks[0].frames[1] == frame2);
    const std::uint64_t firstTimestamp =
      (parsed.timestamp + static_cast<std::int64_t>(parsed.blocks[0].relativeTimestamp)) * Scale;
    TASK_CHECK(firstTimestamp == 1000000);

    // second export after the store is gone succeeds because the block owns it
    store.reset();
    stream.reset();
    TASK_CHECK(RenderCluster(fixture) == expected);
    return 0;
  CASE_END
}

int CaseFailureKeepsResident()
{
  CASE_BEGIN
    g_freed = 0;
    Fixture fixture;
    const auto frame1 = MakeFrame(3, 41);
    const auto frame2 = MakeFrame(4, 257);
    AddFrame(fixture, 1000000, frame1, LACING_EBML);
    AddFrame(fixture, 2000000, frame2, LACING_EBML);

    const auto expected = RenderCluster(fixture);

    // a short write must fail without releasing anything
    std::shared_ptr<KaxFrameStore> store;
    auto stream = NewBacking(store);
    stream->writeBudget = 17;
    TASK_CHECK(!fixture.cluster.SpoolFrames(store));
    TASK_CHECK(g_freed == 0);
    TASK_CHECK(store->CommittedSize() == 0);
    TASK_CHECK(RenderCluster(fixture) == expected);

    // the same cluster can be retried once the stream works again
    stream->ResetFaults();
    TASK_CHECK(fixture.cluster.SpoolFrames(store));
    TASK_CHECK(g_freed == 2);
    TASK_CHECK(store->CommittedSize() == frame1.size() + frame2.size());
    TASK_CHECK(RenderCluster(fixture) == expected);

    const auto parsed = ParseFirstCluster(expected);
    TASK_CHECK(FlattenFrames(parsed) == std::vector<std::vector<binary>>({frame1, frame2}));

    // a stream that throws while writing behaves the same
    g_freed = 0;
    Fixture throwing;
    const auto frameA = MakeFrame(5, 64);
    const auto frameB = MakeFrame(6, 64);
    AddFrame(throwing, 1000000, frameA, LACING_FIXED);
    AddFrame(throwing, 2000000, frameB, LACING_FIXED);
    const auto throwingExpected = RenderCluster(throwing);

    std::shared_ptr<KaxFrameStore> throwingStore;
    auto throwingStream = NewBacking(throwingStore);
    throwingStream->throwOnWrite = true;
    TASK_CHECK(!throwing.cluster.SpoolFrames(throwingStore));
    TASK_CHECK(g_freed == 0);
    TASK_CHECK(RenderCluster(throwing) == throwingExpected);
    throwingStream->ResetFaults();
    TASK_CHECK(throwing.cluster.SpoolFrames(throwingStore));
    TASK_CHECK(g_freed == 2);
    TASK_CHECK(RenderCluster(throwing) == throwingExpected);
    return 0;
  CASE_END
}

int CaseSeekFailureKeepsResident()
{
  CASE_BEGIN
    g_freed = 0;
    // put something in the store first, then force a seek before appending
    std::shared_ptr<KaxFrameStore> store;
    auto stream = NewBacking(store);

    Fixture first;
    const auto frameA = MakeFrame(7, 100);
    AddFrame(first, 1000000, frameA, LACING_NONE);
    const auto firstExpected = RenderCluster(first);
    TASK_CHECK(first.cluster.SpoolFrames(store));
    TASK_CHECK(g_freed == 1);
    const std::uint64_t committed = store->CommittedSize();

    Fixture second;
    const auto frameB = MakeFrame(8, 200);
    AddFrame(second, 3000000, frameB, LACING_NONE);
    const auto secondExpected = RenderCluster(second);

    // force the store stream away from its end so a seek is required
    stream->pos = 0;
    stream->throwOnSeek = true;
    TASK_CHECK(!second.cluster.SpoolFrames(store));
    TASK_CHECK(g_freed == 1);
    TASK_CHECK(store->CommittedSize() == committed);
    TASK_CHECK(RenderCluster(second) == secondExpected);

    stream->ResetFaults();
    TASK_CHECK(second.cluster.SpoolFrames(store));
    TASK_CHECK(g_freed == 2);
    TASK_CHECK(store->CommittedSize() == committed + frameB.size());
    TASK_CHECK(RenderCluster(second) == secondExpected);
    TASK_CHECK(RenderCluster(first) == firstExpected);
    return 0;
  CASE_END
}

int CaseForeignAndNullStore()
{
  CASE_BEGIN
    g_freed = 0;
    Fixture fixture;
    const auto frameA = MakeFrame(9, 50);
    AddFrame(fixture, 1000000, frameA, LACING_NONE);

    std::shared_ptr<KaxFrameStore> storeA;
    auto streamA = NewBacking(storeA);
    TASK_CHECK(fixture.cluster.SpoolFrames(storeA));
    TASK_CHECK(g_freed == 1);

    // a frame added afterwards starts a fresh block
    const auto frameB = MakeFrame(10, 70);
    AddFrame(fixture, 2000000, frameB, LACING_NONE);
    const auto expected = RenderCluster(fixture);

    std::shared_ptr<KaxFrameStore> storeB;
    auto streamB = NewBacking(storeB);
    TASK_CHECK(!fixture.cluster.SpoolFrames(storeB));
    TASK_CHECK(g_freed == 1);
    TASK_CHECK(storeB->CommittedSize() == 0 && streamB->bytes.empty());
    TASK_CHECK(RenderCluster(fixture) == expected);

    TASK_CHECK(!fixture.cluster.SpoolFrames(std::shared_ptr<KaxFrameStore>()));
    TASK_CHECK(g_freed == 1);
    TASK_CHECK(RenderCluster(fixture) == expected);

    // retrying with the original store only moves the new frame
    const std::uint64_t committed = storeA->CommittedSize();
    TASK_CHECK(fixture.cluster.SpoolFrames(storeA));
    TASK_CHECK(g_freed == 2);
    TASK_CHECK(storeA->CommittedSize() == committed + frameB.size());
    TASK_CHECK(RenderCluster(fixture) == expected);

    const auto parsed = ParseFirstCluster(expected);
    TASK_CHECK(parsed.blocks.size() == 2);
    TASK_CHECK(FlattenFrames(parsed) == std::vector<std::vector<binary>>({frameA, frameB}));
    return 0;
  CASE_END
}

int CaseAppendAfterSpool()
{
  CASE_BEGIN
    g_freed = 0;
    Fixture fixture;
    const auto frameA = MakeFrame(11, 60);
    AddFrame(fixture, 1000000, frameA, LACING_XIPH);
    const auto expected = RenderCluster(fixture);

    std::shared_ptr<KaxFrameStore> store;
    auto stream = NewBacking(store);
    TASK_CHECK(fixture.cluster.SpoolFrames(store));
    TASK_CHECK(g_freed == 1);
    const std::uint64_t committed = store->CommittedSize();

    // must not be appended to the lace that was moved out
    const auto frameB = MakeFrame(12, 33);
    AddFrame(fixture, 2000000, frameB, LACING_XIPH);
    TASK_CHECK(fixture.cluster.SpoolFrames(store));
    TASK_CHECK(g_freed == 2);
    TASK_CHECK(store->CommittedSize() == committed + frameB.size());

    // another call has nothing left to move
    TASK_CHECK(fixture.cluster.SpoolFrames(store));
    TASK_CHECK(store->CommittedSize() == committed + frameB.size());

    const auto rendered = RenderCluster(fixture);
    const auto parsed = ParseFirstCluster(rendered);
    TASK_CHECK(parsed.blocks.size() == 2);
    TASK_CHECK(parsed.blocks[0].frames.size() == 1);
    TASK_CHECK(parsed.blocks[0].frames[0] == frameA);
    TASK_CHECK(parsed.blocks[1].frames.size() == 1);
    TASK_CHECK(parsed.blocks[1].frames[0] == frameB);
    TASK_CHECK((parsed.timestamp + static_cast<std::int64_t>(parsed.blocks[1].relativeTimestamp)) * Scale == 2000000);

    // the untouched first render is not required to match, but the old block is intact
    TASK_CHECK(expected.size() > 0);
    return 0;
  CASE_END
}

struct BlobFixture
{
  KaxTrackEntry track;
  KaxSegment segment;
  KaxCues cues;
  KaxCluster cluster;
  // deliberately leaked: the cluster takes ownership of the rendered element
  // while the blob still owns it too (pre-existing libmatroska design)
  std::vector<KaxBlockBlob *> blobs;

  explicit BlobFixture(bool simple)
    :simpleMode(simple)
  {
    track.SetGlobalTimestampScale(Scale);
    GetChild<KaxTrackNumber>(track).SetValue(1);
    track.EnableLacing(true);
    cues.SetGlobalTimestampScale(Scale);
    // the blob path does not feed the cluster timestamp, so initialize it here
    cluster.InitTimestamp(1, Scale);
    cluster.SetParent(segment);
  }

  void Add(const std::uint64_t timestamp, const std::vector<binary> & bytes, LacingType lacing)
  {
    auto * blob = new KaxBlockBlob(simpleMode ? BLOCK_BLOB_ALWAYS_SIMPLE : BLOCK_BLOB_NO_SIMPLE);
    blob->SetParent(cluster);
    DataBuffer * buffer = MakeBuffer(bytes);
    blob->AddFrameAuto(track, timestamp, *buffer, lacing);
    cluster.AddBlockBlob(blob);
    blobs.push_back(blob);
  }

  std::vector<binary> Render()
  {
    MemIOCallback output;
    segment.WriteHead(output, 5);
    cluster.SetParent(segment);
    cluster.Render(output, cues);
    return std::vector<binary>(output.GetDataBuffer(),
                               output.GetDataBuffer() + output.getFilePointer());
  }

  bool simpleMode;
};

int CaseBlobEntryPoints()
{
  CASE_BEGIN
    for (int mode = 0; mode < 2; ++mode) {
      g_freed = 0;
      const bool simple = mode == 0;
      const auto frameA = MakeFrame(20 + mode, 90);
      const auto frameB = MakeFrame(22 + mode, 120);

      // reference cluster, never spooled
      BlobFixture plain(simple);
      plain.Add(1000000, frameA, LACING_XIPH);
      plain.Add(2000000, frameB, LACING_XIPH);
      const auto expected = plain.Render();

      // spooled cluster, rendered twice
      BlobFixture spooled(simple);
      spooled.Add(1000000, frameA, LACING_XIPH);
      spooled.Add(2000000, frameB, LACING_XIPH);

      std::shared_ptr<KaxFrameStore> store;
      auto stream = NewBacking(store);
      TASK_CHECK(spooled.cluster.SpoolFrames(store));
      TASK_CHECK(g_freed == 2);
      TASK_CHECK(store->CommittedSize() == frameA.size() + frameB.size());

      const auto firstExport = spooled.Render();
      TASK_CHECK(firstExport == expected);
      const auto secondExport = spooled.Render();
      TASK_CHECK(secondExport == expected);

      const auto parsed = ParseFirstCluster(firstExport);
      TASK_CHECK(FlattenFrames(parsed) == std::vector<std::vector<binary>>({frameA, frameB}));
      // each blob is its own block
      TASK_CHECK(parsed.blocks.size() == 2);
      TASK_CHECK(parsed.blocks[0].track == 1);
      TASK_CHECK(parsed.blocks[1].track == 1);
      if (simple) {
        TASK_CHECK(parsed.blocks[0].keyframe);
        TASK_CHECK(parsed.blocks[1].keyframe);
      }
    }
    return 0;
  CASE_END
}

int CaseCueRelationsKept()
{
  CASE_BEGIN
    // both blob kinds: a BlockGroup blob and a SimpleBlock blob, each already
    // rendered into the cluster element list before spooling
    for (int mode = 0; mode < 2; ++mode) {
      g_freed = 0;
      BlobFixture fixture(mode == 0);
      const auto frameA = MakeFrame(30 + mode, 70);
      fixture.Add(1000000, frameA, LACING_NONE);

      // register the blob in the cue list before rendering
      TASK_CHECK(fixture.cues.AddBlockBlob(*fixture.blobs.back()));

      std::shared_ptr<KaxFrameStore> store;
      auto stream = NewBacking(store);
      const auto expected = fixture.Render();
      TASK_CHECK(fixture.cluster.SpoolFrames(store)); // Blobs are already cleared
      TASK_CHECK(g_freed == 1);

      // the relation registered before spooling is still rendered
      const auto after = fixture.Render();
      TASK_CHECK(after == expected);
      TASK_CHECK(FindChild<KaxCuePoint>(fixture.cues) != nullptr);
      TASK_CHECK(FlattenFrames(ParseFirstCluster(after)) ==
                 std::vector<std::vector<binary>>({frameA}));
    }
    return 0;
  CASE_END
}

// ---------------------------------------------------------------------------
// streaming group
// ---------------------------------------------------------------------------

int CaseLargeFrameBoundedReads()
{
  CASE_BEGIN
    g_freed = 0;
    Fixture fixture;
    const auto large = MakeFrame(40, 70000);
    const auto small1 = MakeFrame(41, 17);
    const auto small2 = MakeFrame(42, 300);
    const auto small3 = MakeFrame(43, 11);
    AddFrame(fixture, 1000000, large, LACING_EBML);
    AddFrame(fixture, 2000000, small1, LACING_EBML);
    AddFrame(fixture, 3000000, small2, LACING_EBML);
    AddFrame(fixture, 4000000, small3, LACING_EBML);

    const auto expected = RenderCluster(fixture);

    std::shared_ptr<KaxFrameStore> store;
    auto stream = NewBacking(store);
    TASK_CHECK(fixture.cluster.SpoolFrames(store));
    TASK_CHECK(g_freed == 4);

    // size and lacing calculations must not touch the backing bytes
    stream->ResetObservation();
    auto & block = FirstBlock(fixture.cluster);
    block.UpdateSize();
    (void)block.GetBestLacingType();
    TASK_CHECK(stream->readCalls == 0);
    TASK_CHECK(stream->maxReadRequest == 0);

    // exporting reads the payload, but never more than the workspace per request
    stream->ResetObservation();
    const auto after = RenderCluster(fixture);
    TASK_CHECK(after == expected);
    TASK_CHECK(stream->readCalls > 0);
    TASK_CHECK(stream->maxReadRequest <= 64 * 1024);

    const auto parsed = ParseFirstCluster(after);
    TASK_CHECK(parsed.blocks.size() == 1);
    TASK_CHECK(parsed.blocks[0].lacing == 3); // EBML
    TASK_CHECK(FlattenFrames(parsed) ==
               std::vector<std::vector<binary>>({large, small1, small2, small3}));
    const std::uint64_t firstTimestamp =
      (parsed.timestamp + static_cast<std::int64_t>(parsed.blocks[0].relativeTimestamp)) * Scale;
    TASK_CHECK(firstTimestamp == 1000000);

    // unequal Xiph lacing also survives, with bounded reads
    g_freed = 0;
    Fixture xiph;
    const auto x1 = MakeFrame(44, 7);
    const auto x2 = MakeFrame(45, 600);
    const auto x3 = MakeFrame(46, 19);
    AddFrame(xiph, 1000000, x1, LACING_XIPH);
    AddFrame(xiph, 2000000, x2, LACING_XIPH);
    AddFrame(xiph, 3000000, x3, LACING_XIPH);
    const auto xiphExpected = RenderCluster(xiph);
    std::shared_ptr<KaxFrameStore> xiphStore;
    auto xiphStream = NewBacking(xiphStore);
    TASK_CHECK(xiph.cluster.SpoolFrames(xiphStore));
    xiphStream->ResetObservation();
    const auto xiphAfter = RenderCluster(xiph);
    TASK_CHECK(xiphAfter == xiphExpected);
    TASK_CHECK(xiphStream->maxReadRequest <= 64 * 1024);
    const auto xiphParsed = ParseFirstCluster(xiphAfter);
    TASK_CHECK(FlattenFrames(xiphParsed) == std::vector<std::vector<binary>>({x1, x2, x3}));
    return 0;
  CASE_END
}

int CaseReadFailurePropagates()
{
  CASE_BEGIN
    g_freed = 0;
    Fixture fixture;
    const auto frame1 = MakeFrame(50, 70000);
    const auto frame2 = MakeFrame(51, 2000);
    AddFrame(fixture, 1000000, frame1, LACING_EBML);
    AddFrame(fixture, 2000000, frame2, LACING_EBML);

    std::shared_ptr<KaxFrameStore> store;
    auto stream = NewBacking(store);
    TASK_CHECK(fixture.cluster.SpoolFrames(store));
    const std::uint64_t committed = store->CommittedSize();
    const auto expected = RenderCluster(fixture);

    // a short read must be reported, never silently shortened
    stream->shortRead = true;
    bool threw = false;
    try {
      (void)RenderCluster(fixture);
    } catch (const std::exception &) {
      threw = true;
    }
    TASK_CHECK(threw);
    TASK_CHECK(store->CommittedSize() == committed);
    stream->shortRead = false;

    // a throwing read propagates too
    stream->throwOnRead = true;
    threw = false;
    try {
      (void)RenderCluster(fixture);
    } catch (const std::exception &) {
      threw = true;
    }
    TASK_CHECK(threw);
    stream->ResetFaults();

    // the backing bytes are untouched, so a fresh output stream can export
    const auto after = RenderCluster(fixture);
    TASK_CHECK(after == expected);

    // a failing destination stream throws as well
    {
      TestStream failingOutput;
      failingOutput.writeBudget = 0;
      threw = false;
      try {
        RenderClusterTo(fixture, failingOutput);
      } catch (const std::exception &) {
        threw = true;
      }
      TASK_CHECK(threw);
    }
    TASK_CHECK(RenderCluster(fixture) == expected);
    return 0;
  CASE_END
}

int CaseLacingTypesPreserved()
{
  CASE_BEGIN
    const LacingType types[] = {LACING_NONE, LACING_XIPH, LACING_EBML, LACING_FIXED, LACING_AUTO};
    for (LacingType type : types) {
      g_freed = 0;
      Fixture fixture;
      // fixed lacing requires equally sized frames to remain valid
      std::vector<std::vector<binary>> frames;
      if (type == LACING_FIXED)
        frames = {MakeFrame(60, 9), MakeFrame(61, 9), MakeFrame(62, 9)};
      else
        frames = {MakeFrame(60, 7), MakeFrame(61, 3), MakeFrame(62, 11)};

      std::uint64_t timestamp = 1000000;
      for (const auto & frame : frames) {
        AddFrame(fixture, timestamp, frame, type);
        timestamp += 1000000;
      }

      const auto expected = RenderCluster(fixture);
      const auto parsedBefore = ParseFirstCluster(expected);
      TASK_CHECK(FlattenFrames(parsedBefore) == frames);
      if (type == LACING_NONE)
        TASK_CHECK(parsedBefore.blocks.size() == 3);
      else
        TASK_CHECK(parsedBefore.blocks.size() == 1);
      if (type != LACING_NONE)
        TASK_CHECK(parsedBefore.blocks[0].lacing != 0); // lace stayed legal

      std::shared_ptr<KaxFrameStore> store;
      auto stream = NewBacking(store);
      TASK_CHECK(fixture.cluster.SpoolFrames(store));
      TASK_CHECK(g_freed == 3);

      const auto after = RenderCluster(fixture);
      TASK_CHECK(after == expected);
      const auto parsedAfter = ParseFirstCluster(after);
      TASK_CHECK(FlattenFrames(parsedAfter) == frames);
      TASK_CHECK(parsedAfter.blocks.size() == parsedBefore.blocks.size());
      for (std::size_t i = 0; i < parsedBefore.blocks.size(); ++i)
        TASK_CHECK(parsedAfter.blocks[i].lacing == parsedBefore.blocks[i].lacing);
    }
    return 0;
  CASE_END
}

// ---------------------------------------------------------------------------
// lifetime group
// ---------------------------------------------------------------------------

int CaseStoreOutlivesExternalRefs()
{
  CASE_BEGIN
    g_freed = 0;
    std::weak_ptr<KaxFrameStore> weak;
    std::vector<binary> expected;

    auto * fixture = new Fixture();
    const auto frame1 = MakeFrame(70, 80);
    const auto frame2 = MakeFrame(71, 90);
    AddFrame(*fixture, 1000000, frame1, LACING_XIPH);
    AddFrame(*fixture, 2000000, frame2, LACING_XIPH);
    expected = RenderCluster(*fixture);

    {
      std::shared_ptr<KaxFrameStore> store;
      auto stream = NewBacking(store);
      weak = store;
      TASK_CHECK(fixture->cluster.SpoolFrames(store));
      // external references are dropped here
    }
    TASK_CHECK(g_freed == 2);
    TASK_CHECK(!weak.expired()); // the block keeps the store alive
    TASK_CHECK(RenderCluster(*fixture) == expected);

    delete fixture;
    TASK_CHECK(weak.expired()); // and releases it with the last block
    return 0;
  CASE_END
}

int CaseSharedStoreAcrossClusters()
{
  CASE_BEGIN
    g_freed = 0;
    std::shared_ptr<KaxFrameStore> store;
    auto stream = NewBacking(store);
    std::weak_ptr<KaxFrameStore> weak = store;

    auto * first = new Fixture();
    auto * second = new Fixture();
    const auto frameA = MakeFrame(80, 120);
    const auto frameB = MakeFrame(81, 130);
    AddFrame(*first, 1000000, frameA, LACING_NONE);
    AddFrame(*second, 2000000, frameB, LACING_NONE);
    const auto expectedFirst = RenderCluster(*first);
    const auto expectedSecond = RenderCluster(*second);

    TASK_CHECK(first->cluster.SpoolFrames(store));
    const std::uint64_t afterFirst = store->CommittedSize();
    TASK_CHECK(afterFirst == frameA.size());
    TASK_CHECK(second->cluster.SpoolFrames(store));
    TASK_CHECK(store->CommittedSize() == frameA.size() + frameB.size());

    // both clusters use different offsets of the same stream
    store.reset();
    stream.reset();
    TASK_CHECK(!weak.expired());
    TASK_CHECK(RenderCluster(*first) == expectedFirst);
    TASK_CHECK(RenderCluster(*second) == expectedSecond);
    TASK_CHECK(FlattenFrames(ParseFirstCluster(RenderCluster(*first))) ==
               std::vector<std::vector<binary>>({frameA}));
    TASK_CHECK(FlattenFrames(ParseFirstCluster(RenderCluster(*second))) ==
               std::vector<std::vector<binary>>({frameB}));

    delete first;
    TASK_CHECK(!weak.expired()); // second cluster still holds the store
    TASK_CHECK(RenderCluster(*second) == expectedSecond);
    delete second;
    TASK_CHECK(weak.expired());
    return 0;
  CASE_END
}

int CaseReleaseAndDestruct()
{
  CASE_BEGIN
    // resident state: ReleaseFrames is idempotent and the destructor is safe
    {
      g_freed = 0;
      auto * fixture = new Fixture();
      AddFrame(*fixture, 1000000, MakeFrame(90, 20), LACING_NONE);
      AddFrame(*fixture, 2000000, MakeFrame(91, 21), LACING_NONE);
      fixture->cluster.ReleaseFrames();
      TASK_CHECK(g_freed == 2);
      fixture->cluster.ReleaseFrames();
      TASK_CHECK(g_freed == 2);
      delete fixture;
      TASK_CHECK(g_freed == 2);
    }

    // spooled state: releasing must not touch the already freed inputs
    {
      g_freed = 0;
      auto * fixture = new Fixture();
      AddFrame(*fixture, 1000000, MakeFrame(92, 30), LACING_XIPH);
      AddFrame(*fixture, 2000000, MakeFrame(93, 31), LACING_XIPH);
      const auto expected = RenderCluster(*fixture);

      std::weak_ptr<KaxFrameStore> weak;
      {
        std::shared_ptr<KaxFrameStore> store;
        auto stream = NewBacking(store);
        weak = store;
        TASK_CHECK(fixture->cluster.SpoolFrames(store));
      }
      TASK_CHECK(g_freed == 2);
      TASK_CHECK(!weak.expired());
      TASK_CHECK(RenderCluster(*fixture) == expected);

      fixture->cluster.ReleaseFrames();
      TASK_CHECK(g_freed == 2); // no second release callback
      TASK_CHECK(weak.expired()); // only the block held the store
      delete fixture;
      TASK_CHECK(g_freed == 2);
    }

    // the constructor rejects a null backing stream
    {
      bool threw = false;
      try {
        KaxFrameStore store{std::shared_ptr<IOCallback>()};
      } catch (const std::invalid_argument &) {
        threw = true;
      }
      TASK_CHECK(threw);
    }
    return 0;
  CASE_END
}

int CaseGetBufferSpooledThrows()
{
  CASE_BEGIN
    g_freed = 0;
    Fixture fixture;
    AddFrame(fixture, 1000000, MakeFrame(100, 40), LACING_XIPH);
    AddFrame(fixture, 2000000, MakeFrame(101, 41), LACING_XIPH);

    auto & block = FirstBlock(fixture.cluster);
    TASK_CHECK(block.GetBuffer(1).Size() == 41);

    std::shared_ptr<KaxFrameStore> store;
    auto stream = NewBacking(store);
    TASK_CHECK(fixture.cluster.SpoolFrames(store));

    bool threw = false;
    try {
      (void)block.GetBuffer(1);
    } catch (const std::logic_error &) {
      threw = true;
    }
    TASK_CHECK(threw);

    // rendering still exports the frames
    const auto parsed = ParseFirstCluster(RenderCluster(fixture));
    TASK_CHECK(FlattenFrames(parsed) ==
               std::vector<std::vector<binary>>({MakeFrame(100, 40), MakeFrame(101, 41)}));
    return 0;
  CASE_END
}

int CaseCopyAfterSpoolRejected()
{
  CASE_BEGIN
    g_freed = 0;
    Fixture fixture;
    AddFrame(fixture, 1000000, MakeFrame(120, 25), LACING_NONE);

    std::shared_ptr<KaxFrameStore> store;
    auto stream = NewBacking(store);
    TASK_CHECK(fixture.cluster.SpoolFrames(store));
    TASK_CHECK(g_freed == 1);

    // cloning a spooled block is not supported and must be reported
    bool threw = false;
    try {
      auto * copy = static_cast<KaxBlock *>(FirstBlock(fixture.cluster).Clone());
      delete copy;
    } catch (const std::logic_error &) {
      threw = true;
    }
    TASK_CHECK(threw);

    // the original still renders correctly
    const auto parsed = ParseFirstCluster(RenderCluster(fixture));
    TASK_CHECK(FlattenFrames(parsed) == std::vector<std::vector<binary>>({MakeFrame(120, 25)}));
    return 0;
  CASE_END
}

int CaseMetadataPreserved()
{
  CASE_BEGIN
    g_freed = 0;
    Fixture fixture;
    const auto keyframe = MakeFrame(110, 33);
    const auto dependent = MakeFrame(111, 44);

    KaxBlockGroup * first = AddFrame(fixture, 1000000, keyframe, LACING_NONE);
    TASK_CHECK(first != nullptr);
    first->SetBlockDuration(50 * Scale);
    KaxBlockGroup * second = AddFrame(fixture, 2000000, dependent, LACING_NONE);
    TASK_CHECK(second != nullptr);
    // use an explicit reference offset: the group-based overload has a
    // pre-existing ownership problem in the destructor, unrelated to spooling
    GetChild<KaxReferenceBlock>(*second).SetReferencedTimestamp(-1000);
    TASK_CHECK(second->ReferenceCount() == 1);

    const auto expected = RenderCluster(fixture);
    const auto parsedBefore = ParseFirstCluster(expected);
    TASK_CHECK(parsedBefore.blocks.size() == 2);
    TASK_CHECK(parsedBefore.blocks[0].hasDuration);
    TASK_CHECK(parsedBefore.blocks[0].duration == 50);
    TASK_CHECK(parsedBefore.blocks[1].references == 1);

    std::shared_ptr<KaxFrameStore> store;
    auto stream = NewBacking(store);
    TASK_CHECK(fixture.cluster.SpoolFrames(store));
    TASK_CHECK(g_freed == 2);

    const auto after = RenderCluster(fixture);
    TASK_CHECK(after == expected);
    const auto parsedAfter = ParseFirstCluster(after);
    TASK_CHECK(parsedAfter.blocks[0].hasDuration);
    TASK_CHECK(parsedAfter.blocks[0].duration == 50);
    TASK_CHECK(parsedAfter.blocks[1].references == 1);
    TASK_CHECK(FlattenFrames(parsedAfter) == std::vector<std::vector<binary>>({keyframe, dependent}));
    return 0;
  CASE_END
}

} // namespace

const task_case task_cases[] = {
  {"transaction", "success_release_equal", CaseSuccessReleaseEqual},
  {"transaction", "failure_keeps_resident", CaseFailureKeepsResident},
  {"transaction", "seek_failure_keeps_resident", CaseSeekFailureKeepsResident},
  {"transaction", "foreign_and_null_store", CaseForeignAndNullStore},
  {"transaction", "append_after_spool", CaseAppendAfterSpool},
  {"transaction", "blob_entry_points", CaseBlobEntryPoints},
  {"transaction", "cue_relations_kept", CaseCueRelationsKept},
  {"streaming", "large_frame_bounded_reads", CaseLargeFrameBoundedReads},
  {"streaming", "read_failure_propagates", CaseReadFailurePropagates},
  {"streaming", "lacing_types_preserved", CaseLacingTypesPreserved},
  {"lifetime", "store_outlives_external_refs", CaseStoreOutlivesExternalRefs},
  {"lifetime", "shared_store_across_clusters", CaseSharedStoreAcrossClusters},
  {"lifetime", "release_and_destruct", CaseReleaseAndDestruct},
  {"lifetime", "getbuffer_spooled_throws", CaseGetBufferSpooledThrows},
  {"lifetime", "copy_after_spool_rejected", CaseCopyAfterSpoolRejected},
  {"lifetime", "metadata_preserved", CaseMetadataPreserved},
};

const std::size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
