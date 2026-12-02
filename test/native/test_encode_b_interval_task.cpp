// Task test for the B-interval encoder (src/TinyMPGBEncoder.h).
//
// Generates bitstreams only through the new public entry point
// (TinyMPGBEncoder), then verifies them two independent ways:
//   1. a self-contained bitstream parser (this file) that re-reads picture
//      numbers/types, per-macroblock prediction direction, motion vectors,
//      coded_block_pattern and skipped-macroblock runs directly from the
//      bytes - never calling the decoder's own macroblock parsing;
//   2. the library's real B-capable decoder (TinyMPGDecoder) for
//      per-display, per-plane pixel checks, plus a direct-cosine IDCT and
//      hand-written dequantization as a reference for residual blocks
//      (allowing the IDCT a +/-1 difference, per ISO/IEC 11172-2's accuracy
//      bound).
//
// Registered in three groups (syntax, references, queue) for
// task_support/driver.c; no main() here.
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <cmath>
#include <vector>

#include "task_support/check.h"

#include "TinyMPGDecoder.h"
#include "TinyMPGBEncoder.h"
#include "common/mpg_tables.h"
#include "common/mpg_vlc_tables.h"
#include "decoder/mpg_bitreader.h"

using namespace tinympg;

// ---------------------------------------------------------------------------
// Small helpers shared by every group.
// ---------------------------------------------------------------------------

// Builds a deterministic YUV 4:2:0 frame. `style` selects between a smooth
// gradient (low quantization residual) and a high-contrast checkerboard
// (exercises half-pel rounding and quantization error).
static void makeFrame(std::vector<uint8_t>& f, int W, int H, int index, int style = 0) {
  f.resize((size_t)W * H * 3 / 2);
  int cw = W / 2, ch = H / 2;
  for (int y = 0; y < H; y++) {
    for (int x = 0; x < W; x++) {
      int v;
      if (style == 0) {
        v = (x * 2 + y * 3 + index * 7) % 220 + 16;
      } else if (style == 1) {
        v = ((x / 2 + y / 2 + index) & 1) ? 235 : 20;  // checkerboard
      } else {
        v = 128 + (int)(30.0 * std::sin((x + index) * 0.11) * std::cos((y - index) * 0.07));
      }
      f[(size_t)y * W + x] = (uint8_t)v;
    }
  }
  uint8_t* u = f.data() + (size_t)W * H;
  uint8_t* v = u + (size_t)cw * ch;
  for (int y = 0; y < ch; y++) {
    for (int x = 0; x < cw; x++) {
      if (style == 1) {
        u[(size_t)y * cw + x] = (uint8_t)(((x + y + index) & 1) ? 200 : 30);
        v[(size_t)y * cw + x] = (uint8_t)(((x + 2 * y + index) & 1) ? 40 : 210);
      } else {
        u[(size_t)y * cw + x] = (uint8_t)(100 + (x + y + index) % 50);
        v[(size_t)y * cw + x] = (uint8_t)(120 + (x * 2 + y + index) % 50);
      }
    }
  }
}

struct EncodeOutput {
  std::vector<uint8_t> stream;                      // concatenated coding-order bytes
  std::vector<std::vector<uint8_t>> pictures;       // per take
  std::vector<BIntervalPictureInfo> infos;          // per take
};

// Encodes `frames` (display order) with an optional per-frame plan (entry
// empty = no plan). Drains after every submit and after finish(). Uses a
// fixed output buffer large enough for the tiny test resolutions.
static bool encodeAll(const std::vector<std::vector<uint8_t>>& frames, int W, int H, int qp,
                      const std::vector<std::vector<BIntervalMacroblockPlan>>* plans,
                      EncodeOutput* out, int frameRate = 25) {
  TinyMPGBEncoder<> enc;
  if (!enc.setSize(W, H)) return false;
  enc.setFrameRate(frameRate);
  std::vector<uint8_t> buf(1 << 20);
  auto drain = [&]() -> bool {
    for (;;) {
      size_t n = 0;
      BIntervalPictureInfo info;
      BIntervalStatus st = enc.takePicture(buf.data(), buf.size(), &n, &info);
      if (st == BIntervalStatus::kNoOutput) return true;
      if (st != BIntervalStatus::kOk) return false;
      out->pictures.emplace_back(buf.begin(), buf.begin() + (long)n);
      out->infos.push_back(info);
      out->stream.insert(out->stream.end(), buf.begin(), buf.begin() + (long)n);
    }
  };
  for (size_t i = 0; i < frames.size(); i++) {
    const BIntervalMacroblockPlan* plan = nullptr;
    size_t planCount = 0;
    if (plans && i < plans->size() && !(*plans)[i].empty()) {
      plan = (*plans)[i].data();
      planCount = (*plans)[i].size();
    }
    const std::vector<uint8_t>& f = frames[i];
    int cw = W / 2, ch = H / 2;
    BIntervalStatus st =
        enc.submitFrame(f.data(), f.data() + (size_t)W * H,
                        f.data() + (size_t)W * H + (size_t)cw * ch, qp, plan, planCount);
    if (st != BIntervalStatus::kOk) return false;
    if (!drain()) return false;
  }
  if (enc.finish() != BIntervalStatus::kOk) return false;
  return drain();
}

struct DecodedClip {
  int width = 0, height = 0;
  bool error = false;
  std::vector<std::vector<uint8_t>> frames;  // display order, I420
};

static bool decodeAll(const std::vector<uint8_t>& stream, DecodedClip* clip) {
  TinyMPGDecoder<> dec;
  struct Ctx {
    DecodedClip* clip;
  } ctx{clip};
  dec.setCallback(
      [](TinyMPGDecoder<>& d, void* ud) {
        Ctx* c = (Ctx*)ud;
        std::vector<uint8_t> f((size_t)d.width() * d.height() * 3 / 2);
        if (d.toYUV420(f.data(), f.size()) != f.size()) {
          c->clip->error = true;
          return;
        }
        c->clip->frames.push_back(std::move(f));
        c->clip->width = d.width();
        c->clip->height = d.height();
      },
      &ctx);
  dec.write(stream.data(), stream.size());
  if (dec.hasError()) clip->error = true;
  return !clip->error;
}

static int maxAbsDiff(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, size_t n) {
  int m = 0;
  for (size_t i = 0; i < n; i++) {
    int d = std::abs((int)a[i] - (int)b[i]);
    if (d > m) m = d;
  }
  return m;
}

// ---------------------------------------------------------------------------
// Independent bitstream parser.
// ---------------------------------------------------------------------------

struct Unit {
  uint8_t type;
  const uint8_t* data;
  size_t size;
};

static std::vector<Unit> splitUnits(const std::vector<uint8_t>& s) {
  std::vector<Unit> units;
  size_t i = 0;
  std::vector<size_t> codes;
  while (i + 3 < s.size()) {
    if (s[i] == 0 && s[i + 1] == 0 && s[i + 2] == 1) {
      codes.push_back(i);
      i += 3;
    } else {
      i++;
    }
  }
  for (size_t c = 0; c < codes.size(); c++) {
    size_t codeStart = codes[c];
    size_t typePos = codeStart + 3;
    if (typePos >= s.size()) break;
    size_t dataStart = typePos + 1;
    size_t dataEnd = (c + 1 < codes.size()) ? codes[c + 1] : s.size();
    Unit u;
    u.type = s[typePos];
    u.data = s.data() + dataStart;
    u.size = dataEnd - dataStart;
    units.push_back(u);
  }
  return units;
}

struct ParsedBlock {
  int32_t levels[64];
};

struct ParsedMb {
  int mbX = 0, mbY = 0;
  bool skipped = false;
  bool intra = false;
  bool hasForward = false, hasBackward = false, hasCbp = false;
  int fwdX = 0, fwdY = 0, bwdX = 0, bwdY = 0;
  int cbp = 0;
  bool coded[6] = {false, false, false, false, false, false};
  ParsedBlock blocks[6];
};

struct ParsedPicture {
  int codingType = 0;           // 1 = I, 3 = B
  uint16_t temporalReference = 0;
  bool fullPelForward = true, fullPelBackward = true;
  int forwardFCode = 0, backwardFCode = 0;
  std::vector<ParsedMb> macroblocks;
};

struct ParsedStream {
  int width = 0, height = 0;
  std::vector<ParsedPicture> pictures;  // coding order
};

static int32_t signExtendTest(int32_t val, int bits) {
  int32_t shift = 32 - bits;
  return (val << shift) >> shift;
}

static int decodeAddrInc(BitReader& br, int* value, bool* end) {
  int total = 0;
  for (;;) {
    int idx = br.readVlc(kMbAddrIncCode, kMbAddrIncBits, kMbAddrIncTableSize,
                         kMbAddrIncMaxBits);
    if (idx < 0) return -1;
    if (idx == kMbAddrIncEndIndex) {
      *value = total;
      *end = true;
      return 0;
    }
    if (idx == kMbAddrIncStuffingIndex) continue;
    if (idx == kMbAddrIncEscapeIndex) {
      total += 33;
      continue;
    }
    total += idx;
    *value = total;
    *end = false;
    return 0;
  }
}

static bool parseIntraBlock(BitReader& br, int blockIndex, int32_t lastDc[3], int qscale,
                            const uint16_t* matrix, ParsedBlock* out) {
  memset(out->levels, 0, sizeof(out->levels));
  int component = blockIndex < 4 ? 0 : blockIndex - 3;
  const uint16_t* dcCode = component == 0 ? kDcLumCode : kDcChromaCode;
  const uint8_t* dcBits = component == 0 ? kDcLumBits : kDcChromaBits;
  int dcMaxBits = component == 0 ? kDcLumMaxBits : kDcChromaMaxBits;
  int size = br.readVlc(dcCode, dcBits, 12, dcMaxBits);
  if (size < 0) return false;
  int32_t diff = 0;
  if (size != 0) {
    uint32_t v = br.u(size);
    uint32_t half = 1u << (size - 1);
    diff = (v < half) ? (int32_t)v - (int32_t)((1u << size) - 1) : (int32_t)v;
  }
  lastDc[component] += diff;
  out->levels[0] = lastDc[component];

  int i = 0;
  for (;;) {
    int idx = br.readVlc(kAcCode, kAcBits, kAcTableSize, kAcMaxBits);
    if (idx < 0) return false;
    if (idx == kAcEobIndex) break;
    int run, level;
    bool negative;
    if (idx == kAcEscapeIndex) {
      run = (int)br.u(6) + 1;
      int32_t lvl = (int32_t)br.u(8);
      if (lvl >= 128) lvl -= 256;
      if (lvl == -128) {
        lvl = (int32_t)br.u(8) - 256;
      } else if (lvl == 0) {
        lvl = (int32_t)br.u(8);
      }
      negative = lvl < 0;
      level = negative ? -lvl : lvl;
    } else {
      run = kAcRun[idx] + 1;
      level = kAcLevel[idx];
      negative = br.flag();
    }
    i += run;
    if (i > 63) return false;
    out->levels[kZigzag[i]] = negative ? -level : level;
  }
  (void)qscale;
  (void)matrix;
  return true;
}

static bool parseInterBlock(BitReader& br, ParsedBlock* out) {
  memset(out->levels, 0, sizeof(out->levels));
  int i = -1;
  if (br.peekBits(1) == 1) {
    br.skipBits(1);
    bool negative = br.flag();
    out->levels[0] = negative ? -1 : 1;  // the "run=0, level=1" shortcut's coded level
    i = 0;
  }
  for (;;) {
    int idx = br.readVlc(kAcCode, kAcBits, kAcTableSize, kAcMaxBits);
    if (idx < 0) return false;
    if (idx == kAcEobIndex) break;
    int run, level;
    bool negative;
    if (idx == kAcEscapeIndex) {
      run = (int)br.u(6) + 1;
      int32_t lvl = (int32_t)br.u(8);
      if (lvl >= 128) lvl -= 256;
      if (lvl == -128) {
        lvl = (int32_t)br.u(8) - 256;
      } else if (lvl == 0) {
        lvl = (int32_t)br.u(8);
      }
      negative = lvl < 0;
      level = negative ? -lvl : lvl;
    } else {
      run = kAcRun[idx] + 1;
      level = kAcLevel[idx];
      negative = br.flag();
    }
    i += run;
    if (i > 63) return false;
    out->levels[kZigzag[i]] = negative ? -level : level;
  }
  return true;
}

static int decodeMotionComponentTest(BitReader& br, int fCode, int32_t* predictor) {
  int idx = br.readVlc(kMotionCode, kMotionCodeBits, kMotionCodeTableSize, kMotionCodeMaxBits);
  if (idx < 0) return 0x7FFFFFFF;
  if (idx == 0) return *predictor;
  bool negative = br.flag();
  int shift = fCode - 1;
  int32_t val = idx;
  if (shift > 0) {
    val = ((val - 1) << shift) | (int32_t)br.u(shift);
    val++;
  }
  if (negative) val = -val;
  val += *predictor;
  val = signExtendTest(val, 5 + shift);
  *predictor = val;
  return val;
}

struct MbTypeBDecoded {
  bool intra = false, hasForward = false, hasBackward = false, hasCbp = false;
};

static bool decodeMbTypeBTest(BitReader& br, MbTypeBDecoded* r) {
  int idx = br.readVlc(kMbTypeBCode, kMbTypeBBits, kMbTypeBTableSize, kMbTypeBMaxBits);
  switch (idx) {
    case 0: r->intra = true; break;
    case 1: r->hasBackward = true; break;
    case 2: r->hasBackward = true; r->hasCbp = true; break;
    case 3: r->hasForward = true; break;
    case 4: r->hasForward = true; r->hasCbp = true; break;
    case 5: r->hasForward = true; r->hasBackward = true; break;
    case 6: r->hasForward = true; r->hasBackward = true; r->hasCbp = true; break;
    case 7: r->intra = true; break;  // + quant (never emitted here, but parseable)
    case 8: r->hasBackward = true; r->hasCbp = true; break;
    case 9: r->hasForward = true; r->hasCbp = true; break;
    case 10: r->hasForward = true; r->hasBackward = true; r->hasCbp = true; break;
    default: return false;
  }
  return true;
}

static bool parseIntraMb(BitReader& br, int qscale, int32_t lastDc[3], ParsedMb* mb) {
  mb->intra = true;
  for (int b = 0; b < 6; b++) {
    if (!parseIntraBlock(br, b, lastDc, qscale, kDefaultIntraMatrix, &mb->blocks[b])) return false;
    mb->coded[b] = true;
  }
  return true;
}

// Parses a B-picture slice, appending macroblocks to `pic`.
static bool parseBSlice(BitReader& br, int mbY, int mbWidth, const ParsedPicture& hdr,
                        ParsedPicture* pic) {
  int qscale = (int)br.u(5);
  if (qscale == 0) return false;
  while (br.flag()) br.skipBits(8);
  if (br.error()) return false;

  int32_t lastDc[3] = {128, 128, 128};
  int32_t predF[2] = {0, 0}, predB[2] = {0, 0};
  bool curHasF = false, curHasB = false, prevIntra = true;
  int32_t curF[2] = {0, 0}, curB[2] = {0, 0};

  int value;
  bool end;
  if (decodeAddrInc(br, &value, &end) != 0 || end) return false;
  int mbX = value;
  if (mbX >= mbWidth) return false;

  for (bool isFirst = true;; isFirst = false) {
    if (!isFirst) {
      if (decodeAddrInc(br, &value, &end) != 0) return false;
      if (end) break;
      for (int s = 0; s < value; s++) {
        if (prevIntra) return false;
        mbX++;
        if (mbX >= mbWidth) {
          mbX = 0;
          mbY++;
        }
        ParsedMb skip;
        skip.mbX = mbX;
        skip.mbY = mbY;
        skip.skipped = true;
        skip.hasForward = curHasF;
        skip.hasBackward = curHasB;
        skip.fwdX = curF[0];
        skip.fwdY = curF[1];
        skip.bwdX = curB[0];
        skip.bwdY = curB[1];
        pic->macroblocks.push_back(skip);
      }
      mbX++;
      if (mbX >= mbWidth) {
        mbX = 0;
        mbY++;
      }
    }

    ParsedMb mb;
    mb.mbX = mbX;
    mb.mbY = mbY;
    MbTypeBDecoded mt;
    if (!decodeMbTypeBTest(br, &mt)) return false;

    if (mt.intra) {
      if (!parseIntraMb(br, qscale, lastDc, &mb)) return false;
      predF[0] = predF[1] = predB[0] = predB[1] = 0;
      prevIntra = true;
      // curHasF/curHasB/curF/curB left as-is (matches decodeBMacroblock()).
    } else {
      if (mt.hasForward) {
        int x = decodeMotionComponentTest(br, hdr.forwardFCode, &predF[0]);
        int y = decodeMotionComponentTest(br, hdr.forwardFCode, &predF[1]);
        if (x == 0x7FFFFFFF || y == 0x7FFFFFFF) return false;
        mb.fwdX = hdr.fullPelForward ? x * 2 : x;
        mb.fwdY = hdr.fullPelForward ? y * 2 : y;
        curF[0] = mb.fwdX;
        curF[1] = mb.fwdY;
      }
      if (mt.hasBackward) {
        int x = decodeMotionComponentTest(br, hdr.backwardFCode, &predB[0]);
        int y = decodeMotionComponentTest(br, hdr.backwardFCode, &predB[1]);
        if (x == 0x7FFFFFFF || y == 0x7FFFFFFF) return false;
        mb.bwdX = hdr.fullPelBackward ? x * 2 : x;
        mb.bwdY = hdr.fullPelBackward ? y * 2 : y;
        curB[0] = mb.bwdX;
        curB[1] = mb.bwdY;
      }
      mb.hasForward = mt.hasForward;
      mb.hasBackward = mt.hasBackward;
      curHasF = mt.hasForward;
      curHasB = mt.hasBackward;
      lastDc[0] = lastDc[1] = lastDc[2] = 128;
      prevIntra = false;
      if (mt.hasCbp) {
        int idx = br.readVlc(kCbpCode, kCbpBits, kCbpTableSize, kCbpMaxBits);
        if (idx <= 0) return false;
        mb.hasCbp = true;
        mb.cbp = idx;
        for (int b = 0; b < 6; b++) {
          if (!(idx & (1 << (5 - b)))) continue;
          mb.coded[b] = true;
          if (!parseInterBlock(br, &mb.blocks[b])) return false;
        }
      }
    }
    pic->macroblocks.push_back(mb);
  }
  return true;  // end-of-slice guard reached; see parseISlice's note
}

// Parses an I-picture slice; block coefficients are consumed (so the reader
// ends up in the right place) but I-picture macroblocks are not recorded.
static bool parseISlice(BitReader& br, int mbWidth, int mbY) {
  int qscale = (int)br.u(5);
  if (qscale == 0) return false;
  while (br.flag()) br.skipBits(8);
  if (br.error()) return false;

  int32_t lastDc[3] = {128, 128, 128};
  int value;
  bool end;
  if (decodeAddrInc(br, &value, &end) != 0 || end) return false;
  int mbX = value;
  if (mbX >= mbWidth) return false;
  for (bool isFirst = true;; isFirst = false) {
    if (!isFirst) {
      if (decodeAddrInc(br, &value, &end) != 0) return false;
      if (end) break;
      if (value != 0) return false;  // no skips in an I picture
      mbX++;
      if (mbX >= mbWidth) {
        mbX = 0;
        mbY++;
      }
    }
    bool firstBit = br.flag();
    if (!firstBit) {
      if (!br.flag()) return false;  // '00' is illegal
      int q = (int)br.u(5);
      if (q == 0) return false;
    }
    ParsedMb mb;
    if (!parseIntraMb(br, qscale, lastDc, &mb)) return false;
  }
  // Reaching the end-of-slice guard is a clean finish even if consuming its
  // padding bits ran past the unit (the guard code reads a fixed 8 bits;
  // fewer may remain). Matches the decoder, which does not treat this as an
  // error either.
  return true;
}

static bool parseStream(const std::vector<uint8_t>& stream, ParsedStream* out) {
  std::vector<Unit> units = splitUnits(stream);
  bool haveSeq = false;
  ParsedPicture* cur = nullptr;
  for (const Unit& u : units) {
    if (u.type == 0xB3) {  // sequence_header
      BitReader br(u.data, u.size);
      out->width = (int)br.u(12);
      out->height = (int)br.u(12);
      haveSeq = true;
    } else if (u.type == 0xB8) {  // GOP header (ignored)
    } else if (u.type == 0x00) {  // picture_header
      if (!haveSeq) return false;
      BitReader br(u.data, u.size);
      ParsedPicture pic;
      pic.temporalReference = (uint16_t)br.u(10);
      pic.codingType = (int)br.u(3);
      br.u(16);  // vbv_delay
      if (pic.codingType == 2 || pic.codingType == 3) {
        pic.fullPelForward = br.flag();
        pic.forwardFCode = (int)br.u(3);
      }
      if (pic.codingType == 3) {
        pic.fullPelBackward = br.flag();
        pic.backwardFCode = (int)br.u(3);
      }
      out->pictures.push_back(pic);
      cur = &out->pictures.back();
    } else if (u.type >= 0x01 && u.type <= 0xAF) {  // slice
      if (!cur) return false;
      int mbY = u.type - 1;
      int mbWidth = out->width / 16;
      BitReader br(u.data, u.size);
      if (cur->codingType == 3) {
        if (!parseBSlice(br, mbY, mbWidth, *cur, cur)) return false;
      } else if (cur->codingType == 1) {
        if (!parseISlice(br, mbWidth, mbY)) return false;
      } else {
        return false;
      }
    }
  }
  return true;
}

static const ParsedPicture* findPictureByDisplay(const ParsedStream& ps, int display) {
  for (const ParsedPicture& p : ps.pictures) {
    if ((p.temporalReference % 1024) == (display % 1024) && p.codingType == 3) return &p;
  }
  // For I anchors the temporal reference uniquely identifies display too.
  for (const ParsedPicture& p : ps.pictures) {
    if ((p.temporalReference % 1024) == (display % 1024)) return &p;
  }
  return nullptr;
}

// ---------------------------------------------------------------------------
// Reference IDCT / dequantization (independent of src/decoder/mpg_idct.h).
// ---------------------------------------------------------------------------

namespace ref {
static double s_cos[8][8];
static double s_c[8];
static bool s_init = false;

static void init() {
  if (s_init) return;
  for (int x = 0; x < 8; x++) {
    for (int u = 0; u < 8; u++) {
      s_cos[x][u] = std::cos((double)(2 * x + 1) * (double)u * 3.141592653589793 / 16.0);
    }
  }
  s_c[0] = 1.0 / std::sqrt(2.0);
  for (int i = 1; i < 8; i++) s_c[i] = 1.0;
  s_init = true;
}

// The classical 8x8 IDCT (clause 2.4.4.3), double precision, rounded.
static void idct(const int32_t coef[64], int32_t out[64]) {
  init();
  for (int y = 0; y < 8; y++) {
    for (int x = 0; x < 8; x++) {
      double sum = 0.0;
      for (int v = 0; v < 8; v++) {
        for (int u = 0; u < 8; u++) {
          sum += s_c[u] * s_c[v] * (double)coef[v * 8 + u] * s_cos[x][u] * s_cos[y][v];
        }
      }
      out[y * 8 + x] = (int32_t)std::lround(sum * 0.25);
    }
  }
}

static void dequantIntra(const ParsedBlock& blk, int qscale, const uint16_t* matrix,
                         int32_t coef[64]) {
  coef[0] = blk.levels[0] * (int32_t)matrix[0];
  for (int zz = 1; zz < 64; zz++) {
    int j = kZigzag[zz];
    int32_t lvl = blk.levels[j];
    if (lvl == 0) {
      coef[j] = 0;
      continue;
    }
    int32_t mag = lvl < 0 ? -lvl : lvl;
    int32_t dq = (mag * qscale * (int32_t)matrix[j]) >> 3;
    dq = (dq - 1) | 1;
    coef[j] = lvl < 0 ? -dq : dq;
  }
}

static void dequantInter(const ParsedBlock& blk, int qscale, const uint16_t* matrix,
                         int32_t coef[64]) {
  for (int j = 0; j < 64; j++) {
    int32_t lvl = blk.levels[j];
    if (lvl == 0) {
      coef[j] = 0;
      continue;
    }
    int32_t mag = lvl < 0 ? -lvl : lvl;
    int32_t dq = ((mag * 2 + 1) * qscale * (int32_t)matrix[j]) >> 4;
    dq = (dq - 1) | 1;
    coef[j] = lvl < 0 ? -dq : dq;
  }
}
}  // namespace ref

// ---------------------------------------------------------------------------
// Reference motion compensation (independent of src/decoder/mpg_motion.h).
// ---------------------------------------------------------------------------

static int refClampSample(const uint8_t* plane, int stride, int w, int h, int x, int y) {
  if (x < 0) x = 0;
  else if (x >= w) x = w - 1;
  if (y < 0) y = 0;
  else if (y >= h) y = h - 1;
  return plane[(size_t)y * stride + x];
}

static int refPredictedSample(const uint8_t* plane, int stride, int w, int h, int sx, int sy,
                              int fracX, int fracY) {
  if (!fracX && !fracY) return refClampSample(plane, stride, w, h, sx, sy);
  if (fracX && !fracY) {
    int a = refClampSample(plane, stride, w, h, sx, sy);
    int b = refClampSample(plane, stride, w, h, sx + 1, sy);
    return (a + b + 1) >> 1;
  }
  if (!fracX && fracY) {
    int a = refClampSample(plane, stride, w, h, sx, sy);
    int b = refClampSample(plane, stride, w, h, sx, sy + 1);
    return (a + b + 1) >> 1;
  }
  int a = refClampSample(plane, stride, w, h, sx, sy);
  int b = refClampSample(plane, stride, w, h, sx + 1, sy);
  int c = refClampSample(plane, stride, w, h, sx, sy + 1);
  int d = refClampSample(plane, stride, w, h, sx + 1, sy + 1);
  return (a + b + c + d + 2) >> 2;
}

// Fills one prediction block, honoring the same "put forward, then avg
// backward on top" convention the decoder uses (elided algebraically here to
// (f+b+1)>>1, which is exact for two already-rounded predictions).
static void refPredictBlock(const uint8_t* past, const uint8_t* future, int stride, int w, int h,
                            int dstX, int dstY, int bw, int bh, bool useF, bool useB, int fx,
                            int fy, int bx, int by, int outStride, int32_t* out) {
  for (int y = 0; y < bh; y++) {
    for (int x = 0; x < bw; x++) {
      int sx = dstX + x, sy = dstY + y;
      int val;
      if (useF && useB) {
        int f = refPredictedSample(past, stride, w, h, sx + (fx >> 1), sy + (fy >> 1), fx & 1,
                                   fy & 1);
        int b = refPredictedSample(future, stride, w, h, sx + (bx >> 1), sy + (by >> 1), bx & 1,
                                   by & 1);
        val = (f + b + 1) >> 1;
      } else if (useF) {
        val = refPredictedSample(past, stride, w, h, sx + (fx >> 1), sy + (fy >> 1), fx & 1,
                                 fy & 1);
      } else {
        val = refPredictedSample(future, stride, w, h, sx + (bx >> 1), sy + (by >> 1), bx & 1,
                                 by & 1);
      }
      out[y * outStride + x] = val;
    }
  }
}

// Computes a whole macroblock prediction (luma + both chroma) from decoded
// anchor I420 frames. Chroma vectors use C truncation (`/2`), matching the
// decoder. `mode` 1=fwd, 2=bwd, 3=bidi.
static void refPredictMacroblock(const std::vector<uint8_t>& past,
                                 const std::vector<uint8_t>& future, int W, int H, int mbX,
                                 int mbY, int mode, int fx, int fy, int bx, int by,
                                 int32_t* predY, int32_t* predU, int32_t* predV) {
  bool useF = (mode & 1) != 0, useB = (mode & 2) != 0;
  int cw = W / 2, ch = H / 2;
  const uint8_t* pY = past.data();
  const uint8_t* fY = future.data();
  const uint8_t* pU = past.data() + (size_t)W * H;
  const uint8_t* fU = future.data() + (size_t)W * H;
  const uint8_t* pV = pU + (size_t)cw * ch;
  const uint8_t* fV = fU + (size_t)cw * ch;
  refPredictBlock(pY, fY, W, W, H, mbX * 16, mbY * 16, 16, 16, useF, useB, fx, fy, bx, by, 16,
                  predY);
  int cfx = fx / 2, cfy = fy / 2, cbx = bx / 2, cby = by / 2;  // truncation toward zero
  refPredictBlock(pU, fU, cw, cw, ch, mbX * 8, mbY * 8, 8, 8, useF, useB, cfx, cfy, cbx, cby, 8,
                  predU);
  refPredictBlock(pV, fV, cw, cw, ch, mbX * 8, mbY * 8, 8, 8, useF, useB, cfx, cfy, cbx, cby, 8,
                  predV);
}

// ---------------------------------------------------------------------------
// Shared test scaffolding for B-picture checks.
// ---------------------------------------------------------------------------

// Returns the anchor display indices surrounding display `d` in `ps`.
static bool surroundingAnchors(const ParsedStream& ps, int d, int* past, int* future) {
  int p = -1, f = -1;
  for (const ParsedPicture& pic : ps.pictures) {
    if (pic.codingType != 1) continue;
    int disp = pic.temporalReference % 1024;
    if (disp < d) p = disp;
    if (disp > d && (f < 0 || disp < f)) f = disp;
  }
  if (p < 0 || f < 0) return false;
  *past = p;
  *future = f;
  return true;
}

// Picks the first B-picture macroblock in the parsed stream that satisfies
// `pred`; returns pointer + its picture.
template <typename Pred>
static const ParsedMb* firstBMb(const ParsedStream& ps, const ParsedPicture** picOut, Pred pred) {
  for (const ParsedPicture& pic : ps.pictures) {
    if (pic.codingType != 3) continue;
    for (const ParsedMb& mb : pic.macroblocks) {
      if (pred(mb)) {
        *picOut = &pic;
        return &mb;
      }
    }
  }
  return nullptr;
}

// ---------------------------------------------------------------------------
// SYNTAX group: bitstream-level structure, independent of pixel decoding.
// ---------------------------------------------------------------------------

// Defined later; declared here so the syntax-group skip cases can use it.
static bool buildPredictionMatchedB(const std::vector<std::vector<uint8_t>>& anchorsAndSrc,
                                    int W, int H, int qp,
                                    const std::vector<std::vector<BIntervalMacroblockPlan>>& plans,
                                    std::vector<std::vector<uint8_t>>* rebuilt);

static int case_order_and_types(void) {
  const int W = 64, H = 48;
  std::vector<std::vector<uint8_t>> frames(7);
  for (int i = 0; i < 7; i++) makeFrame(frames[i], W, H, i);
  EncodeOutput out;
  TASK_CHECK(encodeAll(frames, W, H, 8, nullptr, &out));

  TASK_CHECK(out.infos.size() == 7);
  const int wantDisp[7] = {0, 3, 1, 2, 6, 4, 5};
  const int wantType[7] = {1, 1, 3, 3, 1, 3, 3};
  for (int i = 0; i < 7; i++) {
    TASK_CHECK(out.infos[i].displayNumber == wantDisp[i]);
    TASK_CHECK(out.infos[i].codingType == wantType[i]);
    TASK_CHECK(out.infos[i].temporalReference == (wantDisp[i] % 1024));
  }

  // Sequence + GOP headers appear only in front of the very first picture.
  TASK_CHECK(splitUnits(out.pictures[0]).size() >= 3);
  TASK_CHECK(splitUnits(out.pictures[0])[0].type == 0xB3);
  TASK_CHECK(splitUnits(out.pictures[0])[1].type == 0xB8);
  for (int i = 1; i < 7; i++) {
    std::vector<Unit> u = splitUnits(out.pictures[i]);
    TASK_CHECK(!u.empty());
    TASK_CHECK(u[0].type == 0x00);  // starts directly at picture_header
    for (const Unit& x : u) TASK_CHECK(x.type != 0xB3 && x.type != 0xB8);
  }

  // Verified by the real decoder end-to-end: exactly 7 display-order frames.
  DecodedClip clip;
  TASK_CHECK(decodeAll(out.stream, &clip));
  TASK_CHECK(clip.frames.size() == 7);
  return 0;
}

static int case_header_fields(void) {
  const int W = 64, H = 48;
  std::vector<std::vector<uint8_t>> frames(7);
  for (int i = 0; i < 7; i++) makeFrame(frames[i], W, H, i);
  EncodeOutput out;
  TASK_CHECK(encodeAll(frames, W, H, 9, nullptr, &out));

  ParsedStream ps;
  TASK_CHECK(parseStream(out.stream, &ps));
  TASK_CHECK(ps.width == W && ps.height == H);

  bool sawI = false, sawB = false;
  for (const ParsedPicture& p : ps.pictures) {
    TASK_CHECK(p.temporalReference < 1024);
    if (p.codingType == 1) {
      sawI = true;
    } else {
      TASK_CHECK(p.codingType == 3);
      sawB = true;
      // Both directions half-pel (full_pel == 0), f_code == 1.
      TASK_CHECK(p.fullPelForward == false);
      TASK_CHECK(p.fullPelBackward == false);
      TASK_CHECK(p.forwardFCode == 1);
      TASK_CHECK(p.backwardFCode == 1);
    }
  }
  TASK_CHECK(sawI && sawB);

  // temporal_reference follows display numbering, not coding order: the
  // first three emitted pictures are I0, I3, B1 (coding order) but their
  // references must read 0, 3, 1.
  TASK_CHECK(ps.pictures.size() == 7);
  TASK_CHECK(ps.pictures[0].temporalReference == 0);
  TASK_CHECK(ps.pictures[1].temporalReference == 3);
  TASK_CHECK(ps.pictures[2].temporalReference == 1);
  TASK_CHECK(ps.pictures[3].temporalReference == 2);
  TASK_CHECK(ps.pictures[4].temporalReference == 6);
  return 0;
}

static int case_plan_directions_vectors_cbp(void) {
  const int W = 64, H = 48;  // 4 x 3 = 12 macroblocks
  const int mbCount = (W / 16) * (H / 16);
  std::vector<std::vector<uint8_t>> frames(4);
  for (int i = 0; i < 4; i++) makeFrame(frames[i], W, H, i, 1);

  std::vector<std::vector<BIntervalMacroblockPlan>> plans(4);
  plans[1].resize(mbCount);
  plans[2].resize(mbCount);
  // Display 1: inta(0), forward(1), backward(2), bidi(3) across the first row,
  // then a mix with distinctive (in-range, including negative odd) vectors.
  const BIntervalMode modes[4] = {BIntervalMode::kIntra, BIntervalMode::kForward,
                                  BIntervalMode::kBackward, BIntervalMode::kBidirectional};
  for (int m = 0; m < mbCount; m++) {
    plans[1][m].mode = modes[m % 4];
    plans[1][m].forward = {(int8_t)((m % 7) - 3), (int8_t)((m % 5) - 2)};
    plans[1][m].backward = {(int8_t)((m % 9) - 4), (int8_t)(4 - (m % 8))};
    plans[2][m] = plans[1][m];
  }
  plans[3].clear();  // no plan: default all-zero bidirectional

  EncodeOutput out;
  TASK_CHECK(encodeAll(frames, W, H, 10, &plans, &out));
  ParsedStream ps;
  TASK_CHECK(parseStream(out.stream, &ps));

  // For both B pictures (displays 1 and 2) check every non-skipped macroblock
  // matches its plan's mode and vectors exactly.
  for (int d = 1; d <= 2; d++) {
    const ParsedPicture* pic = findPictureByDisplay(ps, d);
    TASK_CHECK(pic != nullptr && pic->codingType == 3);
    TASK_CHECK((int)pic->macroblocks.size() == mbCount);
    for (int m = 0; m < mbCount; m++) {
      const ParsedMb& mb = pic->macroblocks[m];
      TASK_CHECK(mb.mbX == m % (W / 16) && mb.mbY == m / (W / 16));
      const BIntervalMacroblockPlan& p = plans[d][m];
      if (p.mode == BIntervalMode::kIntra) {
        TASK_CHECK(mb.intra);
        TASK_CHECK(!mb.hasForward && !mb.hasBackward);
        continue;
      }
      TASK_CHECK(!mb.intra);
      TASK_CHECK(!mb.skipped);  // checkerboard content -> nonzero residual
      bool wantF = p.mode == BIntervalMode::kForward || p.mode == BIntervalMode::kBidirectional;
      bool wantB = p.mode == BIntervalMode::kBackward || p.mode == BIntervalMode::kBidirectional;
      TASK_CHECK(mb.hasForward == wantF);
      TASK_CHECK(mb.hasBackward == wantB);
      if (wantF) {
        TASK_CHECK(mb.fwdX == p.forward.x && mb.fwdY == p.forward.y);
      }
      if (wantB) {
        TASK_CHECK(mb.bwdX == p.backward.x && mb.bwdY == p.backward.y);
      }
      // cbp consistency: a coded macroblock's pattern bits match its blocks.
      if (mb.hasCbp) {
        TASK_CHECK(mb.cbp != 0);
        for (int b = 0; b < 6; b++) TASK_CHECK(mb.coded[b] == ((mb.cbp >> (5 - b)) & 1));
      }
    }
  }

  // Display 3 has no plan: every non-skipped macroblock uses two zero vectors.
  const ParsedPicture* pic3 = findPictureByDisplay(ps, 3);
  TASK_CHECK(pic3 != nullptr);
  for (const ParsedMb& mb : pic3->macroblocks) {
    TASK_CHECK(!mb.intra);
    if (mb.skipped) continue;
    TASK_CHECK(mb.hasForward && mb.hasBackward);
    TASK_CHECK(mb.fwdX == 0 && mb.fwdY == 0 && mb.bwdX == 0 && mb.bwdY == 0);
  }
  DecodedClip clip;
  TASK_CHECK(decodeAll(out.stream, &clip));
  TASK_CHECK(clip.frames.size() == 4);
  return 0;
}

static int case_skip_runs_interior(void) {
  // Build B sources equal to the prediction from the reconstructed anchors
  // (zero residual) under the default all-zero bidirectional plan. Interior
  // macroblocks then have nothing to code and may be written as skips.
  const int W = 64, H = 48;  // 4 columns: indices 0,1,2,3
  const int qp = 20;
  std::vector<std::vector<uint8_t>> src(7);
  for (int i = 0; i < 7; i++) makeFrame(src[i], W, H, i, 0);
  std::vector<std::vector<uint8_t>> rebuilt;
  TASK_CHECK(buildPredictionMatchedB(src, W, H, qp, {}, &rebuilt));
  EncodeOutput out;
  TASK_CHECK(encodeAll(rebuilt, W, H, qp, nullptr, &out));
  ParsedStream ps;
  TASK_CHECK(parseStream(out.stream, &ps));
  DecodedClip clip;
  TASK_CHECK(decodeAll(out.stream, &clip));
  TASK_CHECK(clip.frames.size() == 7);
  // Reconstructed anchors are unchanged; B displays now equal their rebuilt
  // (prediction-matched) source up to quantization/IDCT noise.
  int reconMismatch = 0;
  for (int d = 0; d < 7; d++) {
    // Anchors only need to be self-consistent; B displays are checked against
    // the rebuilt (prediction-matched) source.
    if (d % 3 == 0) continue;
    int diff = maxAbsDiff(clip.frames[d], rebuilt[d], (size_t)W * H * 3 / 2);
    if (diff > 2) reconMismatch++;
  }
  TASK_CHECK(reconMismatch == 0);

  // At least one B picture must contain interior skips, and every skip must
  // satisfy the inheritance and slice-endpoint rules.
  int totalSkipped = 0;
  bool sawB = false;
  for (const ParsedPicture& pic : ps.pictures) {
    if (pic.codingType != 3) continue;
    sawB = true;
    int mbc = W / 16;
    TASK_CHECK((int)pic.macroblocks.size() == mbc * (H / 16));
    for (int row = 0; row < H / 16; row++) {
      for (int col = 0; col < mbc; col++) {
        const ParsedMb& mb = pic.macroblocks[row * mbc + col];
        if (!mb.skipped) continue;
        totalSkipped++;
        // First (col 0) and last (col mbc-1) macroblocks may never be skipped.
        TASK_CHECK(col != 0 && col != mbc - 1);
        // A skipped macroblock inherits the prior *real* macroblock's mode
        // and vectors (a run of consecutive skips all inherit the same
        // state), so the nearest preceding non-skip must match exactly.
        int p = col - 1;
        while (p >= 0 && pic.macroblocks[row * mbc + p].skipped) p--;
        TASK_CHECK(p >= 0);
        const ParsedMb& prev = pic.macroblocks[row * mbc + p];
        TASK_CHECK(prev.hasForward == mb.hasForward);
        TASK_CHECK(prev.hasBackward == mb.hasBackward);
        TASK_CHECK(prev.fwdX == mb.fwdX && prev.fwdY == mb.fwdY);
        TASK_CHECK(prev.bwdX == mb.bwdX && prev.bwdY == mb.bwdY);
      }
      // Every row's last macroblock is explicitly coded.
      TASK_CHECK(!pic.macroblocks[row * mbc + mbc - 1].skipped);
    }
  }
  TASK_CHECK(sawB);
  TASK_CHECK(totalSkipped >= 1);

  // The decoded B pictures must reproduce the prediction (zero residual).
  for (int d = 1; d <= 6; d++) {
    if (d % 3 == 0) continue;
    int past = (d / 3) * 3, future = past + 3;
    if (future >= 7) continue;
    for (int row = 0; row < H / 16; row++) {
      for (int col = 0; col < W / 16; col++) {
        int32_t predY[256], predU[64], predV[64];
        refPredictMacroblock(clip.frames[past], clip.frames[future], W, H, col, row, 3, 0, 0, 0,
                             0, predY, predU, predV);
        for (int y = 0; y < 16; y++) {
          for (int x = 0; x < 16; x++) {
            int got = clip.frames[d][(size_t)(row * 16 + y) * W + col * 16 + x];
            TASK_CHECK(std::abs(got - predY[y * 16 + x]) <= 1);
          }
        }
      }
    }
  }
  return 0;
}

static int case_skip_requires_matching_mode(void) {
  // Same zero-residual B sources, but a plan deliberately changes prediction
  // mode/vector on interior macroblocks: those must NOT be written as skips,
  // because a skip would inherit the *previous* macroblock's mode/vector
  // (clause 7.6.6) and so reconstruct differently.
  const int W = 64, H = 48;
  const int mbCount = 12;
  const int qp = 20;
  std::vector<std::vector<uint8_t>> src(7);
  for (int i = 0; i < 7; i++) makeFrame(src[i], W, H, i, 0);

  std::vector<std::vector<BIntervalMacroblockPlan>> plans(7);
  for (int d = 1; d <= 6; d++) {
    if (d % 3 == 0) continue;
    plans[d].resize(mbCount);
    for (int m = 0; m < mbCount; m++) {
      // Alternate forward-only and backward-only with varying vectors so
      // neighbours never share the same skip-inheritable state.
      if (m % 2 == 0) {
        plans[d][m].mode = BIntervalMode::kForward;
        plans[d][m].forward = {(int8_t)((m % 5) - 2), 0};
      } else {
        plans[d][m].mode = BIntervalMode::kBackward;
        plans[d][m].backward = {(int8_t)(2 - (m % 5)), 0};
      }
    }
  }
  std::vector<std::vector<uint8_t>> rebuilt;
  TASK_CHECK(buildPredictionMatchedB(src, W, H, qp, plans, &rebuilt));
  EncodeOutput out;
  TASK_CHECK(encodeAll(rebuilt, W, H, qp, &plans, &out));
  ParsedStream ps;
  TASK_CHECK(parseStream(out.stream, &ps));

  bool sawB = false;
  for (const ParsedPicture& pic : ps.pictures) {
    if (pic.codingType != 3) continue;
    sawB = true;
    TASK_CHECK((int)pic.macroblocks.size() == mbCount);
    for (const ParsedMb& mb : pic.macroblocks) {
      TASK_CHECK(!mb.skipped);  // all explicitly coded: none would inherit correctly
    }
    // Confirm the parsed directions match the plan (i.e. this is genuinely
    // the alternating-mode case, not a decode of some other content).
    const ParsedPicture* found = &pic;
    int d = found->temporalReference % 1024;
    for (int m = 0; m < mbCount; m++) {
      bool wantF = plans[d][m].mode == BIntervalMode::kForward;
      bool wantB = plans[d][m].mode == BIntervalMode::kBackward;
      TASK_CHECK(pic.macroblocks[m].hasForward == wantF);
      TASK_CHECK(pic.macroblocks[m].hasBackward == wantB);
    }
  }
  TASK_CHECK(sawB);
  DecodedClip clip;
  TASK_CHECK(decodeAll(out.stream, &clip));
  TASK_CHECK(clip.frames.size() == 7);
  return 0;
}

static int case_residual_block_reference(void) {
  // Verify one residual B block against an independent dequantize + direct
  // cosine IDCT, with the prediction taken from the decoded anchors.
  const int W = 64, H = 48;
  std::vector<std::vector<uint8_t>> frames(4);
  for (int i = 0; i < 4; i++) makeFrame(frames[i], W, H, i, 0);

  std::vector<std::vector<BIntervalMacroblockPlan>> plans(4);
  plans[1].resize(12);
  plans[2].resize(12);
  for (int m = 0; m < 12; m++) {
    plans[1][m].mode = BIntervalMode::kBidirectional;
    plans[1][m].forward = {(int8_t)(m % 4), (int8_t)((m % 3) - 1)};
    plans[1][m].backward = {(int8_t)(1 - m % 3), (int8_t)(m % 2)};
    plans[2][m] = plans[1][m];
  }
  EncodeOutput out;
  TASK_CHECK(encodeAll(frames, W, H, 6, &plans, &out));
  ParsedStream ps;
  TASK_CHECK(parseStream(out.stream, &ps));
  DecodedClip clip;
  TASK_CHECK(decodeAll(out.stream, &clip));
  TASK_CHECK(clip.frames.size() == 4);

  // Choose a B macroblock that actually carries inter residual.
  const ParsedPicture* pic = nullptr;
  const ParsedMb* chosen = firstBMb(ps, &pic,
                                    [](const ParsedMb& mb) { return !mb.intra && mb.hasCbp; });
  TASK_CHECK(chosen != nullptr);
  int d = pic->temporalReference % 1024;
  int pastDisp, futureDisp;
  TASK_CHECK(surroundingAnchors(ps, d, &pastDisp, &futureDisp));
  TASK_CHECK(pastDisp < (int)clip.frames.size() && futureDisp < (int)clip.frames.size());

  const int qscale = 6;
  int32_t predY[256], predU[64], predV[64];
  int mode = (chosen->hasForward && chosen->hasBackward) ? 3
             : chosen->hasForward                      ? 1
                                                       : 2;
  refPredictMacroblock(clip.frames[pastDisp], clip.frames[futureDisp], W, H, chosen->mbX,
                       chosen->mbY, mode, chosen->fwdX, chosen->fwdY, chosen->bwdX, chosen->bwdY,
                       predY, predU, predV);

  const int32_t* preds[6] = {predY, predY, predY, predY, predU, predV};
  static const int offX[6] = {0, 8, 0, 8, 0, 0};
  static const int offY[6] = {0, 0, 8, 8, 0, 0};
  int checkedBlocks = 0;
  for (int b = 0; b < 6; b++) {
    if (!chosen->coded[b]) continue;
    int32_t coef[64], resid[64];
    ref::dequantInter(chosen->blocks[b], qscale, kDefaultNonIntraMatrix, coef);
    ref::idct(coef, resid);
    checkedBlocks++;
    if (b < 4) {
      int baseX = chosen->mbX * 16 + offX[b], baseY = chosen->mbY * 16 + offY[b];
      for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 8; x++) {
          int pred = preds[b][(offY[b] + y) * 16 + (offX[b] + x)];
          int want = pred + resid[y * 8 + x];
          if (want < 0) want = 0;
          if (want > 255) want = 255;
          int got = clip.frames[d][(size_t)(baseY + y) * W + baseX + x];
          TASK_CHECK(std::abs(got - want) <= 1);  // IDCT accuracy bound
        }
      }
    } else {
      int baseX = chosen->mbX * 8, baseY = chosen->mbY * 8;
      const uint8_t* plane = clip.frames[d].data() + (size_t)W * H +
                             (b == 5 ? (size_t)(W / 2) * (H / 2) : 0);
      int cw = W / 2;
      for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 8; x++) {
          int pred = preds[b][y * 8 + x];
          int want = pred + resid[y * 8 + x];
          if (want < 0) want = 0;
          if (want > 255) want = 255;
          int got = plane[(size_t)(baseY + y) * cw + baseX + x];
          TASK_CHECK(std::abs(got - want) <= 1);
        }
      }
    }
  }
  TASK_CHECK(checkedBlocks >= 1);

  // And the same check for an intra-coded macroblock in a B picture: the
  // residual stands alone (no prediction), validated with the intra dequant.
  const ParsedMb* intraMb = firstBMb(ps, &pic, [](const ParsedMb& mb) { return mb.intra; });
  if (intraMb) {
    int d2 = pic->temporalReference % 1024;
    for (int b = 0; b < 6; b++) {
      int32_t coef[64], resid[64];
      ref::dequantIntra(intraMb->blocks[b], qscale, kDefaultIntraMatrix, coef);
      ref::idct(coef, resid);
      if (b < 4) {
        int baseX = intraMb->mbX * 16 + offX[b], baseY = intraMb->mbY * 16 + offY[b];
        for (int y = 0; y < 8; y++) {
          for (int x = 0; x < 8; x++) {
            int want = resid[y * 8 + x];
            if (want < 0) want = 0;
            if (want > 255) want = 255;
            int got = clip.frames[d2][(size_t)(baseY + y) * W + baseX + x];
            TASK_CHECK(std::abs(got - want) <= 1);
          }
        }
      }
    }
  }
  return 0;
}

static int case_temporal_reference_wrap(void) {
  // > 1024 pictures: temporal_reference wraps modulo 1024 while display
  // numbering keeps counting. 16x16 keeps this cheap.
  const int W = 16, H = 16;
  const int N = 1031;
  TinyMPGBEncoder<> enc;
  TASK_CHECK(enc.setSize(W, H));
  std::vector<uint8_t> frame((size_t)W * H * 3 / 2), buf(1 << 20);
  std::vector<int> trForDisplay(N, -1);
  int nextIndex = 0;
  auto drain = [&]() -> bool {
    for (;;) {
      size_t n = 0;
      BIntervalPictureInfo info;
      BIntervalStatus st = enc.takePicture(buf.data(), buf.size(), &n, &info);
      if (st == BIntervalStatus::kNoOutput) return true;
      if (st != BIntervalStatus::kOk) return false;
      if (info.displayNumber >= 0 && info.displayNumber < N) {
        trForDisplay[info.displayNumber] = info.temporalReference;
      }
      nextIndex++;
    }
  };
  for (int i = 0; i < N; i++) {
    makeFrame(frame, W, H, i, 0);
    TASK_CHECK(enc.submitFrame(frame.data(), frame.data() + W * H,
                               frame.data() + W * H + (W / 2) * (H / 2), 10) ==
               BIntervalStatus::kOk);
    TASK_CHECK(drain());
  }
  TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
  TASK_CHECK(drain());
  TASK_CHECK(nextIndex == N);
  for (int i = 0; i < N; i++) TASK_CHECK(trForDisplay[i] == (i % 1024));
  return 0;
}

// ---------------------------------------------------------------------------
// REFERENCES group: does prediction actually use the reconstructed anchors?
// ---------------------------------------------------------------------------

// Encodes `frames` twice: first to learn the reconstructed anchors, then with
// the B sources rebuilt to exactly equal the motion-compensated prediction
// from those anchors (so their residual is zero and the decoded B picture
// must agree with the reference prediction to within 1).
static bool buildPredictionMatchedB(const std::vector<std::vector<uint8_t>>& anchorsAndSrc,
                                    int W, int H, int qp,
                                    const std::vector<std::vector<BIntervalMacroblockPlan>>& plans,
                                    std::vector<std::vector<uint8_t>>* rebuilt) {
  // Pass 1: encode the caller's frames to recover reconstructed anchors.
  EncodeOutput pass1;
  if (!encodeAll(anchorsAndSrc, W, H, qp, &plans, &pass1)) return false;
  DecodedClip clip1;
  if (!decodeAll(pass1.stream, &clip1)) return false;
  if (clip1.frames.size() != anchorsAndSrc.size()) return false;

  *rebuilt = anchorsAndSrc;
  // For every B display d, replace its source with the prediction from the
  // decoded surrounding anchors.
  for (size_t d = 0; d < anchorsAndSrc.size(); d++) {
    if (d % 3 == 0) continue;  // anchor display
    int past = (int)((d / 3) * 3);
    int future = past + 3;
    if (future >= (int)anchorsAndSrc.size()) continue;  // no full interval here
    bool havePlan = !plans.empty() && !plans[d].empty();
    std::vector<uint8_t>& dst = (*rebuilt)[d];
    dst.assign((size_t)W * H * 3 / 2, 0);
    int mbc = W / 16;
    for (int mbY = 0; mbY < H / 16; mbY++) {
      for (int mbX = 0; mbX < mbc; mbX++) {
        BIntervalMacroblockPlan p;  // default: bidirectional, zero vectors
        if (havePlan) p = plans[d][mbY * mbc + mbX];
        if (p.mode == BIntervalMode::kIntra) continue;
        int mode = (p.mode == BIntervalMode::kBidirectional) ? 3
                   : (p.mode == BIntervalMode::kForward)     ? 1
                                                             : 2;
        int32_t predY[256], predU[64], predV[64];
        refPredictMacroblock(clip1.frames[past], clip1.frames[future], W, H, mbX, mbY, mode,
                             p.forward.x, p.forward.y, p.backward.x, p.backward.y, predY, predU,
                             predV);
        for (int y = 0; y < 16; y++) {
          for (int x = 0; x < 16; x++) {
            dst[(size_t)(mbY * 16 + y) * W + mbX * 16 + x] = (uint8_t)predY[y * 16 + x];
          }
        }
        int cw = W / 2, ch = H / 2;
        uint8_t* u = dst.data() + (size_t)W * H;
        uint8_t* v = u + (size_t)cw * ch;
        for (int y = 0; y < 8; y++) {
          for (int x = 0; x < 8; x++) {
            u[(size_t)(mbY * 8 + y) * cw + mbX * 8 + x] = (uint8_t)predU[y * 8 + x];
            v[(size_t)(mbY * 8 + y) * cw + mbX * 8 + x] = (uint8_t)predV[y * 8 + x];
          }
        }
      }
    }
  }
  return true;
}

static int case_anchors_are_reconstructed_not_source(void) {
  // High QP so the reconstructed anchors differ noticeably from the source
  // samples. If the encoder predicted B from the *source* anchors instead of
  // the reconstructed (quantized) ones, the decoded B would not match the
  // prediction derived from the decoder's own anchor frames.
  const int W = 64, H = 48;
  const int qp = 24;
  std::vector<std::vector<uint8_t>> src(7);
  for (int i = 0; i < 7; i++) makeFrame(src[i], W, H, i, 1);  // high contrast

  std::vector<std::vector<BIntervalMacroblockPlan>> plans(7);
  for (int d = 1; d <= 6; d++) {
    plans[d].resize(12);
    for (int m = 0; m < 12; m++) {
      plans[d][m].mode = BIntervalMode::kBidirectional;
      plans[d][m].forward = {(int8_t)((m % 5) - 2), (int8_t)((m % 3) - 1)};
      plans[d][m].backward = {(int8_t)(1 - m % 4), (int8_t)(m % 3)};
    }
  }

  std::vector<std::vector<uint8_t>> rebuilt;
  TASK_CHECK(buildPredictionMatchedB(src, W, H, qp, plans, &rebuilt));
  EncodeOutput out;
  TASK_CHECK(encodeAll(rebuilt, W, H, qp, &plans, &out));
  ParsedStream ps;
  TASK_CHECK(parseStream(out.stream, &ps));
  DecodedClip clip;
  TASK_CHECK(decodeAll(out.stream, &clip));
  TASK_CHECK(clip.frames.size() == 7);
  if (clip.frames.size() != 7) return 1;
  (void)ps;

  // Reference prediction built from the *decoder's own* anchor frames must
  // match the decoded B pictures (zero residual, up to IDCT/clip noise).
  for (int d = 1; d <= 6; d++) {
    if (d % 3 == 0) continue;
    int past = (d / 3) * 3;
    int future = past + 3;
    if (future >= 7) continue;
    for (int row = 0; row < 3; row++) {
      for (int col = 0; col < 4; col++) {
        const BIntervalMacroblockPlan& p = plans[d][row * 4 + col];
        int mode = (p.mode == BIntervalMode::kBidirectional) ? 3
                   : (p.mode == BIntervalMode::kForward)     ? 1
                                                             : 2;
        int32_t predY[256], predU[64], predV[64];
        refPredictMacroblock(clip.frames[past], clip.frames[future], W, H, col, row, mode,
                             p.forward.x, p.forward.y, p.backward.x, p.backward.y, predY, predU,
                             predV);
        int cw = W / 2, ch = H / 2;
        for (int y = 0; y < 16; y++) {
          for (int x = 0; x < 16; x++) {
            int got = clip.frames[d][(size_t)(row * 16 + y) * W + col * 16 + x];
            TASK_CHECK(std::abs(got - predY[y * 16 + x]) <= 1);
          }
        }
        for (int y = 0; y < 8; y++) {
          for (int x = 0; x < 8; x++) {
            const uint8_t* u = clip.frames[d].data() + (size_t)W * H;
            const uint8_t* v = u + (size_t)cw * ch;
            TASK_CHECK(std::abs((int)u[(size_t)(row * 8 + y) * cw + col * 8 + x] -
                                predU[y * 8 + x]) <= 1);
            TASK_CHECK(std::abs((int)v[(size_t)(row * 8 + y) * cw + col * 8 + x] -
                                predV[y * 8 + x]) <= 1);
          }
        }
      }
    }
  }

  // And a source-anchor-based prediction must differ measurably somewhere,
  // proving the anchor distinction is a real one (not a no-op at this QP).
  // Compare the decoded display 1 against a prediction built from the
  // *submitted* (pre-quantization) anchors.
  {
    int d = 1;
    int32_t srcPredY[256], srcPredU[64], srcPredV[64];
    const BIntervalMacroblockPlan& p = plans[d][0];
    refPredictMacroblock(rebuilt[0], rebuilt[3], W, H, 0, 0, 3, p.forward.x, p.forward.y,
                         p.backward.x, p.backward.y, srcPredY, srcPredU, srcPredV);
    int worst = 0;
    for (int y = 0; y < 16; y++) {
      for (int x = 0; x < 16; x++) {
        int got = clip.frames[d][(size_t)y * W + x];
        worst = std::max(worst, std::abs(got - srcPredY[y * 16 + x]));
      }
    }
    TASK_CHECK(worst > 2);  // source-based prediction is visibly wrong here
  }
  return 0;
}

static int case_bidirectional_rounding(void) {
  // Two-step bidirectional averaging: each direction is rounded on its own,
  // then averaged round-half-up. Build B sources from the reconstructed
  // anchors so residuals vanish and the decoded pixels equal the reference
  // prediction exactly.
  const int W = 64, H = 48;
  const int qp = 20;
  std::vector<std::vector<uint8_t>> src(7);
  for (int i = 0; i < 7; i++) makeFrame(src[i], W, H, i, 1);

  std::vector<std::vector<BIntervalMacroblockPlan>> plans(7);
  // Odd half-pel offsets in both directions on every macroblock.
  for (int d = 1; d <= 6; d++) {
    plans[d].resize(12);
    for (int m = 0; m < 12; m++) {
      plans[d][m].mode = BIntervalMode::kBidirectional;
      plans[d][m].forward = {(int8_t)((m % 4) * 2 + 1), (int8_t)((m % 3) * 2 + 1)};
      plans[d][m].backward = {(int8_t)(-((m % 4) * 2 + 1)), (int8_t)(-((m % 3) * 2 - 1))};
    }
  }
  std::vector<std::vector<uint8_t>> rebuilt;
  TASK_CHECK(buildPredictionMatchedB(src, W, H, qp, plans, &rebuilt));
  EncodeOutput out;
  TASK_CHECK(encodeAll(rebuilt, W, H, qp, &plans, &out));
  DecodedClip clip;
  TASK_CHECK(decodeAll(out.stream, &clip));
  TASK_CHECK(clip.frames.size() == 7);
  if (clip.frames.size() != 7) return 1;

  bool sawRoundingMismatch = false;  // proves the test is sensitive to the +1
  for (int d = 1; d <= 6; d++) {
    if (d % 3 == 0) continue;
    int past = (d / 3) * 3, future = past + 3;
    if (future >= 7) continue;
    for (int row = 0; row < 3; row++) {
      for (int col = 0; col < 4; col++) {
        const BIntervalMacroblockPlan& p = plans[d][row * 4 + col];
        int32_t predY[256], predU[64], predV[64];
        refPredictMacroblock(clip.frames[past], clip.frames[future], W, H, col, row, 3,
                             p.forward.x, p.forward.y, p.backward.x, p.backward.y, predY, predU,
                             predV);
        for (int y = 0; y < 16; y++) {
          for (int x = 0; x < 16; x++) {
            int got = clip.frames[d][(size_t)(row * 16 + y) * W + col * 16 + x];
            TASK_CHECK(std::abs(got - predY[y * 16 + x]) <= 1);
            // A truncated average would differ from the correct round-half-up
            // result on at least one sample; record that this case actually
            // discriminates it.
            int f = refPredictedSample(clip.frames[past].data(), W, W, H,
                                       col * 16 + x + (p.forward.x >> 1),
                                       row * 16 + y + (p.forward.y >> 1), p.forward.x & 1,
                                       p.forward.y & 1);
            int b = refPredictedSample(clip.frames[future].data(), W, W, H,
                                       col * 16 + x + (p.backward.x >> 1),
                                       row * 16 + y + (p.backward.y >> 1), p.backward.x & 1,
                                       p.backward.y & 1);
            if (((f + b + 1) >> 1) != ((f + b) >> 1)) sawRoundingMismatch = true;
          }
        }
      }
    }
  }
  TASK_CHECK(sawRoundingMismatch);
  return 0;
}

static int case_chroma_odd_vectors(void) {
  // Odd luma vectors -> chroma vector = luma / 2 with C truncation toward
  // zero, which differs from floor division for negative odd values. Use a
  // positive odd forward vector and a negative odd backward vector; build B
  // sources from the reconstructed anchors so residuals vanish.
  const int W = 64, H = 48;
  const int qp = 20;
  std::vector<std::vector<uint8_t>> src(7);
  for (int i = 0; i < 7; i++) makeFrame(src[i], W, H, i, 1);

  std::vector<std::vector<BIntervalMacroblockPlan>> plans(7);
  for (int d = 1; d <= 6; d++) {
    plans[d].resize(12);
    for (int m = 0; m < 12; m++) {
      plans[d][m].mode = BIntervalMode::kBidirectional;
      plans[d][m].forward = {3, 1};   // positive odd
      plans[d][m].backward = {-3, -1};  // negative odd: /2 truncates to -1, floors to -2
    }
  }
  std::vector<std::vector<uint8_t>> rebuilt;
  TASK_CHECK(buildPredictionMatchedB(src, W, H, qp, plans, &rebuilt));
  EncodeOutput out;
  TASK_CHECK(encodeAll(rebuilt, W, H, qp, &plans, &out));
  DecodedClip clip;
  TASK_CHECK(decodeAll(out.stream, &clip));
  TASK_CHECK(clip.frames.size() == 7);
  if (clip.frames.size() != 7) return 1;

  bool truncDiffersFromFloor = false;
  for (int d = 1; d <= 6; d++) {
    if (d % 3 == 0) continue;
    int past = (d / 3) * 3, future = past + 3;
    if (future >= 7) continue;
    for (int row = 0; row < 3; row++) {
      for (int col = 0; col < 4; col++) {
        int32_t predY[256], predU[64], predV[64];
        refPredictMacroblock(clip.frames[past], clip.frames[future], W, H, col, row, 3, 3, 1, -3,
                             -1, predY, predU, predV);
        int cw = W / 2, ch = H / 2;
        const uint8_t* u = clip.frames[d].data() + (size_t)W * H;
        const uint8_t* v = u + (size_t)cw * ch;
        for (int y = 0; y < 8; y++) {
          for (int x = 0; x < 8; x++) {
            int gotU = u[(size_t)(row * 8 + y) * cw + col * 8 + x];
            int gotV = v[(size_t)(row * 8 + y) * cw + col * 8 + x];
            TASK_CHECK(std::abs(gotU - predU[y * 8 + x]) <= 1);
            TASK_CHECK(std::abs(gotV - predV[y * 8 + x]) <= 1);
          }
        }
        // Show trunc-vs-floor actually differs for this chroma position.
        int truncX = -3 / 2, floorX = (-3) >> 1;
        if (truncX != floorX) truncDiffersFromFloor = true;
      }
    }
  }
  TASK_CHECK(truncDiffersFromFloor);
  return 0;
}

static int case_b_not_used_as_reference(void) {
  // Two B pictures between the same anchors, with different plans and (once
  // buildPredictionMatchedB) different content. Each must decode to its own
  // anchor-based prediction; if a B picture were wrongly used as a reference
  // for its neighbour, the second would not match.
  const int W = 64, H = 48;
  const int qp = 18;
  std::vector<std::vector<uint8_t>> src(7);
  for (int i = 0; i < 7; i++) makeFrame(src[i], W, H, i, 1);

  std::vector<std::vector<BIntervalMacroblockPlan>> plans(7);
  plans[1].resize(12);
  plans[2].resize(12);
  plans[4].resize(12);
  plans[5].resize(12);
  for (int m = 0; m < 12; m++) {
    plans[1][m].mode = BIntervalMode::kBidirectional;
    plans[1][m].forward = {(int8_t)(m % 3), 0};
    plans[1][m].backward = {0, (int8_t)(m % 3)};
    // Display 2 uses clearly different vectors from display 1.
    plans[2][m].mode = BIntervalMode::kBidirectional;
    plans[2][m].forward = {(int8_t)(-2 + m % 2), 1};
    plans[2][m].backward = {1, (int8_t)(-1 + m % 2)};
    plans[4][m] = plans[1][m];
    plans[5][m] = plans[2][m];
  }
  std::vector<std::vector<uint8_t>> rebuilt;
  TASK_CHECK(buildPredictionMatchedB(src, W, H, qp, plans, &rebuilt));
  EncodeOutput out;
  TASK_CHECK(encodeAll(rebuilt, W, H, qp, &plans, &out));
  DecodedClip clip;
  TASK_CHECK(decodeAll(out.stream, &clip));
  TASK_CHECK(clip.frames.size() == 7);
  if (clip.frames.size() != 7) return 1;

  for (int d = 1; d <= 6; d++) {
    if (d % 3 == 0) continue;
    int past = (d / 3) * 3, future = past + 3;
    if (future >= 7) continue;
    for (int row = 0; row < 3; row++) {
      for (int col = 0; col < 4; col++) {
        const BIntervalMacroblockPlan& p = plans[d][row * 4 + col];
        int32_t predY[256], predU[64], predV[64];
        refPredictMacroblock(clip.frames[past], clip.frames[future], W, H, col, row, 3,
                             p.forward.x, p.forward.y, p.backward.x, p.backward.y, predY, predU,
                             predV);
        for (int y = 0; y < 16; y++) {
          for (int x = 0; x < 16; x++) {
            int got = clip.frames[d][(size_t)(row * 16 + y) * W + col * 16 + x];
            TASK_CHECK(std::abs(got - predY[y * 16 + x]) <= 1);
          }
        }
      }
    }
  }
  return 0;
}

static int case_tails_lengths_0_to_8(void) {
  // For every total length 0..8, decode the whole stream and confirm the
  // display sequence is exactly 0..N-1 with no lost or duplicated picture.
  const int W = 32, H = 16;
  for (int N = 0; N <= 8; N++) {
    std::vector<std::vector<uint8_t>> frames(N);
    for (int i = 0; i < N; i++) makeFrame(frames[i], W, H, i, 0);
    EncodeOutput out;
    TASK_CHECK(encodeAll(frames, W, H, 10, nullptr, &out));
    TASK_CHECK((int)out.infos.size() == N);
    std::vector<int> seen(N, 0);
    for (const BIntervalPictureInfo& info : out.infos) {
      TASK_CHECK(info.displayNumber >= 0 && info.displayNumber < N);
      if (N > 0) seen[info.displayNumber]++;
    }
    for (int i = 0; i < N; i++) TASK_CHECK(seen[i] == 1);
    DecodedClip clip;
    TASK_CHECK(decodeAll(out.stream, &clip));
    TASK_CHECK((int)clip.frames.size() == N);
    for (int i = 0; i < N; i++) {
      // Each display is lossy but must be closer to its own source than to
      // any other submitted frame (guards against wrong reordering).
      int best = -1, bestDiff = 1 << 30;
      for (int j = 0; j < N; j++) {
        int diff = maxAbsDiff(clip.frames[i], frames[j], (size_t)W * H * 3 / 2);
        if (diff < bestDiff) {
          bestDiff = diff;
          best = j;
        }
      }
      TASK_CHECK(best == i);
    }
  }
  return 0;
}

static int case_two_adjacent_intervals(void) {
  // 9 pictures = two full I..B..B..I intervals plus the start of a third;
  // checks structure across two anchor boundaries at once.
  const int W = 48, H = 32;
  std::vector<std::vector<uint8_t>> frames(9);
  for (int i = 0; i < 9; i++) makeFrame(frames[i], W, H, i, 0);
  EncodeOutput out;
  TASK_CHECK(encodeAll(frames, W, H, 9, nullptr, &out));
  const int wantDisp[9] = {0, 3, 1, 2, 6, 4, 5, 8, 7};
  const int wantType[9] = {1, 1, 3, 3, 1, 3, 3, 1, 3};
  TASK_CHECK((int)out.infos.size() == 9);
  for (int i = 0; i < 9; i++) {
    TASK_CHECK(out.infos[i].displayNumber == wantDisp[i]);
    TASK_CHECK(out.infos[i].codingType == wantType[i]);
  }
  ParsedStream ps;
  TASK_CHECK(parseStream(out.stream, &ps));
  // Anchors at display 0, 3, 6, 8 (the last promoted from what would have
  // been a B at the truncated tail).
  std::vector<int> anchorDisplays;
  for (const ParsedPicture& p : ps.pictures) {
    if (p.codingType == 1) anchorDisplays.push_back(p.temporalReference % 1024);
  }
  TASK_CHECK(anchorDisplays.size() == 4);
  TASK_CHECK(anchorDisplays[0] == 0 && anchorDisplays[1] == 3 && anchorDisplays[2] == 6 &&
             anchorDisplays[3] == 8);
  DecodedClip clip;
  TASK_CHECK(decodeAll(out.stream, &clip));
  TASK_CHECK(clip.frames.size() == 9);
  return 0;
}

// ---------------------------------------------------------------------------
// QUEUE group: submission/output/error semantics.
// ---------------------------------------------------------------------------

static int case_submit_take_flow(void) {
  const int W = 32, H = 16;
  std::vector<std::vector<uint8_t>> frames(7);
  for (int i = 0; i < 7; i++) makeFrame(frames[i], W, H, i, 0);
  TinyMPGBEncoder<> enc;
  TASK_CHECK(enc.setSize(W, H));
  std::vector<uint8_t> buf(1 << 20);
  auto submit = [&](int i) {
    const std::vector<uint8_t>& f = frames[i];
    return enc.submitFrame(f.data(), f.data() + W * H,
                           f.data() + W * H + (W / 2) * (H / 2), 8);
  };
  auto take = [&](size_t* n, BIntervalPictureInfo* info) {
    return enc.takePicture(buf.data(), buf.size(), n, info);
  };

  // Displays 0,1,2 produce nothing yet.
  for (int i = 0; i <= 2; i++) {
    TASK_CHECK(submit(i) == BIntervalStatus::kOk);
    size_t n = 123;
    BIntervalPictureInfo info;
    TASK_CHECK(take(&n, &info) == BIntervalStatus::kNoOutput);
    TASK_CHECK(n == 0);
    TASK_CHECK(!enc.hasOutput());
  }
  // Display 3 bursts four pictures: I0, I3, B1, B2.
  TASK_CHECK(submit(3) == BIntervalStatus::kOk);
  TASK_CHECK(enc.pendingPictures() == 4);
  int want1[4] = {0, 3, 1, 2};
  int wantType1[4] = {1, 1, 3, 3};
  for (int k = 0; k < 4; k++) {
    size_t n = 0;
    BIntervalPictureInfo info;
    TASK_CHECK(take(&n, &info) == BIntervalStatus::kOk);
    TASK_CHECK(n > 0);
    TASK_CHECK(info.displayNumber == want1[k]);
    TASK_CHECK(info.codingType == wantType1[k]);
  }
  size_t n = 9;
  BIntervalPictureInfo info;
  TASK_CHECK(take(&n, &info) == BIntervalStatus::kNoOutput);

  // Displays 4,5 are held; display 6 bursts I6, B4, B5.
  TASK_CHECK(submit(4) == BIntervalStatus::kOk);
  TASK_CHECK(!enc.hasOutput());
  TASK_CHECK(submit(5) == BIntervalStatus::kOk);
  TASK_CHECK(!enc.hasOutput());
  TASK_CHECK(submit(6) == BIntervalStatus::kOk);
  TASK_CHECK(enc.pendingPictures() == 3);
  int want2[3] = {6, 4, 5};
  int wantType2[3] = {1, 3, 3};
  for (int k = 0; k < 3; k++) {
    TASK_CHECK(take(&n, &info) == BIntervalStatus::kOk);
    TASK_CHECK(info.displayNumber == want2[k]);
    TASK_CHECK(info.codingType == wantType2[k]);
  }
  return 0;
}

static int case_busy_rejects_input(void) {
  const int W = 32, H = 16;
  std::vector<std::vector<uint8_t>> frames(4);
  for (int i = 0; i < 4; i++) makeFrame(frames[i], W, H, i, 0);
  TinyMPGBEncoder<> enc;
  TASK_CHECK(enc.setSize(W, H));
  std::vector<uint8_t> buf(1 << 20);
  for (int i = 0; i < 4; i++) {
    const std::vector<uint8_t>& f = frames[i];
    TASK_CHECK(enc.submitFrame(f.data(), f.data() + W * H,
                               f.data() + W * H + (W / 2) * (H / 2), 8) ==
               BIntervalStatus::kOk);
  }
  TASK_CHECK(enc.pendingPictures() == 4);
  // Undrained output: the next submit must be refused and NOT accepted (the
  // display counter must not advance, so after draining this frame takes
  // display number 4).
  const std::vector<uint8_t>& f = frames[0];
  TASK_CHECK(enc.submitFrame(f.data(), f.data() + W * H,
                             f.data() + W * H + (W / 2) * (H / 2), 8) ==
             BIntervalStatus::kRejectedBusy);
  TASK_CHECK(enc.pendingPictures() == 4);
  size_t n = 0;
  BIntervalPictureInfo info;
  int drained = 0;
  while (enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kOk) drained++;
  TASK_CHECK(drained == 4);
  // Now the rejected submission's re-submit is accepted and has display 4.
  TASK_CHECK(enc.submitFrame(f.data(), f.data() + W * H,
                             f.data() + W * H + (W / 2) * (H / 2), 8) ==
             BIntervalStatus::kOk);
  TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
  int maxDisplay = -1;
  while (enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kOk) {
    if (info.displayNumber > maxDisplay) maxDisplay = info.displayNumber;
  }
  TASK_CHECK(maxDisplay == 4);
  return 0;
}

static int case_short_output_retry(void) {
  // A failed take (buffer too small) must leave the queue untouched: a retry
  // with enough room returns exactly the bytes/metadata a failure-free run
  // would.
  const int W = 48, H = 32;
  std::vector<std::vector<uint8_t>> frames(7);
  for (int i = 0; i < 7; i++) makeFrame(frames[i], W, H, i, 0);
  EncodeOutput control;
  TASK_CHECK(encodeAll(frames, W, H, 8, nullptr, &control));

  TinyMPGBEncoder<> enc;
  TASK_CHECK(enc.setSize(W, H));
  std::vector<uint8_t> big(1 << 20), tiny(5);
  std::vector<std::vector<uint8_t>> retryPictures;
  std::vector<BIntervalPictureInfo> retryInfos;
  auto drainRetry = [&]() -> bool {
    for (;;) {
      size_t n = 0;
      BIntervalPictureInfo info;
      BIntervalStatus st = enc.takePicture(big.data(), big.size(), &n, &info);
      if (st == BIntervalStatus::kNoOutput) return true;
      if (st != BIntervalStatus::kOk) return false;
      retryPictures.emplace_back(big.begin(), big.begin() + (long)n);
      retryInfos.push_back(info);
    }
  };
  for (int i = 0; i < 7; i++) {
    const std::vector<uint8_t>& f = frames[i];
    TASK_CHECK(enc.submitFrame(f.data(), f.data() + W * H,
                               f.data() + W * H + (W / 2) * (H / 2), 8) ==
               BIntervalStatus::kOk);
    // First attempt each pending take with a tiny buffer; it must fail
    // without consuming anything.
    for (;;) {
      size_t n = 77;
      BIntervalPictureInfo info;
      BIntervalStatus st = enc.takePicture(tiny.data(), tiny.size(), &n, &info);
      if (st == BIntervalStatus::kNoOutput) break;
      TASK_CHECK(st == BIntervalStatus::kBufferTooSmall);
      TASK_CHECK(n == 0);
      // Retry the same take with a big buffer.
      TASK_CHECK(enc.takePicture(big.data(), big.size(), &n, &info) == BIntervalStatus::kOk);
      TASK_CHECK(n > tiny.size());
      retryPictures.emplace_back(big.begin(), big.begin() + (long)n);
      retryInfos.push_back(info);
    }
  }
  TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
  TASK_CHECK(drainRetry());

  TASK_CHECK(retryPictures.size() == control.pictures.size());
  TASK_CHECK(retryInfos.size() == control.infos.size());
  for (size_t i = 0; i < control.pictures.size() && i < retryPictures.size(); i++) {
    TASK_CHECK(retryPictures[i].size() == control.pictures[i].size());
    TASK_CHECK(memcmp(retryPictures[i].data(), control.pictures[i].data(),
                      control.pictures[i].size()) == 0);
    TASK_CHECK(retryInfos[i].displayNumber == control.infos[i].displayNumber);
    TASK_CHECK(retryInfos[i].codingType == control.infos[i].codingType);
    TASK_CHECK(retryInfos[i].temporalReference == control.infos[i].temporalReference);
  }
  return 0;
}

static int case_input_overwrite_safe(void) {
  // The encoder must own its copy of submitted pixels: overwriting the
  // caller's buffer right after a successful submit changes nothing.
  const int W = 48, H = 32;
  std::vector<std::vector<uint8_t>> frames(7);
  for (int i = 0; i < 7; i++) makeFrame(frames[i], W, H, i, 0);
  EncodeOutput control;
  TASK_CHECK(encodeAll(frames, W, H, 9, nullptr, &control));

  TinyMPGBEncoder<> enc;
  TASK_CHECK(enc.setSize(W, H));
  std::vector<uint8_t> buf(1 << 20);
  std::vector<std::vector<uint8_t>> pictures;
  std::vector<BIntervalPictureInfo> infos;
  auto drain = [&]() -> bool {
    for (;;) {
      size_t n = 0;
      BIntervalPictureInfo info;
      BIntervalStatus st = enc.takePicture(buf.data(), buf.size(), &n, &info);
      if (st == BIntervalStatus::kNoOutput) return true;
      if (st != BIntervalStatus::kOk) return false;
      pictures.emplace_back(buf.begin(), buf.begin() + (long)n);
      infos.push_back(info);
    }
  };
  // A single scratch frame we clobber after each submit.
  std::vector<uint8_t> scratch((size_t)W * H * 3 / 2);
  for (int i = 0; i < 7; i++) {
    memcpy(scratch.data(), frames[i].data(), scratch.size());
    TASK_CHECK(enc.submitFrame(scratch.data(), scratch.data() + W * H,
                               scratch.data() + W * H + (W / 2) * (H / 2), 9) ==
               BIntervalStatus::kOk);
    memset(scratch.data(), 0xEE, scratch.size());  // caller reuses its buffer
    TASK_CHECK(drain());
  }
  TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
  TASK_CHECK(drain());
  TASK_CHECK(pictures.size() == control.pictures.size());
  for (size_t i = 0; i < pictures.size() && i < control.pictures.size(); i++) {
    TASK_CHECK(pictures[i].size() == control.pictures[i].size());
    TASK_CHECK(memcmp(pictures[i].data(), control.pictures[i].data(),
                      pictures[i].size()) == 0);
  }
  return 0;
}

static int case_finish_and_reset(void) {
  const int W = 32, H = 16;
  std::vector<uint8_t> frame((size_t)W * H * 3 / 2);
  makeFrame(frame, W, H, 0, 0);
  std::vector<uint8_t> buf(1 << 20);
  size_t n = 0;
  BIntervalPictureInfo info;

  // Empty sequence: finish() emits nothing, take() reports no output.
  {
    TinyMPGBEncoder<> enc;
    TASK_CHECK(enc.setSize(W, H));
    TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
    TASK_CHECK(enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kNoOutput);
    TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
    TASK_CHECK(enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kNoOutput);
    // Submissions after finish are refused.
    TASK_CHECK(enc.submitFrame(frame.data(), frame.data() + W * H,
                               frame.data() + W * H + (W / 2) * (H / 2), 8) ==
               BIntervalStatus::kRejectedClosed);
  }

  // One picture: it is emitted as the final promoted I anchor, exactly once.
  {
    TinyMPGBEncoder<> enc;
    TASK_CHECK(enc.setSize(W, H));
    TASK_CHECK(enc.submitFrame(frame.data(), frame.data() + W * H,
                               frame.data() + W * H + (W / 2) * (H / 2), 8) ==
               BIntervalStatus::kOk);
    TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
    TASK_CHECK(enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kOk);
    TASK_CHECK(info.displayNumber == 0 && info.codingType == 1);
    TASK_CHECK(enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kNoOutput);
    // Repeated finish does not re-emit.
    TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
    TASK_CHECK(enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kNoOutput);
  }

  // Reset discards un-drained output and restarts display numbering at 0.
  {
    TinyMPGBEncoder<> enc;
    TASK_CHECK(enc.setSize(W, H));
    for (int i = 0; i < 4; i++) {
      TASK_CHECK(enc.submitFrame(frame.data(), frame.data() + W * H,
                                 frame.data() + W * H + (W / 2) * (H / 2), 8) ==
                 BIntervalStatus::kOk);
    }
    TASK_CHECK(enc.pendingPictures() == 4);
    enc.reset();
    TASK_CHECK(enc.pendingPictures() == 0);
    TASK_CHECK(enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kNoOutput);
    TASK_CHECK(enc.submitFrame(frame.data(), frame.data() + W * H,
                               frame.data() + W * H + (W / 2) * (H / 2), 8) ==
               BIntervalStatus::kOk);
    TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
    TASK_CHECK(enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kOk);
    TASK_CHECK(info.displayNumber == 0 && info.codingType == 1);
  }
  return 0;
}

static int case_drain_patterns(void) {
  // Draining only at finish(), or only every few submits, must yield the same
  // coding-order byte stream as draining after every submit - the output
  // queue is not allowed to drop or reorder pictures under backpressure.
  const int W = 48, H = 32;
  std::vector<std::vector<uint8_t>> frames(8);
  for (int i = 0; i < 8; i++) makeFrame(frames[i], W, H, i, 0);
  EncodeOutput control;
  TASK_CHECK(encodeAll(frames, W, H, 9, nullptr, &control));

  for (int cadence = 0; cadence < 2; cadence++) {
    TinyMPGBEncoder<> enc;
    TASK_CHECK(enc.setSize(W, H));
    std::vector<uint8_t> buf(1 << 20);
    std::vector<uint8_t> stream;
    std::vector<int> displays;
    auto drainAll = [&]() -> bool {
      for (;;) {
        size_t n = 0;
        BIntervalPictureInfo info;
        BIntervalStatus st = enc.takePicture(buf.data(), buf.size(), &n, &info);
        if (st == BIntervalStatus::kNoOutput) return true;
        if (st != BIntervalStatus::kOk) return false;
        stream.insert(stream.end(), buf.begin(), buf.begin() + (long)n);
        displays.push_back(info.displayNumber);
      }
    };
    for (size_t i = 0; i < frames.size(); i++) {
      const std::vector<uint8_t>& f = frames[i];
      // cadence 0: never drain until finish; cadence 1: drain every 3rd.
      // Undrained output is the caller's own pending queue, not a reason to
      // reject input, but once the bounded output queue is full further
      // submits are legitimately refused (kRejectedBusy); drain and retry in
      // that case - the coding-order stream must be unaffected either way.
      BIntervalStatus st = enc.submitFrame(f.data(), f.data() + W * H,
                                           f.data() + W * H + (W / 2) * (H / 2), 9);
      if (st == BIntervalStatus::kRejectedBusy) {
        TASK_CHECK(drainAll());
        st = enc.submitFrame(f.data(), f.data() + W * H,
                             f.data() + W * H + (W / 2) * (H / 2), 9);
      }
      TASK_CHECK(st == BIntervalStatus::kOk);
      if (cadence == 1 && (i % 3) == 2) TASK_CHECK(drainAll());
    }
    TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
    TASK_CHECK(drainAll());
    TASK_CHECK(stream.size() == control.stream.size());
    TASK_CHECK(memcmp(stream.data(), control.stream.data(), stream.size()) == 0);
    TASK_CHECK(displays.size() == control.infos.size());
    for (size_t i = 0; i < displays.size(); i++) {
      TASK_CHECK(displays[i] == control.infos[i].displayNumber);
    }
  }
  return 0;
}

static int case_size_reject_then_continue(void) {
  TinyMPGBEncoder<> enc;
  // Out-of-range / non-aligned sizes are refused, and no input is accepted
  // until a valid size is set.
  TASK_CHECK(!enc.setSize(17, 32));
  TASK_CHECK(!enc.setSize(32, 17));
  TASK_CHECK(!enc.setSize(0, 32));
  TASK_CHECK(!enc.setSize(32, 0));
  TASK_CHECK(!enc.setSize(368, 32));   // > MPG_MAX_WIDTH (352)
  TASK_CHECK(!enc.setSize(32, 304));   // > MPG_MAX_HEIGHT (288)
  TASK_CHECK(!enc.setSize(360, 288));  // not a multiple of 16
  std::vector<uint8_t> frame((size_t)352 * 288 * 3 / 2);
  makeFrame(frame, 352, 288, 0, 0);
  TASK_CHECK(enc.submitFrame(frame.data(), frame.data() + 352 * 288,
                             frame.data() + 352 * 288 + (352 / 2) * (288 / 2), 8) ==
             BIntervalStatus::kRejectedInvalid);

  // A valid size - including the documented maximum 352x288 - is accepted.
  TASK_CHECK(enc.setSize(352, 288));
  TASK_CHECK(enc.width() == 352 && enc.height() == 288);
  TASK_CHECK(enc.submitFrame(frame.data(), frame.data() + 352 * 288,
                             frame.data() + 352 * 288 + (352 / 2) * (288 / 2), 8) ==
             BIntervalStatus::kOk);
  TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
  std::vector<uint8_t> buf(1 << 20);
  size_t n = 0;
  BIntervalPictureInfo info;
  TASK_CHECK(enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kOk);
  TASK_CHECK(info.displayNumber == 0 && info.codingType == 1);

  // Dimensions are fixed for a sequence: a mid-stream change is refused and
  // the original size stays in effect.
  TinyMPGBEncoder<> enc2;
  TASK_CHECK(enc2.setSize(32, 16));
  std::vector<uint8_t> small((size_t)32 * 16 * 3 / 2);
  makeFrame(small, 32, 16, 0, 0);
  TASK_CHECK(enc2.submitFrame(small.data(), small.data() + 32 * 16,
                              small.data() + 32 * 16 + 16 * 8, 8) == BIntervalStatus::kOk);
  TASK_CHECK(!enc2.setSize(48, 16));
  TASK_CHECK(enc2.width() == 32 && enc2.height() == 16);
  TASK_CHECK(enc2.submitFrame(small.data(), small.data() + 32 * 16,
                              small.data() + 32 * 16 + 16 * 8, 8) == BIntervalStatus::kOk);
  TASK_CHECK(enc2.finish() == BIntervalStatus::kOk);
  return 0;
}

static int case_invalid_qp_and_plan(void) {
  const int W = 32, H = 16;
  std::vector<uint8_t> frame((size_t)W * H * 3 / 2);
  makeFrame(frame, W, H, 0, 0);
  const uint8_t* y = frame.data();
  const uint8_t* u = frame.data() + W * H;
  const uint8_t* v = u + (W / 2) * (H / 2);
  TinyMPGBEncoder<> enc;
  TASK_CHECK(enc.setSize(W, H));
  TASK_CHECK(enc.submitFrame(y, u, v, 0) == BIntervalStatus::kRejectedInvalid);
  TASK_CHECK(enc.submitFrame(y, u, v, 32) == BIntervalStatus::kRejectedInvalid);
  TASK_CHECK(!enc.hasOutput());

  int mbc = enc.macroblockCount();
  TASK_CHECK(mbc == 2);
  std::vector<BIntervalMacroblockPlan> plan(mbc);
  plan[0].mode = BIntervalMode::kForward;
  plan[0].forward = {16, 0};  // out of the -16..15 range
  TASK_CHECK(enc.submitFrame(y, u, v, 8, plan.data(), plan.size()) ==
             BIntervalStatus::kRejectedInvalid);
  plan[0].forward = {0, -17};
  TASK_CHECK(enc.submitFrame(y, u, v, 8, plan.data(), plan.size()) ==
             BIntervalStatus::kRejectedInvalid);
  plan[0].forward = {0, 0};
  plan[1].backward = {0, 15};
  plan[1].mode = BIntervalMode::kBackward;
  // Wrong planCount is rejected too.
  TASK_CHECK(enc.submitFrame(y, u, v, 8, plan.data(), plan.size() - 1) ==
             BIntervalStatus::kRejectedInvalid);
  // A fully valid plan is accepted, and a rejected submission never
  // half-accepted anything (display starts at 0).
  TASK_CHECK(enc.submitFrame(y, u, v, 8, plan.data(), plan.size()) == BIntervalStatus::kOk);
  TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
  std::vector<uint8_t> buf(1 << 20);
  size_t n = 0;
  BIntervalPictureInfo info;
  TASK_CHECK(enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kOk);
  TASK_CHECK(info.displayNumber == 0);
  return 0;
}

// Tracking allocator: verifies the encoder's pixel pool is bounded (six
// YUV420 frames) and never grows with sequence length. The compressed-output
// stores are separately bounded at four pictures' worth.
template <typename T>
struct TrackingAllocator {
  using value_type = T;
  static long long outstanding;
  static long long peak;
  TrackingAllocator() noexcept = default;
  template <typename U>
  TrackingAllocator(const TrackingAllocator<U>&) noexcept {}
  T* allocate(std::size_t n) noexcept {
    if (n > (std::size_t(-1) / sizeof(T))) return nullptr;
    T* p = static_cast<T*>(malloc(n * sizeof(T)));
    if (p) {
      outstanding += (long long)(n * sizeof(T));
      if (outstanding > peak) peak = outstanding;
    }
    return p;
  }
  void deallocate(T* p, std::size_t n) noexcept {
    if (p) outstanding -= (long long)(n * sizeof(T));
    free(p);
  }
  template <typename U>
  bool operator==(const TrackingAllocator<U>&) const noexcept {
    return true;
  }
  template <typename U>
  bool operator!=(const TrackingAllocator<U>&) const noexcept {
    return false;
  }
};
template <typename T>
long long TrackingAllocator<T>::outstanding = 0;
template <typename T>
long long TrackingAllocator<T>::peak = 0;

// Allocator that fails on demand, to verify a failed submit does not
// half-accept: the display counter and queue must be unchanged, so the retry
// (with allocation succeeding again) still produces display 0.
template <typename T>
struct CountingAllocator {
  using value_type = T;
  static int callCount;
  static int failAtCall;  // 0 = never; N = fail the Nth allocate call
  CountingAllocator() noexcept = default;
  template <typename U>
  CountingAllocator(const CountingAllocator<U>&) noexcept {}
  T* allocate(std::size_t n) noexcept {
    if (++callCount == failAtCall) return nullptr;
    if (n > (std::size_t(-1) / sizeof(T))) return nullptr;
    return static_cast<T*>(malloc(n * sizeof(T)));
  }
  void deallocate(T* p, std::size_t) noexcept { free(p); }
  template <typename U>
  bool operator==(const CountingAllocator<U>&) const noexcept {
    return true;
  }
  template <typename U>
  bool operator!=(const CountingAllocator<U>&) const noexcept {
    return false;
  }
};
template <typename T>
int CountingAllocator<T>::callCount = 0;
template <typename T>
int CountingAllocator<T>::failAtCall = 0;

static int case_allocation_failure(void) {
  const int W = 32, H = 16;
  std::vector<uint8_t> frame((size_t)W * H * 3 / 2);
  makeFrame(frame, W, H, 0, 0);
  using Enc = TinyMPGBEncoder<CountingAllocator<uint8_t>>;
  std::vector<uint8_t> buf(1 << 20);

  // Fail the very first pool allocation: submit reports kAllocationError,
  // nothing is accepted, and a retry once allocation recovers still assigns
  // display 0 (no input was half-accepted).
  {
    CountingAllocator<uint8_t>::callCount = 0;
    CountingAllocator<uint8_t>::failAtCall = 1;
    Enc enc;
    TASK_CHECK(enc.setSize(W, H));
    TASK_CHECK(enc.submitFrame(frame.data(), frame.data() + W * H,
                               frame.data() + W * H + (W / 2) * (H / 2), 8) ==
               BIntervalStatus::kAllocationError);
    TASK_CHECK(!enc.hasOutput());

    CountingAllocator<uint8_t>::callCount = 0;
    CountingAllocator<uint8_t>::failAtCall = 0;
    TASK_CHECK(enc.submitFrame(frame.data(), frame.data() + W * H,
                               frame.data() + W * H + (W / 2) * (H / 2), 8) ==
               BIntervalStatus::kOk);
    TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
    size_t n = 0;
    BIntervalPictureInfo info;
    TASK_CHECK(enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kOk);
    TASK_CHECK(info.displayNumber == 0 && info.codingType == 1);
  }

  // Fail a later allocation (the output stores) similarly - same no-partial
  // acceptance guarantee, and the instance remains usable afterwards.
  {
    CountingAllocator<uint8_t>::callCount = 0;
    CountingAllocator<uint8_t>::failAtCall = 7;  // after the six pixel frames
    Enc enc;
    TASK_CHECK(enc.setSize(W, H));
    TASK_CHECK(enc.submitFrame(frame.data(), frame.data() + W * H,
                               frame.data() + W * H + (W / 2) * (H / 2), 8) ==
               BIntervalStatus::kAllocationError);
    TASK_CHECK(!enc.hasOutput());
    CountingAllocator<uint8_t>::failAtCall = 0;
    TASK_CHECK(enc.submitFrame(frame.data(), frame.data() + W * H,
                               frame.data() + W * H + (W / 2) * (H / 2), 8) ==
               BIntervalStatus::kOk);
    TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
    size_t n = 0;
    BIntervalPictureInfo info;
    TASK_CHECK(enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kOk);
    TASK_CHECK(info.displayNumber == 0);
  }
  return 0;
}

static int case_memory_bound(void) {
  const int W = 64, H = 48;
  const size_t frameBytes = (size_t)W * H * 3 / 2;
  const int mbc = (W / 16) * (H / 16);
  const size_t maxPic = (size_t)mbc * 1600 + 8192;

  size_t peakSmall = 0, peakLarge = 0;
  for (int variant = 0; variant < 2; variant++) {
    int nFrames = variant == 0 ? 6 : 30;
    TrackingAllocator<uint8_t>::outstanding = 0;
    TrackingAllocator<uint8_t>::peak = 0;
    {
      TinyMPGBEncoder<TrackingAllocator<uint8_t>> enc;
      TASK_CHECK(enc.setSize(W, H));
      std::vector<uint8_t> frame(frameBytes), buf(1 << 20);
      for (int i = 0; i < nFrames; i++) {
        makeFrame(frame, W, H, i, 0);
        TASK_CHECK(enc.submitFrame(frame.data(), frame.data() + W * H,
                                   frame.data() + W * H + (W / 2) * (H / 2), 8) ==
                   BIntervalStatus::kOk);
        size_t n = 0;
        BIntervalPictureInfo info;
        while (enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kOk) {
        }
      }
      TASK_CHECK(enc.finish() == BIntervalStatus::kOk);
      size_t n = 0;
      BIntervalPictureInfo info;
      while (enc.takePicture(buf.data(), buf.size(), &n, &info) == BIntervalStatus::kOk) {
      }
    }
    size_t peak = (size_t)TrackingAllocator<uint8_t>::peak;
    if (variant == 0) peakSmall = peak;
    else peakLarge = peak;
    // Six pixel frames + four bounded compressed stores (+ a little slack).
    TASK_CHECK(peak <= 6 * frameBytes + 4 * maxPic + 65536);
  }
  // Peak allocation does not grow with sequence length.
  TASK_CHECK(peakLarge == peakSmall);
  return 0;
}

// ---------------------------------------------------------------------------
// Registration.
// ---------------------------------------------------------------------------

extern const struct task_case task_cases[];
extern const size_t task_case_count;

const struct task_case task_cases[] = {
    {"syntax", "order_and_types", case_order_and_types},
    {"syntax", "header_fields", case_header_fields},
    {"syntax", "plan_directions_vectors_cbp", case_plan_directions_vectors_cbp},
    {"syntax", "skip_runs_interior", case_skip_runs_interior},
    {"syntax", "skip_requires_matching_mode", case_skip_requires_matching_mode},
    {"syntax", "residual_block_reference", case_residual_block_reference},
    {"syntax", "temporal_reference_wrap", case_temporal_reference_wrap},

    {"references", "anchors_are_reconstructed_not_source", case_anchors_are_reconstructed_not_source},
    {"references", "bidirectional_rounding", case_bidirectional_rounding},
    {"references", "chroma_odd_vectors", case_chroma_odd_vectors},
    {"references", "b_not_used_as_reference", case_b_not_used_as_reference},
    {"references", "tails_lengths_0_to_8", case_tails_lengths_0_to_8},
    {"references", "two_adjacent_intervals", case_two_adjacent_intervals},

    {"queue", "submit_take_flow", case_submit_take_flow},
    {"queue", "busy_rejects_input", case_busy_rejects_input},
    {"queue", "short_output_retry", case_short_output_retry},
    {"queue", "input_overwrite_safe", case_input_overwrite_safe},
    {"queue", "finish_and_reset", case_finish_and_reset},
    {"queue", "size_reject_then_continue", case_size_reject_then_continue},
    {"queue", "invalid_qp_and_plan", case_invalid_qp_and_plan},
    {"queue", "drain_patterns", case_drain_patterns},
    {"queue", "allocation_failure", case_allocation_failure},
    {"queue", "memory_bound", case_memory_bound},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
